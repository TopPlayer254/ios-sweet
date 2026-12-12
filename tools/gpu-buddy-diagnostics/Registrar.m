/* SPDX-License-Identifier: MIT
 * Original narrow registration helper. Private selectors observed in the
 * Procursus uicache reference; no source copied and no Apple signer claims.
 */
#import <Foundation/Foundation.h>
#import <objc/runtime.h>
#import <CommonCrypto/CommonDigest.h>
#import "Registry.h"
#include "PathPolicy.h"
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <errno.h>
#include <mach/mach.h>
#include <signal.h>
#include <string.h>
#include <dlfcn.h>

static NSString *const Store=@"/private/var/db/ziyi-gpu-buddy-registration-20261211";
static NSString *Failure=@"unspecified refusal";
static NSString *RunDirectory;
static NSMutableDictionary *Receipt;
static uint64_t BackupBytes;
static void Log(NSString *text) {
 NSString *line=[NSString stringWithFormat:@"GPUBuddyRegistrar: %@\n",text];
 NSData *d=[line dataUsingEncoding:NSUTF8StringEncoding];
 int fd=open("/dev/console",O_WRONLY|O_NOCTTY|O_NONBLOCK);if(fd>=0){(void)write(fd,d.bytes,d.length);close(fd);}
 (void)write(STDERR_FILENO,d.bytes,d.length);
}
static BOOL Refuse(NSString *why){Failure=why;Log(why);return NO;}
static BOOL SameStat(struct stat a,struct stat b){
 return a.st_dev==b.st_dev&&a.st_ino==b.st_ino&&a.st_size==b.st_size&&a.st_mode==b.st_mode&&
  a.st_uid==b.st_uid&&a.st_gid==b.st_gid&&a.st_nlink==b.st_nlink&&
  a.st_mtimespec.tv_sec==b.st_mtimespec.tv_sec&&a.st_mtimespec.tv_nsec==b.st_mtimespec.tv_nsec&&
  a.st_ctimespec.tv_sec==b.st_ctimespec.tv_sec&&a.st_ctimespec.tv_nsec==b.st_ctimespec.tv_nsec;
}
static int OpenNoLinks(NSString *path) {
 NSArray *parts=path.pathComponents;if(parts.count<2)return -1;
 int dir=open("/",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(dir<0)return -1;
 for(NSUInteger i=1;i<parts.count;i++){
  int next=openat(dir,[parts[i] fileSystemRepresentation],O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK|(i+1<parts.count?O_DIRECTORY:0));
  close(dir);if(next<0)return -1;dir=next;
 }
 return dir;
}
static NSData *ReadFileSafe(NSString *path) {
 int fd=OpenNoLinks(path);struct stat a,b;if(fd<0)return nil;
 if(fstat(fd,&a)||!S_ISREG(a.st_mode)||a.st_nlink!=1||a.st_size<0||a.st_size>67108864){close(fd);return nil;}
 NSMutableData *data=[NSMutableData dataWithLength:(NSUInteger)a.st_size];uint8_t *out=data.mutableBytes;size_t left=data.length;
 BOOL ok=YES;while(left){ssize_t n=read(fd,out,left);if(n<=0){ok=NO;break;}out+=n;left-=(size_t)n;}
 unsigned char extra;ssize_t tail=read(fd,&extra,1);
 if(tail!=0||fstat(fd,&b)||!SameStat(a,b))ok=NO;close(fd);return ok?data:nil;
}
static BOOL SafePath(NSString *path,BOOL rootOnly,BOOL allowMissing) {
 if(!path.isAbsolutePath||![path isEqualToString:path.stringByStandardizingPath])return Refuse(@"Noncanonical path");
 NSString *cursor=@"";NSArray *parts=path.pathComponents;
 for(NSUInteger i=0;i<parts.count;i++){
  cursor=[cursor stringByAppendingPathComponent:parts[i]];struct stat st;
  if(lstat(cursor.fileSystemRepresentation,&st)){
   if(errno==ENOENT&&allowMissing&&i+1==parts.count)return YES;
   return Refuse([@"Path unavailable: " stringByAppendingString:cursor]);
  }
  if(S_ISLNK(st.st_mode)||(!S_ISREG(st.st_mode)&&!S_ISDIR(st.st_mode))||
    (rootOnly&&(st.st_uid!=0||(st.st_mode&0022)))||
    (i+1<parts.count&&!S_ISDIR(st.st_mode)))return Refuse([@"Unsafe path: " stringByAppendingString:cursor]);
 }
 return YES;
}
static BOOL SafeAppPath(NSString *path,NSString *bundle) {
 if(![path isEqual:bundle]&&![path hasPrefix:[bundle stringByAppendingString:@"/"]])return Refuse(@"App path escaped pinned bundle");
 if(!path.isAbsolutePath||![path isEqual:path.stringByStandardizingPath])return Refuse(@"Noncanonical app path");
 int fd=open("/",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);struct stat root;
 if(fd<0)return Refuse(@"App root descriptor unavailable");
 if(fstat(fd,&root)||!S_ISDIR(root.st_mode)||root.st_uid||(root.st_mode&0022)){close(fd);return Refuse(@"Unsafe physical root");}
 NSArray *parts=path.pathComponents;NSString *cursor=@"/";BOOL ok=YES;
 for(NSUInteger i=1;i<parts.count;i++){
  cursor=[cursor stringByAppendingPathComponent:parts[i]];
  int next=openat(fd,[parts[i] fileSystemRepresentation],O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK|(i+1<parts.count?O_DIRECTORY:0));
  if(next<0){ok=NO;break;}
  struct stat st;
  if(fstat(next,&st)){close(next);ok=NO;break;}
  uint32_t kind=S_ISDIR(st.st_mode)?GPD_NODE_DIRECTORY:S_ISREG(st.st_mode)?GPD_NODE_REGULAR:GPD_NODE_OTHER;
  if(!gpd_app_node_allowed([cursor isEqual:@"/Applications"],st.st_uid,st.st_gid,st.st_mode&07777,
    st.st_ino,kind,st.st_dev==root.st_dev)){close(next);ok=NO;break;}
  close(fd);fd=next;
 }
 close(fd);return ok||Refuse([@"Unsafe pinned app component: " stringByAppendingString:cursor]);
}
static NSString *HashFile(NSString *path,struct stat *observed) {
 int fd=OpenNoLinks(path);struct stat a,b;
 if(fd<0)return nil;
 if(fstat(fd,&a)||!S_ISREG(a.st_mode)||a.st_nlink!=1||a.st_size<0||a.st_size>67108864){close(fd);return nil;}
 CC_SHA256_CTX ctx;CC_SHA256_Init(&ctx);unsigned char bytes[65536];ssize_t n;
 while((n=read(fd,bytes,sizeof(bytes)))>0)CC_SHA256_Update(&ctx,bytes,(CC_LONG)n);
 BOOL ok=n==0&&!fstat(fd,&b)&&SameStat(a,b);close(fd);if(!ok)return nil;
 unsigned char digest[32];CC_SHA256_Final(digest,&ctx);if(observed)*observed=b;
 return GPDHashString([NSData dataWithBytes:digest length:32]);
}
static BOOL WriteNew(NSString *path,NSData *data,mode_t mode) {
 int fd=open(path.fileSystemRepresentation,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,mode);
 if(fd<0)return Refuse([@"Exclusive create failed: " stringByAppendingString:path]);
 const uint8_t *bytes=data.bytes;NSUInteger left=data.length;BOOL ok=YES;
 while(left){ssize_t n=write(fd,bytes,left);if(n<=0){ok=NO;break;}bytes+=n;left-=(NSUInteger)n;}
 if(fsync(fd))ok=NO;if(close(fd))ok=NO;
 return ok||Refuse(@"Create-only write/fsync failed");
}
static BOOL MakeDirectory(NSString *path) {
 if(mkdir(path.fileSystemRepresentation,0700))return Refuse([@"Exclusive mkdir failed: " stringByAppendingString:path]);
 return SafePath(path,YES,NO);
}
static void SaveReceipt(NSString *result) {
 Receipt[@"result"]=result;Receipt[@"failure"]=Failure?:@"";
 Receipt[@"fullDatabaseConsistencyClaimed"]=@NO;
 Receipt[@"registrationDoesNotProveIconVisibleOrAppLaunch"]=@YES;
 NSData *d=[NSJSONSerialization dataWithJSONObject:Receipt options:NSJSONWritingPrettyPrinted|NSJSONWritingSortedKeys error:nil];
 if(RunDirectory&&d)(void)WriteNew([RunDirectory stringByAppendingPathComponent:@"receipt.json"],d,0600);
 Log([NSString stringWithFormat:@"%@; %@; receipt=%@",result,Failure?:@"",RunDirectory?:@"unavailable"]);
}
static BOOL PrepareStore(void) {
 if(!SafePath(@"/private/var/db",YES,NO))return NO;
 struct stat st;
 if(lstat(Store.fileSystemRepresentation,&st)){
  if(errno!=ENOENT||!MakeDirectory(Store))return NO;
 }else if(!SafePath(Store,YES,NO)||!S_ISDIR(st.st_mode))return Refuse(@"Unsafe registrar store");
 NSString *leaf=[NSString stringWithFormat:@"run-%llu-%d-%@",(unsigned long long)GPDMonotonicNS(),getpid(),NSUUID.UUID.UUIDString];
 RunDirectory=[Store stringByAppendingPathComponent:leaf];return MakeDirectory(RunDirectory);
}
static BOOL ValidateApp(NSString *path,NSString *binaryHash,NSString *infoHash) {
 if(![path isKindOfClass:NSString.class]||!binaryHash||!infoHash||
  ![path hasPrefix:@"/Applications/GPUBuddy-g36-"]||path.length!=39||![path hasSuffix:@".app"])
  return Refuse(@"Kernel app path or SHA256 pins missing/invalid");
 NSString *suffix=[path substringWithRange:NSMakeRange(27,8)];
 if(suffix.length!=8||[suffix rangeOfCharacterFromSet:[[NSCharacterSet characterSetWithCharactersInString:@"0123456789abcdef"] invertedSet]].location!=NSNotFound)
  return Refuse(@"App path suffix is not lowercase eight-digit hex");
 if(!SafeAppPath(path,path))return NO;
 NSDirectoryEnumerator *e=[NSFileManager.defaultManager enumeratorAtPath:path];if(!e)return Refuse(@"App enumeration failed");
 NSUInteger count=0;
 for(NSString *relative in e){if(++count>1024||!SafeAppPath([path stringByAppendingPathComponent:relative],path))return Refuse(@"Unsafe app contents");}
 NSString *executable=[path stringByAppendingPathComponent:@"GPUBuddy"],*info=[path stringByAppendingPathComponent:@"Info.plist"];
 if(![HashFile(executable,NULL) isEqualToString:binaryHash]||![HashFile(info,NULL) isEqualToString:infoHash])return Refuse(@"App executable/Info.plist hash mismatch");
 NSData *infoBytes=ReadFileSafe(info);NSDictionary *plist=infoBytes?[NSPropertyListSerialization propertyListWithData:infoBytes options:NSPropertyListImmutable format:NULL error:nil]:nil;
 if(![plist[@"CFBundleIdentifier"] isEqual:@"org.ziyi.GPUBuddy"]||![plist[@"CFBundleExecutable"] isEqual:@"GPUBuddy"]||
  ![plist[@"CFBundleVersion"] isEqual:@"2"])return Refuse(@"Unexpected app bundle identity/version");
 struct stat st;if(stat(executable.fileSystemRepresentation,&st)||!(st.st_mode&0111))return Refuse(@"App executable mode invalid");
 return YES;
}
static BOOL AddTree(NSString *path,NSMutableArray *files,NSMutableArray *dirs) {
 struct stat st;if(lstat(path.fileSystemRepresentation,&st)){if(errno==ENOENT)return YES;return Refuse(@"Cache path stat failed");}
 if(!SafePath(path,NO,NO))return NO;
 if(S_ISREG(st.st_mode)){
  if(st.st_nlink!=1||st.st_size<0||st.st_size>67108864||files.count>=4096)return Refuse(@"Unsafe or oversized cache file");
  [files addObject:path];return YES;
 }
 if(!S_ISDIR(st.st_mode)||dirs.count>=1024)return Refuse(@"Unsafe or oversized cache tree");
 [dirs addObject:path];NSError *error=nil;
 NSArray *entries=[NSFileManager.defaultManager contentsOfDirectoryAtPath:path error:&error];
 if(!entries||error)return Refuse(@"Cache enumeration failed");
 for(NSString *name in [entries sortedArrayUsingSelector:@selector(compare:)])if(!AddTree([path stringByAppendingPathComponent:name],files,dirs))return NO;
 return YES;
}
static BOOL Collect(NSMutableArray *files,NSMutableArray *dirs) {
 for(NSString *p in @[@"/private/var/db/lsd",@"/private/var/mobile/Library/FrontBoard"])
  if(!AddTree(p,files,dirs))return NO;
 NSString *cache=@"/private/var/mobile/Library/Caches";
 if(!SafePath(cache,NO,NO))return NO;
 NSError *error=nil;NSArray *entries=[NSFileManager.defaultManager contentsOfDirectoryAtPath:cache error:&error];
 if(!entries||error)return Refuse(@"Mobile cache discovery failed");
 for(NSString *name in entries)if([name hasPrefix:@"com.apple.LaunchServices"]||[name hasPrefix:@"com.apple.mobile.installation"]||[name hasPrefix:@"com.apple.IconsCache"])
  if(!AddTree([cache stringByAppendingPathComponent:name],files,dirs))return NO;
 NSString *groups=@"/private/var/containers/Shared/SystemGroup";
 if(!SafePath(groups,NO,NO))return NO;
 entries=[NSFileManager.defaultManager contentsOfDirectoryAtPath:groups error:&error];
 if(!entries||error||entries.count>2048)return Refuse(@"System-group discovery failed");
 for(NSString *name in entries){
  NSString *group=[groups stringByAppendingPathComponent:name],*metadata=[group stringByAppendingPathComponent:@".com.apple.mobile_container_manager.metadata.plist"];
  struct stat st;if(lstat(metadata.fileSystemRepresentation,&st)){if(errno==ENOENT)continue;return Refuse(@"Group metadata unavailable");}
  if(!SafePath(metadata,NO,NO)||!HashFile(metadata,NULL))return Refuse(@"Unsafe group metadata");
  NSData *data=ReadFileSafe(metadata);id d=data?[NSPropertyListSerialization propertyListWithData:data options:NSPropertyListImmutable format:NULL error:nil]:nil;
  if(![d isKindOfClass:NSDictionary.class])return Refuse(@"Invalid system-group metadata plist");
  NSString *identifier=d[@"MCMMetadataIdentifier"];
  if(![identifier isKindOfClass:NSString.class])return Refuse(@"Unrecognized system-group metadata");
  if([identifier isEqual:@"systemgroup.com.apple.lsd"]||[identifier hasPrefix:@"systemgroup.com.apple.lsd."])
   if(!AddTree(group,files,dirs))return NO;
 }
 [files sortUsingSelector:@selector(compare:)];[dirs sortUsingSelector:@selector(compare:)];return YES;
}
static BOOL BackupCaches(void) {
 NSMutableArray *files=[NSMutableArray new],*dirs=[NSMutableArray new],*manifest=[NSMutableArray new];
 if(!Collect(files,dirs))return NO;
 NSString *backup=[RunDirectory stringByAppendingPathComponent:@"cache-backup"];if(!MakeDirectory(backup))return NO;
 for(NSUInteger i=0;i<files.count;i++){
  NSString *source=files[i];struct stat before,after;NSString *hash=HashFile(source,&before);
  if(!hash||BackupBytes+(uint64_t)before.st_size>268435456)return Refuse(@"Cache unstable or backup budget exceeded");
  NSData *bytes=ReadFileSafe(source);
  NSString *dest=[backup stringByAppendingPathComponent:[NSString stringWithFormat:@"%04lu.bin",(unsigned long)i]];
  if(!bytes||bytes.length!=(NSUInteger)before.st_size||!WriteNew(dest,bytes,0600)||
    ![HashFile(dest,NULL) isEqual:hash]||![HashFile(source,&after) isEqual:hash]||!SameStat(before,after))
   return Refuse(@"Cache backup/readback mismatch; registration refused");
  BackupBytes+=bytes.length;
  [manifest addObject:@{@"source":source,@"backup":dest.lastPathComponent,@"sha256":hash,@"bytes":@(before.st_size),
   @"uid":@(before.st_uid),@"gid":@(before.st_gid),@"mode":@(before.st_mode),@"mtimeSeconds":@(before.st_mtimespec.tv_sec),
   @"mtimeNanoseconds":@(before.st_mtimespec.tv_nsec)}];
 }
 NSMutableArray *files2=[NSMutableArray new],*dirs2=[NSMutableArray new];
 if(!Collect(files2,dirs2)||![files isEqual:files2]||![dirs isEqual:dirs2])return Refuse(@"Cache set changed during backup");
 for(NSDictionary *r in manifest)if(![HashFile(r[@"source"],NULL) isEqual:r[@"sha256"]])return Refuse(@"Cache changed before registration");
 NSDictionary *m=@{@"schema":@"GPD_LS_BACKUP_1",@"files":manifest,@"directories":dirs,@"bytes":@(BackupBytes),
  @"scope":@"lsd; discovered lsd systemgroup; FrontBoard; mobile LaunchServices/installation/icon caches",
  @"nontransactional":@YES,@"fullDatabaseConsistencyClaimed":@NO};
 NSData *data=[NSJSONSerialization dataWithJSONObject:m options:NSJSONWritingPrettyPrinted|NSJSONWritingSortedKeys error:nil];
 NSString *manifestPath=[backup stringByAppendingPathComponent:@"manifest.json"];
 if(!data||!WriteNew(manifestPath,data,0600)||![ReadFileSafe(manifestPath) isEqualToData:data])return Refuse(@"Backup manifest readback failed");
 Receipt[@"backupFiles"]=@(manifest.count);Receipt[@"backupBytes"]=@(BackupBytes);Receipt[@"backupVerified"]=@YES;
 return YES;
}
static BOOL ObjectSignature(NSMethodSignature *s,NSUInteger args,BOOL boolean) {
 if(!s||s.numberOfArguments!=args+2)return NO;
 const char *r=s.methodReturnType;
 if(boolean?strcmp(r,@encode(BOOL))!=0:strcmp(r,@encode(id))!=0)return NO;
 for(NSUInteger i=2;i<s.numberOfArguments;i++)if([s getArgumentTypeAtIndex:i][0]!='@')return NO;
 return YES;
}
static id InvokeObject(id target,NSString *name,id argument,BOOL one) {
 SEL sel=NSSelectorFromString(name);NSMethodSignature *s=[target methodSignatureForSelector:sel];
 if(![target respondsToSelector:sel]||!ObjectSignature(s,one?1:0,NO))return nil;
 NSInvocation *i=[NSInvocation invocationWithMethodSignature:s];i.target=target;i.selector=sel;
 if(one){__unsafe_unretained id a=argument;[i setArgument:&a atIndex:2];}
 [i invoke];__unsafe_unretained id result=nil;[i getReturnValue:&result];return result;
}
static BOOL ServiceAvailable(const char *name) {
 /* The iPhoneOS SDK omits servers/bootstrap.h. Resolve the stable Mach-port
  * function/data symbols at runtime and refuse availability if either is absent. */
 typedef kern_return_t (*LookupFn)(mach_port_t,const char *,mach_port_t *);
 static LookupFn lookup;static mach_port_t *bootstrap;static dispatch_once_t once;
 dispatch_once(&once,^{lookup=(LookupFn)dlsym(RTLD_DEFAULT,"bootstrap_look_up");
  bootstrap=(mach_port_t *)dlsym(RTLD_DEFAULT,"bootstrap_port");});
 if(!lookup||!bootstrap||*bootstrap==MACH_PORT_NULL)return NO;
 mach_port_t p=MACH_PORT_NULL;kern_return_t k=lookup(*bootstrap,name,&p);
 if(k==KERN_SUCCESS&&p!=MACH_PORT_NULL){mach_port_deallocate(mach_task_self(),p);return YES;}return NO;
}
static int Register(void) {
 if(getuid()!=0||geteuid()!=0){Refuse(@"Registrar requires root");return 10;}
 if(!PrepareStore())return 11;
 NSString *e=nil;id path=GPDCopyRootProperty(GPD_APP_PATH_PROPERTY,&e);
 NSString *binary=GPDHashString(GPDCopyRootProperty(GPD_APP_BINARY_HASH_PROPERTY,&e));
 NSString *info=GPDHashString(GPDCopyRootProperty(GPD_APP_INFO_HASH_PROPERTY,&e));
 if(!ValidateApp(path,binary,info))return 12;
 Receipt[@"appPath"]=path;Receipt[@"binarySHA256"]=binary;Receipt[@"infoSHA256"]=info;
 void *framework=dlopen("/System/Library/Frameworks/MobileCoreServices.framework/MobileCoreServices",RTLD_LAZY|RTLD_LOCAL);
 if(!framework){Refuse(@"MobileCoreServices unavailable");return 13;}
 id workspace=nil;
 for(unsigned attempt=0;attempt<30;attempt++){
  Receipt[@"availabilityAttempts"]=@(attempt+1);
  if(ServiceAvailable("com.apple.lsd.modifydb")&&ServiceAvailable("com.apple.lsd.mapdb")){
   workspace=InvokeObject(NSClassFromString(@"LSApplicationWorkspace"),@"defaultWorkspace",nil,NO);
   if(workspace)break;
  }
  if(attempt+1<30)usleep(2000000);
 }
 if(!workspace){Refuse(@"LaunchServices unavailable after bounded readiness retries");return 14;}
 SEL selector=NSSelectorFromString(@"registerApplication:");NSMethodSignature *s=[workspace methodSignatureForSelector:selector];
 if(![workspace respondsToSelector:selector]||!ObjectSignature(s,1,YES)){
  Refuse(@"registerApplication: unavailable or incompatible signature");return 15;
 }
 if(!BackupCaches()||!ValidateApp(path,binary,info))return 16;
 Receipt[@"selector"]=@"registerApplication:";Receipt[@"mutationAttempts"]=@1;
 NSInvocation *call=[NSInvocation invocationWithMethodSignature:s];call.target=workspace;call.selector=selector;
 __unsafe_unretained NSURL *url=[NSURL fileURLWithPath:path isDirectory:YES];[call setArgument:&url atIndex:2];
 [call invoke];BOOL registered=NO;[call getReturnValue:&registered];Receipt[@"registrationAPIReturn"]=@(registered);
 if(!registered){Refuse(@"LaunchServices rejected app registration; no mutation retry");return 17;}
 for(unsigned attempt=0;attempt<5;attempt++){
  id proxy=InvokeObject(NSClassFromString(@"LSApplicationProxy"),@"applicationProxyForIdentifier:",@"org.ziyi.GPUBuddy",YES);
  id registeredURL=InvokeObject(proxy,@"bundleURL",nil,NO);
  if([registeredURL isKindOfClass:NSURL.class]&&[[registeredURL path] isEqual:path]){
   Receipt[@"postqueryBundlePath"]=path;Receipt[@"postqueryPathMatches"]=@YES;Failure=@"";return 0;
  }
  if(attempt+1<5)usleep(1000000);
 }
 Refuse(@"Registration API returned success but bundle path postquery did not match");return 18;
}
int main(int argc,char **argv){
 (void)argv;@autoreleasepool{
  Receipt=[@{@"schema":@"GPD_REGISTRATION_1",@"backupVerified":@NO,@"registrationAPIReturn":@NO,
   @"postqueryPathMatches":@NO,@"nativeRegistrationProven":@NO}mutableCopy];
  if(argc!=1){Log(@"Arguments refused; kernel-pinned app only");return 2;}
  /* Private IPC can stall. Bound the entire process; launchd has no KeepAlive. */
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW,90*NSEC_PER_SEC),dispatch_get_global_queue(QOS_CLASS_UTILITY,0),^{
   Log(@"90-second registrar watchdog expired; no automatic retry; inspect partial backup/receipt");
   if(RunDirectory){NSData *d=[@"{\"schema\":\"GPD_REGISTRATION_1\",\"result\":\"WATCHDOG_TIMEOUT\",\"exitCode\":90,\"registrationOutcomeUnknown\":true}\n" dataUsingEncoding:NSUTF8StringEncoding];
    (void)WriteNew([RunDirectory stringByAppendingPathComponent:@"timeout.json"],d,0600);}_exit(90);
  });
  int result=99;
  @try{result=Register();}@catch(NSException *exception){Refuse([@"Private registration exception: " stringByAppendingString:exception.name]);}
  Receipt[@"exitCode"]=@(result);SaveReceipt(result==0?@"REGISTRATION_API_AND_PATH_CONFIRMED":@"REGISTRATION_REFUSED");return result;
 }
}
