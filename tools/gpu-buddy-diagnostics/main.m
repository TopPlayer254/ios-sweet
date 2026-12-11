/* SPDX-License-Identifier: MIT */
#import <UIKit/UIKit.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#include <string.h>
#import "BuddyCheck.h"
#import "Registry.h"

@interface BuddyController : UIViewController
@property(nonatomic,strong) UILabel *status;
@property(nonatomic,strong) UILabel *gpuStatus;
@property(nonatomic,strong) NSTimer *diagnosticTimer;
@property(nonatomic,strong) NSDictionary *diagnosticReceipt;
@property(nonatomic) BOOL diagnosticInFlight;
@property(nonatomic,strong) UIButton *run;
@property(nonatomic,strong) UIImageView *preview;
@property(nonatomic,strong) UITextView *details;
@property(nonatomic,strong) id<MTLDevice> device;
@property(nonatomic,strong) id<MTLCommandQueue> queue;
@property(nonatomic,strong) NSMutableDictionary *receipt;
@property(nonatomic,strong) NSArray *retainedJob;
@property(nonatomic) BOOL running;
@end

@implementation BuddyController
- (void)viewDidLoad {
 [super viewDidLoad];self.view.backgroundColor=UIColor.systemBackgroundColor;
 UILabel *title=[UILabel new];title.text=@"GPU Buddy";title.font=[UIFont boldSystemFontOfSize:30];
 self.gpuStatus=[UILabel new];self.gpuStatus.numberOfLines=0;
 self.gpuStatus.font=[UIFont systemFontOfSize:14];self.gpuStatus.text=@"GPU status: checking kernel diagnostics…";
 self.status=[UILabel new];self.status.numberOfLines=0;self.status.text=@"Ready. Metal rendering has not been tested.";
 self.run=[UIButton buttonWithType:UIButtonTypeSystem];[self.run setTitle:@"Run Metal triangle" forState:UIControlStateNormal];
 [self.run addTarget:self action:@selector(runTest) forControlEvents:UIControlEventTouchUpInside];
 UIButton *share=[UIButton buttonWithType:UIButtonTypeSystem];[share setTitle:@"Share diagnostic JSON" forState:UIControlStateNormal];
 [share addTarget:self action:@selector(shareReceipt) forControlEvents:UIControlEventTouchUpInside];
 self.preview=[UIImageView new];self.preview.contentMode=UIViewContentModeScaleAspectFit;
 self.preview.layer.magnificationFilter=kCAFilterNearest;[self.preview.heightAnchor constraintEqualToConstant:200].active=YES;
 self.details=[UITextView new];self.details.editable=NO;self.details.font=[UIFont monospacedSystemFontOfSize:11 weight:UIFontWeightRegular];
 [self.details.heightAnchor constraintEqualToConstant:240].active=YES;
 UIStackView *stack=[[UIStackView alloc]initWithArrangedSubviews:@[title,self.gpuStatus,self.status,self.run,self.preview,share,self.details]];
 stack.axis=UILayoutConstraintAxisVertical;stack.spacing=12;stack.translatesAutoresizingMaskIntoConstraints=NO;
 UIScrollView *scroll=[UIScrollView new];scroll.translatesAutoresizingMaskIntoConstraints=NO;
 [self.view addSubview:scroll];[scroll addSubview:stack];
 UILayoutGuide *safe=self.view.safeAreaLayoutGuide;
 [NSLayoutConstraint activateConstraints:@[[scroll.topAnchor constraintEqualToAnchor:safe.topAnchor],
  [scroll.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor],[scroll.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor],
  [scroll.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor],
  [stack.topAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.topAnchor constant:16],
  [stack.bottomAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.bottomAnchor constant:-16],
  [stack.leadingAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.leadingAnchor constant:20],
  [stack.trailingAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.trailingAnchor constant:-20],
  [stack.widthAnchor constraintEqualToAnchor:scroll.frameLayoutGuide.widthAnchor constant:-40]]];
 self.receipt=[@{@"schema":@"GPU_BUDDY_2",@"MetalTestPassed":@NO,@"hardwareBackendIndependentlyQualified":@NO,
   @"SpringBoardAccelerationProven":@NO,@"test":@"No test run"}mutableCopy];
 [self updateReceipt];
}
- (void)viewDidAppear:(BOOL)animated {
 [super viewDidAppear:animated];[self refreshDiagnostics];
 [self.diagnosticTimer invalidate];
 __weak BuddyController *weak=self;
 self.diagnosticTimer=[NSTimer scheduledTimerWithTimeInterval:1 repeats:YES block:^(NSTimer *timer){
  (void)timer;[weak refreshDiagnostics];
 }];
}
- (void)viewDidDisappear:(BOOL)animated {
 [super viewDidDisappear:animated];[self.diagnosticTimer invalidate];self.diagnosticTimer=nil;
}
- (void)refreshDiagnostics {
 if(self.diagnosticInFlight)return;self.diagnosticInFlight=YES;
 __weak BuddyController *weak=self;
 dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY,0),^{
  NSString *error=nil;id value=GPDCopyRootProperty(GPD_STATUS_PROPERTY,&error);
  struct gpd_status s={0};BOOL valid=[value isKindOfClass:NSData.class]&&[value length]==sizeof(s);
  if(valid){[value getBytes:&s length:sizeof(s)];valid=gpd_status_valid(&s);}
  if(!valid)memset(&s,0,sizeof(s));
  uint64_t now=GPDMonotonicNS();BOOL stale=valid&&(!s.snapshot_ns||now<s.snapshot_ns||now-s.snapshot_ns>3000000000ull);
  NSString *state=error?:(!valid?@"Invalid kernel diagnostic record":stale?@"Stale kernel diagnostic record":
   s.boot_failure?@"GPU boot failed":s.publication_failure?@"GPU publication failed":s.facts_error?@"GPU hardware facts check failed":
   gpd_ui_gpu_active(&s,now)?@"GPU active for recent compositor work":
   (s.flags&GPD_PUBLISHED)?@"GPU available; no recent compositor completion":
   (s.flags&GPD_READY)?@"Backend ready; Metal publication pending":@"GPU unavailable or initialization pending");
  NSDictionary *record=@{@"state":state,@"recordValid":@(valid),@"stale":@(stale),
   @"flags":@(s.flags),@"snapshotNS":@(s.snapshot_ns),@"epoch":@(s.epoch),
   @"bootFailure":@(s.boot_failure),@"publicationFailure":@(s.publication_failure),
   @"uiSubmits":@(s.ui_submits),@"uiCompletions":@(s.ui_completions),
   @"uiLastCompletionNS":@(s.ui_last_completion_ns),@"buddySubmits":@(s.buddy_submits),
   @"buddyCompletions":@(s.buddy_completions),@"buddyLastCompletionNS":@(s.buddy_last_completion_ns),
   @"fpsMilli":@(s.fps_milli),@"copyUSAvg":@(s.copy_us_avg),@"copyUSMax":@(s.copy_us_max),
   @"queueUSMax":@(s.queue_us_max),@"factsMask":@(s.facts_mask),@"factsError":@(s.facts_error),
   @"recentCompositorGPUCompletion":@(valid&&!stale&&gpd_ui_gpu_active(&s,now)),
   @"source":@"Passive CPU-owned IORegistry snapshot; no GPU queries"};
  dispatch_async(dispatch_get_main_queue(),^{
   BuddyController *strong=weak;if(!strong)return;strong.diagnosticInFlight=NO;
   strong.diagnosticReceipt=record;strong.gpuStatus.text=[@"GPU status: " stringByAppendingString:state];
   [strong updateReceipt];
  });
 });
}
- (void)updateReceipt {
 if(!NSThread.isMainThread){dispatch_sync(dispatch_get_main_queue(),^{[self updateReceipt];});return;}
 NSMutableDictionary *combined=[self.receipt mutableCopy];combined[@"kernelDiagnostics"]=self.diagnosticReceipt?:@{@"state":@"Checking"};
 NSData *json=[NSJSONSerialization dataWithJSONObject:combined options:NSJSONWritingPrettyPrinted|NSJSONWritingSortedKeys error:nil];
 self.details.text=[[NSString alloc]initWithData:json encoding:NSUTF8StringEncoding];
 static dispatch_queue_t writer;static dispatch_once_t once;
 dispatch_once(&once,^{writer=dispatch_queue_create("org.ziyi.GPUBuddy.receipt",DISPATCH_QUEUE_SERIAL);});
 dispatch_async(writer,^{
  NSURL *dir=[[NSFileManager defaultManager]URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
  if(dir)[json writeToURL:[dir URLByAppendingPathComponent:@"gpu-buddy.json"] options:NSDataWritingAtomic error:nil];
 });
}
- (void)fail:(NSString*)stage error:(NSError*)error {
 if(!NSThread.isMainThread){dispatch_async(dispatch_get_main_queue(),^{[self fail:stage error:error];});return;}
 self.receipt[@"stage"]=stage;self.receipt[@"MetalTestPassed"]=@NO;
 if(error)self.receipt[@"error"]=error.localizedDescription;
 self.status.text=[@"Not verified: " stringByAppendingString:stage];
 self.running=NO;self.run.enabled=YES;[self updateReceipt];
}
- (void)runTest {
 if(self.running)return;self.running=YES;self.run.enabled=NO;self.preview.image=nil;
 self.receipt=[@{@"schema":@"GPU_BUDDY_2",@"MetalTestPassed":@NO,@"hardwareBackendIndependentlyQualified":@NO,
  @"SpringBoardAccelerationProven":@NO,@"wallTimeIsGPUFrameRate":@NO,@"stage":@"device"}mutableCopy];
 self.status.text=@"Preparing Metal device and shaders…";[self updateReceipt];
 dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{[self encodeAndRun];});
}
- (void)encodeAndRun {
 self.device=MTLCreateSystemDefaultDevice();
 if(!self.device){[self fail:@"No Metal device" error:nil];return;}
 dispatch_sync(dispatch_get_main_queue(),^{self.receipt[@"deviceName"]=self.device.name?:@"Unknown";
 self.receipt[@"registryID"]=@([self.device registryID]);});
 self.queue=[self.device newCommandQueue];if(!self.queue){[self fail:@"Command queue" error:nil];return;}
 id<MTLLibrary> library=[self.device newDefaultLibrary];if(!library){[self fail:@"Compiled shader library" error:nil];return;}
 id<MTLFunction> vs=[library newFunctionWithName:@"buddy_vertex"],fs=[library newFunctionWithName:@"buddy_fragment"];
 if(!vs||!fs){[self fail:@"Shader functions" error:nil];return;}
 MTLRenderPipelineDescriptor *pd=[MTLRenderPipelineDescriptor new];pd.vertexFunction=vs;pd.fragmentFunction=fs;
 pd.colorAttachments[0].pixelFormat=MTLPixelFormatRGBA8Unorm;
 dispatch_sync(dispatch_get_main_queue(),^{self.receipt[@"stage"]=@"Compiling render pipeline";});[self updateReceipt];
 NSError *error=nil;id<MTLRenderPipelineState> pipeline=[self.device newRenderPipelineStateWithDescriptor:pd error:&error];
 if(!pipeline){[self fail:@"Render pipeline" error:error];return;}
 MTLTextureDescriptor *td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:64 height:64 mipmapped:NO];
 td.storageMode=MTLStorageModePrivate;td.usage=MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead;
 id<MTLTexture> target=[self.device newTextureWithDescriptor:td];
 id<MTLBuffer> readback=[self.device newBufferWithLength:16896 options:MTLResourceStorageModeShared];
 if(!target||!readback||!readback.contents){[self fail:@"Texture/readback allocation" error:nil];return;}
 memset(readback.contents,0xa5,16896); /* Guard initialization only; the CPU never paints the target. */
 id<MTLCommandBuffer> command=[self.queue commandBuffer];if(!command){[self fail:@"Command buffer" error:nil];return;}
 command.label=@"GPU Buddy genuine draw and readback";
 MTLRenderPassDescriptor *pass=[MTLRenderPassDescriptor renderPassDescriptor];
 pass.colorAttachments[0].texture=target;pass.colorAttachments[0].loadAction=MTLLoadActionClear;
 pass.colorAttachments[0].storeAction=MTLStoreActionStore;pass.colorAttachments[0].clearColor=MTLClearColorMake(8.0/255,16.0/255,32.0/255,1);
 id<MTLRenderCommandEncoder> render=[command renderCommandEncoderWithDescriptor:pass];
 if(!render){[self fail:@"Render encoder" error:nil];return;}
 [render setRenderPipelineState:pipeline];[render setViewport:(MTLViewport){0,0,64,64,0,1}];
 [render drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];[render endEncoding];
 id<MTLBlitCommandEncoder> blit=[command blitCommandEncoder];
 if(!blit){[self fail:@"Readback encoder" error:nil];return;}
 [blit copyFromTexture:target sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0) sourceSize:MTLSizeMake(64,64,1)
  toBuffer:readback destinationOffset:256 destinationBytesPerRow:256 destinationBytesPerImage:16384];[blit endEncoding];
 self.retainedJob=@[command,target,readback,pipeline,library,self.queue,self.device];
 dispatch_sync(dispatch_get_main_queue(),^{self.receipt[@"stage"]=@"submitted";});
 dispatch_sync(dispatch_get_main_queue(),^{self.status.text=@"Waiting for Metal completion and pixel verification…";});
 double start=NSProcessInfo.processInfo.systemUptime;[self updateReceipt];
 __weak BuddyController *weak=self;
 [command addCompletedHandler:^(id<MTLCommandBuffer> completed){
  dispatch_async(dispatch_get_main_queue(),^{
   BuddyController *strong=weak;if(!strong)return;
   strong.receipt[@"commandStatus"]=@(completed.status);strong.receipt[@"submissionWallMs"]=@((NSProcessInfo.processInfo.systemUptime-start)*1000);
   if(completed.status!=MTLCommandBufferStatusCompleted||completed.error){
    strong.receipt[@"stage"]=@"Metal command failed; resources retained";
    strong.receipt[@"error"]=completed.error.localizedDescription?:@"Command did not complete successfully";
    strong.status.text=@"Metal failed. Resources retained; restart the app before another test.";
    strong.run.enabled=NO;[strong updateReceipt];return;
   }
   struct gpb_receipt r={0};int ok=gpb_check(readback.contents,16896,&r);
   strong.receipt[@"trianglePixels"]=@(r.triangle_pixels);strong.receipt[@"backgroundPixels"]=@(r.background_pixels);
   strong.receipt[@"firstBadByte"]=@(r.first_bad_byte);strong.receipt[@"observedByte"]=@(r.observed);strong.receipt[@"expectedByte"]=@(r.expected);
   strong.receipt[@"pixelCRC32"]=[NSString stringWithFormat:@"%08x",r.pixel_crc32];
   strong.receipt[@"MetalTestPassed"]=@(ok);strong.receipt[@"stage"]=ok?@"Metal triangle verified":@"Pixel/guard mismatch";
   strong.status.text=ok?@"Metal draw verified: 512 triangle pixels, 3584 background pixels. UI acceleration is a separate test.":@"Metal completed, but pixels or guards do not match.";
   if(ok){
    NSData *pixels=[NSData dataWithBytes:(uint8_t*)readback.contents+256 length:16384];
    CGDataProviderRef provider=CGDataProviderCreateWithCFData((__bridge CFDataRef)pixels);CGColorSpaceRef space=CGColorSpaceCreateDeviceRGB();
    CGImageRef image=CGImageCreate(64,64,8,32,256,space,kCGImageAlphaPremultipliedLast|kCGBitmapByteOrder32Big,provider,NULL,NO,kCGRenderingIntentDefault);
    if(image){strong.preview.image=[UIImage imageWithCGImage:image];CGImageRelease(image);}CGColorSpaceRelease(space);CGDataProviderRelease(provider);
   }
   strong.running=NO;strong.run.enabled=YES;strong.retainedJob=nil;[strong updateReceipt];
  });
 }];
 [command commit];
 dispatch_after(dispatch_time(DISPATCH_TIME_NOW,5*NSEC_PER_SEC),dispatch_get_main_queue(),^{
  BuddyController *strong=weak;if(strong&&strong.running){
   strong.receipt[@"completionExceeded5Seconds"]=@YES;strong.status.text=@"Still pending after 5 seconds. Resources retained; another test is disabled.";[strong updateReceipt];
  }
 });
}
- (void)shareReceipt {
 if(self.running)return;
 NSMutableDictionary *combined=[self.receipt mutableCopy];combined[@"kernelDiagnostics"]=self.diagnosticReceipt?:@{};
 NSData *data=[NSJSONSerialization dataWithJSONObject:combined options:NSJSONWritingPrettyPrinted error:nil];
 NSString *text=[[NSString alloc]initWithData:data encoding:NSUTF8StringEncoding];
 UIActivityViewController *sheet=[[UIActivityViewController alloc]initWithActivityItems:@[text?:@"No receipt"] applicationActivities:nil];
 if(sheet.popoverPresentationController)sheet.popoverPresentationController.sourceView=self.view;
 [self presentViewController:sheet animated:YES completion:nil];
}
@end

@interface BuddyDelegate : UIResponder <UIApplicationDelegate>
@property(nonatomic,strong) UIWindow *window;
@end
@implementation BuddyDelegate
- (BOOL)application:(UIApplication*)application didFinishLaunchingWithOptions:(NSDictionary*)options {
 (void)application;(void)options;self.window=[[UIWindow alloc]initWithFrame:UIScreen.mainScreen.bounds];
 self.window.rootViewController=[BuddyController new];[self.window makeKeyAndVisible];return YES;
}
@end
int main(int argc,char**argv){@autoreleasepool{return UIApplicationMain(argc,argv,nil,NSStringFromClass(BuddyDelegate.class));}}
