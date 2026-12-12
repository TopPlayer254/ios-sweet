"""Actual G37 delivery/approval/app metadata functions with explicit PC peers.

Capsule parser and VFS are peers here; actual parser is tested separately.
No phone or persistent root filesystem operation occurs.
"""
from pathlib import Path
import argparse,hashlib,json,os,subprocess

def function(s,marker):
 a=s.index(marker);b=s.index('{',a)+1;n=1
 while n:n+=(s[b]=='{')-(s[b]=='}');b+=1
 return s[a:b]

def main():
 p=argparse.ArgumentParser();p.add_argument('--source-root',type=Path,required=True);p.add_argument('--out',type=Path,required=True);p.add_argument('--cc',default='cc');a=p.parse_args()
 root=a.source_root;adt=root/'bsd/dev/ziyi_g36_assets/assets_adt.c';service=root/'iokit/Kernel/ZiyiRuntimeService.cpp'
 src=adt.read_text();svc=service.read_text();out=a.out.resolve();out.mkdir(parents=True,exist_ok=False)
 for marker in ['static int delivery_authorize(', 'static int board_approve(']:
  assert 'ziyi_gpu_runtime_ready' not in function(src,marker),'app approval still depends on GPU'
 publisher=function(svc,'extern "C" int ziyi_gpu_runtime_publish_with_bundle(')
 assert '!ziyi_gpu_runtime_ready()' in publisher and 'facts.chip_id!=0x06060201' in publisher
 assert 'facts.flags!=NativeAdrenoDeviceClientIova' in publisher
 c=r'''#include "assets_adt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"CHECK line%d: %s\n",__LINE__,#x);abort();}}while(0)
typedef uintptr_t vm_offset_t;
static struct g36_asset_delivery_policy delivery_policy;
static struct g36_asset_adt_receipt delivery_adt;
static unsigned gpu,metadata_calls,publisher_calls,ready_calls,validate_calls,entry_calls;
static unsigned validator_bad,entry_bad,metadata_bad,publish_bad,missing_binary,missing_info;
static unsigned current_present=1,current_is_init=1,current_pid=1,preuser=2,assets=1,root_valid=1,args_present=1;
static char capsule[128];static void*initproc=(void*)1;
static void *current_proc(void){return !current_present?NULL:current_is_init?initproc:(void*)2;}
static unsigned proc_pid(void*p){(void)p;return current_pid;}
static int PE_parse_boot_argn(const char*k,void*v,size_t n){CHECK(n==4);if(!args_present)return 0;*(unsigned*)v=!strcmp(k,"ziyi_gpu_preuser")?preuser:assets;return 1;}
int ziyi_gpu_assets_current_root_valid(void){return root_valid;}
static int ziyi_gpu_runtime_ready(void){ready_calls++;return (int)gpu;}
static vm_offset_t ml_static_ptovirt(vm_offset_t p){CHECK(p==(vm_offset_t)capsule);return p;}
static int g36_assets_validate_peer(const void*b,size_t n,const uint8_t pin[32],struct g36_asset_view*v){
 CHECK(b==capsule&&n==sizeof(capsule)&&!memcmp(pin,delivery_policy.capsule_sha,32));validate_calls++;
 if(validator_bad)return G36_ASSET_HASH;
 memset(v,0,sizeof(*v));v->count=2;return 0;
}
static uint8_t binary_sha[32]={0xa5},info_sha[32]={0x5a};
static int g36_assets_entry_peer(const struct g36_asset_view*v,unsigned i,struct g36_asset_entry*e){
 CHECK(v->count==2&&i<2);entry_calls++;if(entry_bad)return G36_ASSET_WIRE;
 memset(e,0,sizeof(*e));e->kind=G36_ASSET_FILE;
 e->path=i?(missing_info?"/bad":"/Applications/GPUBuddy-g36-1234abcd.app/Info.plist"):(missing_binary?"/bad":"/Applications/GPUBuddy-g36-1234abcd.app/GPUBuddy");
 e->sha=i?info_sha:binary_sha;return 0;
}
#define g36_assets_validate g36_assets_validate_peer
#define g36_assets_entry g36_assets_entry_peer
static size_t test_strlcat(char*d,const char*s,size_t n){size_t len=strlen(d),sn=strlen(s);if(len<n){size_t copy=sn<n-len-1?sn:n-len-1;memcpy(d+len,s,copy);d[len+copy]=0;}return len+sn;}
#define strlcat test_strlcat
static int ziyi_gpu_diag_app(const char*p,const uint8_t b[32],const uint8_t i[32]){
 CHECK(!publisher_calls&&!strcmp(p,"/Applications/GPUBuddy-g36-1234abcd.app")&&!memcmp(b,binary_sha,32)&&!memcmp(i,info_sha,32));metadata_calls++;return !metadata_bad;
}
static int ziyi_gpu_runtime_publish_with_bundle(const char*p){CHECK(metadata_calls==1&&!strcmp(p,"NativeAdrenoMetal-g36-1234abcd"));publisher_calls++;return gpu&&!publish_bad;}
'''+function(src,'static int board_approve(')+function(src,'static int delivery_authorize(')+function(src,'static int delivery_publish(')+r'''
static void reset(void){
 memset(&delivery_policy,0,sizeof(delivery_policy));memset(&delivery_adt,0,sizeof(delivery_adt));
 delivery_policy.cookie=&delivery_adt;delivery_policy.approve=board_approve;
 delivery_policy.capsule_sha[0]=1;delivery_policy.asset_id[0]=2;delivery_policy.rollback_evidence_sha[0]=3;
 delivery_adt.physical=(uint64_t)(uintptr_t)capsule;delivery_adt.bytes=sizeof(capsule);
 gpu=metadata_calls=publisher_calls=ready_calls=validate_calls=entry_calls=0;
 validator_bad=entry_bad=metadata_bad=publish_bad=missing_binary=missing_info=0;
 current_present=current_is_init=current_pid=assets=root_valid=args_present=1;preuser=2;
}
static struct g36_asset_receipt receipt(unsigned state){
 struct g36_asset_receipt r;memset(&r,0,sizeof(r));r.state=state;r.count=r.verified=2;r.created=state==G36_ASSET_READY?2:0;
 memcpy(r.asset_id,delivery_policy.asset_id,32);memcpy(r.capsule_sha,delivery_policy.capsule_sha,32);
 strcpy(r.app_basename,"GPUBuddy-g36-1234abcd.app");strcpy(r.plugin_name,"NativeAdrenoMetal-g36-1234abcd");return r;
}
int main(void){
 /* Callback types are actual declarations from assets_adt.h/assets_vfs.h. */
 struct g36_asset_boot_request request={0};request.authorize=delivery_authorize;request.publish=delivery_publish;
 for(unsigned ready=0;ready<2;ready++){
  reset();gpu=ready;CHECK(!delivery_authorize(&delivery_policy)&&!ready_calls);
  for(unsigned reused=0;reused<2;reused++){
   reset();gpu=ready;struct g36_asset_receipt r=receipt(reused?G36_ASSET_REUSED:G36_ASSET_READY);
   CHECK(!request.publish(&delivery_policy,&r));CHECK(metadata_calls==1&&publisher_calls==1&&validate_calls==1&&entry_calls==2);
  }
 }
 for(unsigned i=0;i<9;i++){
  reset();if(i==0)current_present=0;if(i==1)current_is_init=0;if(i==2)current_pid=2;if(i==3)preuser=1;
  if(i==4)assets=0;if(i==5)args_present=0;if(i==6)root_valid=0;if(i==7)delivery_policy.rollback_evidence_sha[0]=0;
  if(i==8)delivery_policy.approve=NULL;
  CHECK(request.authorize(&delivery_policy));CHECK(!metadata_calls&&!publisher_calls&&!ready_calls);
 }
 reset();CHECK(delivery_authorize(NULL)==EPERM);CHECK(board_approve(NULL,&delivery_policy)==EPERM);
 reset();struct g36_asset_delivery_policy copy=delivery_policy;CHECK(board_approve(&delivery_adt,&copy)==EPERM);
 for(unsigned bad=0;bad<16;bad++){
  reset();struct g36_asset_receipt r=receipt(G36_ASSET_READY);
  if(bad==0)r.error=1;if(bad==1)r.state=G36_ASSET_INSTALLING;if(bad==2)r.created--;
  if(bad==3)r.verified--;if(bad==4)r.count=r.created=r.verified=0;if(bad==5)r.asset_id[0]^=1;
  if(bad==6)r.capsule_sha[0]^=1;if(bad==7){r.state=G36_ASSET_REUSED;r.created=1;}
  if(bad==8){r.state=G36_ASSET_REUSED;r.created=0;r.removed=1;}
  if(bad==9)validator_bad=1;if(bad==10)entry_bad=1;if(bad==11)missing_binary=1;if(bad==12)missing_info=1;
  if(bad==13)r.count=r.created=r.verified=1; /* self-consistent incomplete READY receipt */
  if(bad==14)r.removed=1;
  if(bad==15){r.state=G36_ASSET_REUSED;r.created=0;r.count=r.verified=1;}
  CHECK(delivery_publish(&delivery_policy,&r));CHECK(!metadata_calls&&!publisher_calls);
 }
 reset();struct g36_asset_receipt r=receipt(G36_ASSET_READY);CHECK(delivery_publish(&delivery_policy,NULL)==EPERM);
 reset();r=receipt(G36_ASSET_READY);metadata_bad=1;CHECK(delivery_publish(&delivery_policy,&r)==EIO&&metadata_calls==1&&!publisher_calls);
 reset();r=receipt(G36_ASSET_READY);gpu=1;publish_bad=1;CHECK(delivery_publish(&delivery_policy,&r)==EIO&&metadata_calls==1&&publisher_calls==1);
 reset();r=receipt(G36_ASSET_READY);gpu=0;publish_bad=1;CHECK(!delivery_publish(&delivery_policy,&r)&&metadata_calls==1&&publisher_calls==1);
 puts("G37_ACTUAL_DELIVERY_APPROVAL_PASS gpu0And1 newAndReused boardPhaseRootRollback guards metadataBeforePublisher callbackTypes");
}
'''
 (out/'delivery.c').write_text(c)
 cpp=r'''#include "GPUStatus.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"CHECK line%d: %s\n",__LINE__,#x);abort();}}while(0)
static unsigned failAt,propertyCalls,marked,snapshots,rootMissing,allocFailAt,allocCalls,liveData,releaseCalls;
static const char*keys[3];
class OSObject{unsigned refs=1;public:virtual~OSObject(){}void retain(){refs++;}void release(){releaseCalls++;CHECK(refs);if(!--refs)delete this;}};
class OSData:public OSObject{public:uint8_t bytes[32];~OSData(){CHECK(liveData);liveData--;}
 static OSData*withBytes(const void*p,unsigned n){CHECK(p&&n==32);if(++allocCalls==allocFailAt)return nullptr;OSData*d=new OSData;liveData++;memcpy(d->bytes,p,n);return d;}
};
class IORegistryEntry{public:
 OSData*data[2]={};
 void clear(){for(auto&d:data)if(d){d->release();d=nullptr;}}
 static IORegistryEntry*getRegistryRoot(){static IORegistryEntry r;return rootMissing?nullptr:&r;}
 bool setProperty(const char*k,OSObject*p){CHECK(p&&propertyCalls<2);unsigned i=propertyCalls;keys[propertyCalls++]=k;if(propertyCalls==failAt)return false;CHECK(!data[i]);p->retain();data[i]=static_cast<OSData*>(p);return true;}
 bool setProperty(const char*k,const char*p){CHECK(p&&propertyCalls==2);keys[propertyCalls++]=k;return propertyCalls!=failAt;}
};
static void ziyi_gpu_diag_mark_assets(){CHECK(propertyCalls==3);marked++;}
extern "C" void ziyi_gpu_diag_publish_snapshot(void){CHECK(marked==1);snapshots++;}
'''+function(svc,'extern "C" int ziyi_gpu_diag_app(')+r'''
static void reset(){rootMissing=0;IORegistryEntry::getRegistryRoot()->clear();CHECK(!liveData);failAt=propertyCalls=marked=snapshots=allocFailAt=allocCalls=releaseCalls=0;memset(keys,0,sizeof(keys));}
int main(){uint8_t binary[32]={1},info[32]={2};const char*valid="/Applications/GPUBuddy-g36-1234abcd.app";
 const char*invalid[]={"","/Applications/GPUBuddy.app","/Applications/GPUBuddy-g36-.app","/Applications/GPUBuddy-g36-123.app","/Applications/GPUBuddy-g36-1234ABCD.app","/Applications/GPUBuddy-g36-1234abcd.app/x","/Applications/GPUBuddy-g36-1234abcd.appx","/Applications/GPUBuddy-g36-1234abcd0.app","/tmp/GPUBuddy-g36-1234abcd.app"};
 for(const char*p:invalid){reset();CHECK(!ziyi_gpu_diag_app(p,binary,info)&&!propertyCalls&&!marked&&!snapshots);}
 reset();CHECK(!ziyi_gpu_diag_app(nullptr,binary,info));CHECK(!ziyi_gpu_diag_app(valid,nullptr,info));CHECK(!ziyi_gpu_diag_app(valid,binary,nullptr));CHECK(!propertyCalls);
 reset();rootMissing=1;CHECK(!ziyi_gpu_diag_app(valid,binary,info)&&!propertyCalls);
 for(unsigned i=1;i<=2;i++){reset();allocFailAt=i;CHECK(!ziyi_gpu_diag_app(valid,binary,info));CHECK(allocCalls==i&&!propertyCalls&&!liveData&&!marked&&!snapshots&&releaseCalls==i-1);}
 for(unsigned i=1;i<=3;i++){reset();failAt=i;CHECK(!ziyi_gpu_diag_app(valid,binary,info));CHECK(propertyCalls==i&&!marked&&!snapshots&&releaseCalls==2);CHECK(liveData==(i==1?0:i==2?1:2));}
 reset();CHECK(ziyi_gpu_diag_app(valid,binary,info)&&propertyCalls==3&&marked==1&&snapshots==1);
 CHECK(liveData==2&&allocCalls==2&&releaseCalls==2);IORegistryEntry*r=IORegistryEntry::getRegistryRoot();CHECK(!memcmp(r->data[0]->bytes,binary,32)&&!memcmp(r->data[1]->bytes,info,32));
 binary[0]=3;info[0]=4;CHECK(r->data[0]->bytes[0]==1&&r->data[1]->bytes[0]==2);
 CHECK(!strcmp(keys[0],GPD_APP_BINARY_HASH_PROPERTY)&&!strcmp(keys[1],GPD_APP_INFO_HASH_PROPERTY)&&!strcmp(keys[2],GPD_APP_PATH_PROPERTY));
 reset();CHECK(!liveData);
 puts("G37_ACTUAL_APP_METADATA_PASS exactVersionedPath binaryInfoBeforePath propertyRefusals allocationRefusals copiedImmutableHashes balancedOwnership noRuntimeDependency");}
'''
 (out/'metadata.cpp').write_text(cpp)
 env=dict(os.environ);cc=Path(a.cc)
 if cc.is_file():env['PATH']=str(cc.resolve().parent)+os.pathsep+env['PATH']
 env.update(ASAN_OPTIONS='abort_on_error=1',UBSAN_OPTIONS='halt_on_error=1')
 commands=[]
 for unit,ext in [('delivery','.c'),('metadata','.cpp')]:
  cmd=[a.cc,'-std=c11'if ext=='.c'else'-std=c++17','-O1','-g','-Wall','-Wextra','-Werror','-Wno-unused-parameter','-fsanitize=address,undefined',
   '-I'+str(root/'bsd/dev/ziyi_g36_assets'),'-I'+str(root/'iokit/Kernel'),str(out/(unit+ext)),'-o',str(out/(unit+'.exe'))]
  if ext=='.cpp':cmd[0]=str(cc.with_name('clang++.exe'))if cc.name=='clang.exe'else'c++'
  for label,args in [('compile',cmd),('run',[str(out/(unit+'.exe'))])]:
   q=subprocess.run(args,env=env,capture_output=True,text=True);(out/(unit+'-'+label+'.log')).write_text(q.stdout+q.stderr);assert not q.returncode,q.stdout+q.stderr
  commands.append(cmd)
 result=dict(result='G37_ACTUAL_INDEPENDENT_DELIVERY_AND_METADATA_PEERS_PASS',sourceSHA256={str(v.relative_to(root)):hashlib.sha256(v.read_bytes()).hexdigest()for v in [adt,service]},commands=commands,
  actualFunctions=['delivery_authorize','board_approve','delivery_publish','ziyi_gpu_diag_app'],OSVFSRegistryPeers=True,capsuleValidatorMocked=True,
  fullVFSReuseTest='Separate test-g37-publish-reuse-20261211.py',parserTest='Separate actual flag3 parser suite',nativeExecution=False,phoneOperated=False)
 (out/'audit.json').write_text(json.dumps(result,indent=2)+'\n');print(result['result'])

if __name__=='__main__':main()
