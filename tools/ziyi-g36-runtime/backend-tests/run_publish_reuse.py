"""G37 actual reuse/publisher with explicit OS/VFS/diagnostics peers; not native proof."""
from pathlib import Path
import argparse,json,hashlib,os,subprocess

def function(s,marker):
    a=s.index(marker);b=s.index('{',a)+1;n=1
    while n:n+=(s[b]=='{')-(s[b]=='}');b+=1
    return s[a:b]

def main():
    p=argparse.ArgumentParser();p.add_argument('--source-root',type=Path,required=True);p.add_argument('--out',type=Path,required=True);p.add_argument('--cc',default='cc');a=p.parse_args()
    vfs=a.source_root/'bsd/dev/ziyi_g36_assets/assets_vfs.c';svc=a.source_root/'iokit/Kernel/ZiyiRuntimeService.cpp'
    vs=vfs.read_text();ss=svc.read_text();reuse=function(vs,'static int av_verify_existing(')
    for forbidden in ['av_create(', 'av_newdir(', 'av_remove(', 'UIO_WRITE','FWRITE','VNOP_FSYNC','vnode_setattr']:
        assert forbidden not in reuse
    assert 'O_NOFOLLOW_ANY' in reuse and 'FREAD' in reuse and 'G36_ASSET_REUSED' in reuse
    out=a.out.resolve();out.mkdir(parents=True,exist_ok=False)
    c=r'''#include "assets.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <fcntl.h>
#define CHECK(x) do{if(!(x))abort();}while(0)
#ifndef FREAD
#define FREAD 1
#endif
#ifndef O_NOFOLLOW_ANY
#define O_NOFOLLOW_ANY 0x40000000
#endif
#define NULLVP NULL
#define bzero(p,n) memset(p,0,n)
typedef void *vnode_t;
struct av_context{void *context;};
static struct {void*blob;size_t bytes;unsigned char capsule_sha[32];}av_request;
static struct g36_asset_receipt av_receipt;
static struct g36_asset_view fixture;
static unsigned bad,opens,closes,auths,current;
static unsigned char digest[32]={42},zero[32];
static struct g36_asset_entry entries[2]={{"/Applications/new.app",NULL,zero,0,G36_ASSET_DIR,0755},{"/Applications/new.app/binary",NULL,digest,5,G36_ASSET_FILE,0755}};
static int g36_assets_validate_peer(const void*b,size_t n,const unsigned char*h,struct g36_asset_view*v){(void)b;(void)n;(void)h;if(bad==1)return G36_ASSET_HASH;*v=fixture;return 0;}
static int g36_assets_entry_peer(const struct g36_asset_view*v,unsigned i,struct g36_asset_entry*e){(void)v;*e=entries[i];return 0;}
#define g36_assets_validate g36_assets_validate_peer
#define g36_assets_entry g36_assets_entry_peer
static int av_authorize(void*c,const struct g36_asset_view*v){(void)c;(void)v;auths++;return bad==2?EPERM:0;}
static int vnode_open(const char*p,int f,int m,int z,vnode_t*out,void*c){(void)m;(void)z;(void)c;CHECK(f==(FREAD|O_NOFOLLOW_ANY));current=strcmp(p,entries[0].path)!=0;opens++;if(bad==3&&current)return ENOENT;*out=(void*)1;return 0;}
static int vnode_close(vnode_t p,int f,void*c){(void)p;(void)c;CHECK(f==FREAD);closes++;return bad==4?EIO:0;}
static int av_snapshot(struct av_context*c,vnode_t p,const struct g36_asset_entry*e,struct g36_asset_ledger*j){(void)c;(void)p;if(bad==5)return EPERM;j->snapshot_valid=1;j->fileid=100+current;j->mode=e->mode;j->observed_bytes=e->bytes;if(e->sha)memcpy(j->observed_sha,e->sha,32);if(bad==6)j->observed_sha[0]^=1;if(bad==7)j->mode^=1;if(bad==8)j->observed_bytes++;return 0;}
'''+function(vs,'static int av_reuse_error(')+reuse+r'''
static void reset(void){memset(&av_receipt,0,sizeof(av_receipt));av_receipt.state=G36_ASSET_REFUSED;av_receipt.failed_state=G36_ASSET_PREFLIGHT;av_receipt.error=G36_ASSET_NATIVE;av_receipt.native_error=EEXIST;opens=closes=auths=0;bad=0;}
int main(void){struct av_context c={0};fixture.count=2;strcpy(fixture.plugin_name,"NativeAdrenoMetal-g36-0123abcd");reset();CHECK(!av_verify_existing(&c));CHECK(av_receipt.state==G36_ASSET_REUSED&&av_receipt.created==0&&av_receipt.verified==2&&opens==2&&closes==2&&auths==3);CHECK(!strcmp(av_receipt.plugin_name,fixture.plugin_name));
 for(unsigned i=1;i<=8;i++){reset();bad=i;CHECK(av_verify_existing(&c));CHECK(!av_receipt.created&&!av_receipt.removed);CHECK(opens==closes+(bad==3));CHECK(!av_receipt.plugin_name[0]);}
 for(unsigned i=0;i<5;i++){reset();if(i==0)av_receipt.created=1;if(i==1)av_receipt.journal[9].snapshot_valid=1;if(i==2)av_receipt.journal[9].created=1;if(i==3)av_receipt.failed_state=G36_ASSET_INSTALLING;if(i==4)av_receipt.native_error=EPERM;CHECK(av_verify_existing(&c)==EINVAL);CHECK(!opens&&!closes);}
 puts("G36_ACTUAL_READONLY_REUSE_PASS completeSet zeroCreates noFollow thirteenRefusals OS_VFS_capsulePeers");}
'''
    (out/'reuse.c').write_text(c)
    # Actual publisher and class initializer; peers deliberately model IOKit lifecycle.
    cpp=r'''#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <new>
#define CHECK(x) do{if(!(x))abort();}while(0)
enum{kOSReturnSuccess=0,kIOReturnSuccess=0,kIOReturnNotReady=1,kIOReturnBadArgument=2,kIOReturnNoMemory=3,kIOReturnNoResources=4,NativeAdrenoMethodGetDeviceInfo=15,NativeAdrenoDeviceClientIova=1};
static unsigned failAt,releaseCount,detachCount,registerCount,initCalls;
static unsigned diagnosticRefusals,diagnosticSuccesses,diagnosticStage;
static uint32_t diagnosticCode;
static void ziyi_gpu_diag_publication(unsigned stage,uint32_t code){diagnosticRefusals++;diagnosticStage=stage;diagnosticCode=code;}
static void ziyi_gpu_diag_published(){diagnosticSuccesses++;}
struct OSMetaClass {static void*preModLoad(const char*){return failAt==40?nullptr:(void*)1;}static uint32_t postModLoad(void*){return failAt==41?0xdead:0;}};
static OSMetaClass m[5];
static const OSMetaClass*registry[4];
class IOService {public:virtual~IOService(){}static IOService*getPlatform(){static IOService p;return failAt==5?nullptr:&p;}bool init(){return failAt!=7;}void setName(const char*){}bool setProperty(const char*,const char*){return failAt!=8;}bool setProperty(const char*,uint32_t,unsigned){return failAt!=8;}bool attach(IOService*){return failAt!=9;}bool start(IOService*){return failAt!=10;}void detach(IOService*){detachCount++;}void release(){releaseCount++;delete this;}void registerService(){registerCount++;}};
class IOAccelerator{public:static constexpr const OSMetaClass*metaClass=&m[0];};
class IOAcceleratorES{public:static constexpr const OSMetaClass*metaClass=&m[1];};
class AGXDeviceUserClient{public:static constexpr const OSMetaClass*metaClass=&m[2];};
class AGXAccelerator:public IOService{public:static constexpr const OSMetaClass*metaClass=&m[3];static void*operator new(size_t n)noexcept{return failAt==6?nullptr:malloc(n);}static void operator delete(void*p)noexcept{free(p);}};
static const char*names[]={"IOAccelerator","IOAcceleratorES","AGXDeviceUserClient","AGXAccelerator"};
static const OSMetaClass*findClass(const char*name){for(unsigned i=0;i<4;i++)if(!strcmp(name,names[i]))return registry[i];return nullptr;}
static void ziyi_runtime_service_static_init(){initCalls++;for(unsigned i=0;i<4;i++)registry[i]=failAt==42?nullptr:&m[i];}
static struct{const char*name;}g_kernel_kmod_info={"com.apple.kernel"};
static AGXAccelerator*published;
static bool classInitializationAttempted;
static unsigned publicationStage,classStage,classPresent,classOwned;
static uint32_t publicationCode,classCode;
struct NativeAdrenoAbiDeviceInfo{uint32_t chip_id,flags;};
static int ziyi_gpu_runtime_ready(){return failAt!=12;}
static int ziyi_gpu_runtime_method(unsigned,const void*,size_t,void*out,size_t*bytes){if(failAt==2)return 99;auto*f=(NativeAdrenoAbiDeviceInfo*)out;f->chip_id=0x06060201;f->flags=failAt==3?0:1;*bytes=sizeof(*f);return 0;}
static void IOLog(const char*,...){}
'''+function(ss,'int publicationRefused(')+function(ss,'bool validBundle(')+function(ss,'bool initializeClasses(')+function(ss,'extern "C" int ziyi_gpu_runtime_publish_with_bundle(')+r'''
static void reset(void){if(published){delete published;published=nullptr;}memset(registry,0,sizeof(registry));classInitializationAttempted=false;publicationStage=classStage=classPresent=classOwned=publicationCode=classCode=0;failAt=releaseCount=detachCount=registerCount=initCalls=diagnosticRefusals=diagnosticSuccesses=diagnosticStage=diagnosticCode=0;}
int main(){const char*name="NativeAdrenoMetal-g36-0123abcd";for(unsigned stage=1;stage<=10;stage++){reset();failAt=stage==1?12:stage==4?40:stage;CHECK(!ziyi_gpu_runtime_publish_with_bundle(name));CHECK(publicationStage==stage&&!published&&!registerCount);CHECK(diagnosticRefusals==1&&diagnosticStage==stage&&diagnosticCode==publicationCode&&!diagnosticSuccesses);if(stage>=7)CHECK(releaseCount==1);if(stage==10)CHECK(detachCount==1);}
 reset();CHECK(!ziyi_gpu_runtime_publish_with_bundle("Other")&&publicationStage==1);reset();CHECK(ziyi_gpu_runtime_publish_with_bundle(name)&&publicationStage==11&&registerCount==1&&classStage==8);CHECK(!diagnosticRefusals&&diagnosticSuccesses==1);CHECK(!ziyi_gpu_runtime_publish_with_bundle(name)&&publicationStage==1&&registerCount==1);CHECK(diagnosticRefusals==1&&diagnosticStage==1&&diagnosticSuccesses==1);
 reset();for(unsigned i=0;i<4;i++)registry[i]=&m[i];CHECK(initializeClasses()&&classStage==2&&classPresent==4&&classOwned==4&&!initCalls);
 reset();registry[0]=&m[4];CHECK(!initializeClasses()&&classStage==2&&classPresent==1&&!classOwned);
 reset();classInitializationAttempted=true;CHECK(!initializeClasses()&&classStage==3&&!initCalls);
 reset();failAt=41;CHECK(!initializeClasses()&&classStage==6&&classCode==0xdead);
 reset();failAt=42;CHECK(!initializeClasses()&&classStage==7&&!classPresent);
 reset();puts("G37_ACTUAL_PUBLISHER_STAGES_PASS tenRefusals success classCollision postModCode preexistingIdentity boundedLifecycle diagnosticRefusalAndSuccessCallbacks IOKitPeers");}
'''
    (out/'publisher.cpp').write_text(cpp)
    env=dict(os.environ);cc=Path(a.cc)
    if cc.is_file():env['PATH']=str(cc.resolve().parent)+os.pathsep+env['PATH']
    env.update(ASAN_OPTIONS='abort_on_error=1',UBSAN_OPTIONS='halt_on_error=1')
    commands=[]
    for unit in ['reuse','publisher']:
        src=out/(unit+('.c'if unit=='reuse'else'.cpp'));exe=out/(unit+'.exe')
        cmd=[a.cc,'-std=c11'if unit=='reuse'else'-std=c++17','-O1','-g','-Wall','-Wextra','-Werror','-Wno-unused-parameter','-fsanitize=address,undefined','-I'+str(a.source_root/'bsd/dev/ziyi_g36_assets'),str(src),'-o',str(exe)]
        if unit=='publisher':cmd[0]=str(cc.with_name('clang++.exe')) if cc.name=='clang.exe' else 'c++'
        for label,args in [('compile',cmd),('run',[str(exe)])]:
            q=subprocess.run(args,env=env,capture_output=True,text=True);(out/(unit+'-'+label+'.log')).write_text(q.stdout+q.stderr);assert not q.returncode,q.stdout+q.stderr
        commands.append(cmd)
    (out/'audit.json').write_text(json.dumps(dict(result='G37_ACTUAL_REUSE_AND_PUBLISHER_POLICY_MODELS_PASS',OSVFSIOKitPeers=True,diagnosticsCallbacksAsserted=True,capsuleValidatorMocked=True,sourceSHA256={str(p.relative_to(a.source_root)):hashlib.sha256(p.read_bytes()).hexdigest()for p in [vfs,svc]},commands=commands,nativeExecution=False,phoneOperated=False),indent=2)+'\n')
    print('G37_ACTUAL_REUSE_AND_PUBLISHER_POLICY_MODELS_PASS')

if __name__=='__main__':main()
