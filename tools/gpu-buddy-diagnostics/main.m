// Standalone GPUBuddy executable variant, ARC, iOS 16. No Metal device creation.
#import <UIKit/UIKit.h>
#import <QuartzCore/QuartzCore.h>
#import <IOSurface/IOSurface.h>
#include <dlfcn.h>
#include <stdlib.h>
#include "display.h"

@interface VulkanScreen : UIViewController
@property(nonatomic,strong) CALayer *output;
@property(nonatomic,strong) UILabel *report;
@property(nonatomic,strong) CALayer *mirror;
@end

// Every frame gets a distinct surface. No producer writes after publication.
static int surface_frame(const uint8_t *pixels,unsigned w,unsigned h,unsigned frame,void *opaque){
 @autoreleasepool {
  if(!pixels||w!=W||h!=H||frame>=3)return 0;
  IOSurfaceRef s=IOSurfaceCreate((__bridge CFDictionaryRef)@{
   (__bridge NSString *)kIOSurfaceWidth:@(w),
   (__bridge NSString *)kIOSurfaceHeight:@(h),
   (__bridge NSString *)kIOSurfaceBytesPerElement:@4,
   (__bridge NSString *)kIOSurfaceBytesPerRow:@(w*4),
   (__bridge NSString *)kIOSurfacePixelFormat:@(0x42475241u)
  });
  if(!s)return 0;
  if(IOSurfaceGetWidth(s)!=w||IOSurfaceGetHeight(s)!=h||IOSurfaceGetPixelFormat(s)!=0x42475241u||
     IOSurfaceGetPlaneCount(s)>1||IOSurfaceLock(s,0,NULL)!=0){CFRelease(s);return 0;}
  size_t pitch=IOSurfaceGetBytesPerRow(s);
  int ok=copy_rows(IOSurfaceGetBaseAddress(s),IOSurfaceGetAllocSize(s),pitch,pixels);
  if(IOSurfaceUnlock(s,0,NULL)!=0||!ok){CFRelease(s);return 0;}
  if(IOSurfaceLock(s,kIOSurfaceLockReadOnly,NULL)!=0){CFRelease(s);return 0;}
  const uint8_t *base=IOSurfaceGetBaseAddress(s);
  if(!base)ok=0;
  for(unsigned y=0;ok&&y<h;y++)ok=!memcmp(base+y*pitch,pixels+y*w*4,w*4);
  // Independent presentation control from the same verified surface bytes.
  NSData *snapshot=ok?[NSData dataWithBytes:base length:pitch*h]:nil;
  if(IOSurfaceUnlock(s,kIOSurfaceLockReadOnly,NULL)!=0||!snapshot){CFRelease(s);return 0;}
  CGDataProviderRef data=CGDataProviderCreateWithCFData((__bridge CFDataRef)snapshot);
  CGColorSpaceRef rgb=CGColorSpaceCreateDeviceRGB();
  CGImageRef image=(data&&rgb)?CGImageCreate(w,h,8,32,pitch,rgb,
    kCGBitmapByteOrder32Little|kCGImageAlphaPremultipliedFirst,data,NULL,false,kCGRenderingIntentDefault):NULL;
  if(data)CGDataProviderRelease(data);
  if(rgb)CGColorSpaceRelease(rgb);
  if(!image){CFRelease(s);return 0;}
  id copy=CFBridgingRelease(image);
  VulkanScreen *screen=(__bridge VulkanScreen*)opaque;
  id contents=CFBridgingRelease(s);
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)frame*NSEC_PER_SEC),dispatch_get_main_queue(),^{
   [CATransaction begin];[CATransaction setDisableActions:YES];
   screen.mirror.contents=copy;
   screen.output.contents=contents;
   [CATransaction commit];
   screen.report.text=[NSString stringWithFormat:@"Vulkan в†’ IOSurface  %u/3 В· verified",frame+1];
  });
  return 1;
 }
}

