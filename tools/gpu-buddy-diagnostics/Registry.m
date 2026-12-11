/* SPDX-License-Identifier: MIT */
#import "Registry.h"
#include <dlfcn.h>
#include <mach/mach.h>
#include <mach/mach_time.h>

id GPDCopyRootProperty(const char *name, NSString **error) {
 typedef uint32_t (*RootFn)(mach_port_t);
 typedef CFTypeRef (*PropertyFn)(uint32_t,CFStringRef,CFAllocatorRef,uint32_t);
 typedef kern_return_t (*ReleaseFn)(uint32_t);
 static void *library;static RootFn root;static PropertyFn property;static ReleaseFn release;
 static dispatch_once_t once;
 dispatch_once(&once,^{
  library=dlopen("/System/Library/Frameworks/IOKit.framework/IOKit",RTLD_LAZY|RTLD_LOCAL);
  if(library){root=(RootFn)dlsym(library,"IORegistryGetRootEntry");
   property=(PropertyFn)dlsym(library,"IORegistryEntryCreateCFProperty");
   release=(ReleaseFn)dlsym(library,"IOObjectRelease");}
 });
 if(!root||!property||!release){if(error)*error=@"IOKit diagnostic APIs unavailable";return nil;}
 uint32_t entry=root(MACH_PORT_NULL);
 if(!entry){if(error)*error=@"IORegistry root unavailable";return nil;}
 CFStringRef key=CFStringCreateWithCString(NULL,name,kCFStringEncodingUTF8);
 CFTypeRef value=key?property(entry,key,kCFAllocatorDefault,0):NULL;
 if(key)CFRelease(key);release(entry);
 if(!value){if(error)*error=@"Kernel diagnostic property missing";return nil;}
 return CFBridgingRelease(value);
}
NSString *GPDHashString(id value) {
 if([value isKindOfClass:NSData.class]&&[value length]==32){
  const unsigned char *b=[value bytes];NSMutableString *s=[NSMutableString stringWithCapacity:64];
  for(unsigned i=0;i<32;i++)[s appendFormat:@"%02x",b[i]];return s;
 }
 if([value isKindOfClass:NSString.class]&&[value length]==64&&
  [value rangeOfCharacterFromSet:[[NSCharacterSet characterSetWithCharactersInString:@"0123456789abcdef"] invertedSet]].location==NSNotFound)return value;
 return nil;
}
uint64_t GPDMonotonicNS(void) {
 mach_timebase_info_data_t t;mach_timebase_info(&t);
 uint64_t v=mach_absolute_time();return (v/t.denom)*t.numer+(v%t.denom)*t.numer/t.denom;
}