@implementation VulkanScreen
- (void)viewDidLoad {
 [super viewDidLoad];
 self.view.backgroundColor=UIColor.darkGrayColor;
 self.output=[CALayer layer];self.output.contentsGravity=kCAGravityResizeAspect;
 [self.view.layer addSublayer:self.output];
 self.mirror=[CALayer layer];self.mirror.contentsGravity=kCAGravityResizeAspect;
 [self.view.layer addSublayer:self.mirror];
 self.report=[UILabel new];self.report.textColor=UIColor.whiteColor;
 self.report.textAlignment=NSTextAlignmentCenter;self.report.text=@"Opening Turnip";
 [self.view addSubview:self.report];
}
- (void)viewDidLayoutSubviews {
 [super viewDidLayoutSubviews];
 CGRect box=self.view.bounds;
 CGRect area=CGRectInset(box,12,96);
 area.size.height=MAX(0,area.size.height/2-4);
 self.output.frame=area;
 self.mirror.frame=CGRectOffset(area,0,area.size.height+8);
 self.report.frame=CGRectMake(0,60,box.size.width,28);
}
- (void)viewDidAppear:(BOOL)animated {
 [super viewDidAppear:animated];
 static dispatch_once_t once;
 dispatch_once(&once,^{
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
   @autoreleasepool {
    setenv("TU_DARWIN_SERVICE","IOAcceleratorES",1);
    setenv("TU_DEBUG","sysmem,noubwc,nobin,nolrz",1);
    setenv("MESA_SHADER_CACHE_DISABLE","true",1);
    // Keep the driver loaded, especially after any fence timeout.
    NSString *app=NSBundle.mainBundle.bundlePath;
    NSString *prefix=@"/Applications/GPUBuddy-g36-";
    if(![app hasPrefix:prefix]||![app hasSuffix:@".app"]||app.length!=prefix.length+12){
     dispatch_async(dispatch_get_main_queue(),^{self.report.text=@"Unexpected application path";});return;
    }
    NSString *tag=[app substringWithRange:NSMakeRange(prefix.length,8)];
    NSCharacterSet *bad=[NSCharacterSet characterSetWithCharactersInString:@"0123456789abcdef"].invertedSet;
    if([tag rangeOfCharacterFromSet:bad].location!=NSNotFound){
     dispatch_async(dispatch_get_main_queue(),^{self.report.text=@"Unexpected driver version";});return;
    }
    NSString *path=[NSString stringWithFormat:@"/System/Library/Extensions/NativeAdrenoMetal-g36-%@.bundle/libvulkan_freedreno.dylib",tag];
    void *icd=dlopen(path.fileSystemRepresentation,RTLD_NOW|RTLD_LOCAL);
    PFN_vkGetInstanceProcAddr proc=icd?(PFN_vkGetInstanceProcAddr)dlsym(icd,"vk_icdGetInstanceProcAddr"):NULL;
    int status=proc?probe(proc,surface_frame,(__bridge void*)self):(icd?-4:-3);
    if(status)dispatch_after(dispatch_time(DISPATCH_TIME_NOW,3*NSEC_PER_SEC),dispatch_get_main_queue(),^{
     self.report.text=[NSString stringWithFormat:@"Vulkan stopped %d",status];
    });
   }
  });
 });
}
@end
@interface VulkanApp : UIResponder<UIApplicationDelegate>
@property(nonatomic,strong) UIWindow *window;
@end
@implementation VulkanApp
- (BOOL)application:(UIApplication*)app didFinishLaunchingWithOptions:(NSDictionary*)options {
 self.window=[[UIWindow alloc]initWithFrame:UIScreen.mainScreen.bounds];
 self.window.rootViewController=[VulkanScreen new];[self.window makeKeyAndVisible];return YES;
}
@end
int main(int argc,char **argv){
 @autoreleasepool{return UIApplicationMain(argc,argv,nil,NSStringFromClass(VulkanApp.class));}
}
