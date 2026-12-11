"""ASAN/UBSAN OS-peer model of extracted actual G37 runtime diagnostic functions.

No device access; no XNU ABI/native GPU evidence. Source is frozen in --out.
Portable invocation: --source-root <xnu/files> --out <new-dir> --cc cc.
"""
from pathlib import Path
import argparse, hashlib, json, os, re, shutil, subprocess

ROOT = Path(__file__).resolve().parents[1]
FUNCTIONS = ['gpdNow','gpdComplete','ziyi_gpu_runtime_ready',
             'ziyi_gpu_runtime_set_device_info','ziyi_gpu_diag_boot',
             'ziyi_gpu_diag_publication','ziyi_gpu_diag_published',
             'ziyi_gpu_diag_mark_assets','ziyi_gpu_diag_frame',
             'ziyi_gpu_diag_facts','ziyi_gpu_diag_snapshot']

def extract(text, name):
    pattern = r'^(?:extern "C" )?[^\n;{}]*\b'+re.escape(name)+r'\([^\n;{}]*\)\s*\{'
    matches = list(re.finditer(pattern, text, re.M))
    assert len(matches)==1, (name,len(matches))
    m=matches[0]; pos=m.end(); depth=1
    while depth:
        if text[pos]=='{': depth+=1
        elif text[pos]=='}': depth-=1
        pos+=1
    return text[m.start():pos],text[:m.start()].count('\n')+1

PRELUDE=r'''
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "GPUStatus.h"
#include "ZiyiRuntimeFacts.h"
static_assert(sizeof(gpd_status)==128,"actual wire ABI");
static_assert(sizeof(gpd_facts)==64,"actual facts ABI");
unsigned checks=0,cases=0;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"FAIL line %u: %s\n",__LINE__,#x);abort();}}while(0)
using IOLock=int;
struct zrb_boot_view {void*cookie;int(*read32)(void*,uint64_t,uint32_t*);};
struct zrb_vm {zrb_boot_view boot;struct {unsigned poisoned;}d;};
static uint64_t modelNow;
static unsigned lockCalls,unlockCalls,readCalls,guardCalls,guardError,readFail;
static uint32_t words[5];
static IOLock modelGate;
static uint64_t mach_absolute_time(){return modelNow;}
static void absolutetime_to_nanoseconds(uint64_t t,uint64_t*n){*n=t;}
static void IOLockLock(IOLock*p){CHECK(p==&modelGate);++lockCalls;}
static void IOLockUnlock(IOLock*p){CHECK(p==&modelGate);++unlockCalls;}
static int zrb_guard(zrb_vm*,int idle){CHECK(idle==1);++guardCalls;return guardError;}
static int IOLog(const char*,...){return 0;}
'''

TESTS=r'''
static const uint64_t addresses[5]={0x3d03824,0x3d03828,0x3d23820,0x3d2d810,0x3d2b808};
static int peerRead(void*c,uint64_t at,uint32_t*out){
 CHECK(c==&modelGate);CHECK(readCalls<5);CHECK(at==addresses[readCalls]);
 CHECK(runtimeReady==0);CHECK(!deviceFactsReady);unsigned i=readCalls++;
 if(readFail==i+1)return 0;*out=words[i];return 1;
}
static zrb_device_facts facts(){return {0x06060201,1572864,0,0x1fffffffff000ull,15,0,0,0};}
static void reset(){
 runtime={};runtime.boot={&modelGate,peerRead};runtimeGate=&modelGate;
 reserveAttempted=handoffAttempted=deviceFactsReady=false;runtimeReady=backendPrepared=0;
 reservedEpoch=gpdEpoch=gpdBootFailure=gpdPublicationFailure=0;
 memset(gpdSubmits,0,sizeof(gpdSubmits));memset(gpdCompletions,0,sizeof(gpdCompletions));
 memset(gpdLastCompletion,0,sizeof(gpdLastCompletion));memset(gpdLastFence,0,sizeof(gpdLastFence));
 gpdBits=gpdFps=gpdCopy=gpdCopyMax=gpdQueueMax=0;gpdFacts={};deviceFacts={};
 lockCalls=unlockCalls=readCalls=guardCalls=guardError=readFail=0;modelNow=10000000000ull;
 uint32_t expected[5]={0xfffff000,0x1ffff,0x814,4,0x24};memcpy(words,expected,sizeof(words));
}
static gpd_status snap(){
 gpd_status s;unsigned locks=lockCalls,reads=readCalls,guards=guardCalls;
 ziyi_gpu_diag_snapshot(&s);CHECK(lockCalls==locks&&readCalls==reads&&guardCalls==guards);
 CHECK(gpd_status_valid(&s));CHECK(s.snapshot_ns==modelNow);return s;
}
static gpd_facts fsnap(){
 gpd_facts f;unsigned locks=lockCalls,reads=readCalls,guards=guardCalls;
 ziyi_gpu_diag_facts(&f);CHECK(lockCalls==locks&&readCalls==reads&&guardCalls==guards);
 CHECK(f.version==1&&f.bytes==sizeof(f)&&!f.reserved);return f;
}
static void expectRefusal(zrb_device_facts*f,unsigned error,unsigned reads,unsigned mask,unsigned matches){
 CHECK(!ziyi_gpu_runtime_set_device_info(f));CHECK(!ziyi_gpu_runtime_ready());CHECK(!deviceFactsReady);
 CHECK(readCalls==reads);gpd_status s=snap();gpd_facts d=fsnap();
 CHECK(!(s.flags&(GPD_READY|GPD_FACTS|GPD_PUBLISHED)));CHECK(d.error==error);
 CHECK(d.read_mask==mask&&d.match_mask==matches);CHECK(s.facts_mask==(mask<<16|matches));CHECK(s.facts_error==error);++cases;
}
static void testFacts(){
 reset();CHECK(!ziyi_gpu_runtime_ready());CHECK(snap().flags==0);
 backendPrepared=1;CHECK(snap().flags==GPD_PREPARED);
 ziyi_gpu_diag_published();CHECK(!(snap().flags&GPD_PUBLISHED));
 auto f=facts();CHECK(ziyi_gpu_runtime_set_device_info(&f));CHECK(ziyi_gpu_runtime_ready());CHECK(deviceFactsReady);
 CHECK(readCalls==5&&guardCalls==1&&lockCalls==1&&unlockCalls==1);
 auto s=snap();auto d=fsnap();CHECK((s.flags&7)==7);CHECK(s.flags&GPD_PUBLISHED);CHECK(!d.error&&d.read_mask==31&&d.match_mask==31);
 CHECK(!memcmp(&deviceFacts,&f,sizeof(f)));for(unsigned i=0;i<5;i++)CHECK(d.actual[i]==words[i]&&d.expected[i]==words[i]);++cases;
 reset();backendPrepared=1;f=facts();f.uche_trap_base=0x1ffffffff000ull;
 expectRefusal(&f,4,5,31,29);CHECK(fsnap().expected[1]==0x1fff);CHECK(fsnap().actual[1]==0x1ffff);
 for(unsigned i=0;i<5;i++){reset();backendPrepared=1;f=facts();words[i]^=1;expectRefusal(&f,4,5,31,31^(1u<<i));}
 for(unsigned i=0;i<5;i++){reset();backendPrepared=1;f=facts();readFail=i+1;
  expectRefusal(&f,3,i+1,(1u<<i)-1,(1u<<i)-1);CHECK(fsnap().actual[i]==0);}
 reset();backendPrepared=1;f=facts();guardError=1;expectRefusal(&f,2,0,0,0);CHECK(guardCalls==1);
 reset();backendPrepared=1;f=facts();runtime.d.poisoned=1;guardError=1;expectRefusal(&f,2,0,0,0);
 for(unsigned bad=0;bad<15;bad++){
  reset();backendPrepared=1;f=facts();auto*p=&f;
  switch(bad){case 0:p=nullptr;break;case 1:runtimeGate=nullptr;break;case 2:backendPrepared=0;break;
   case 3:f.chip_id^=1;break;case 4:f.gmem_bytes=0;break;case 5:f.gmem_bytes=4097;break;
   case 6:f.gmem_bytes=0x1001000;break;case 7:f.gmem_base=1;break;case 8:f.uche_trap_base=0;break;
   case 9:f.highest_bank_bit=17;break;case 10:f.ubwc_swizzle=8;break;case 11:f.macrotile_mode=2;break;
   case 12:f.ubwc_version=9;break;case 13:reserveAttempted=true;backendPrepared=0;break;
   case 14:handoffAttempted=true;backendPrepared=0;break;}
  expectRefusal(p,1,0,0,0);CHECK(lockCalls==0&&guardCalls==0);
 }
 reset();backendPrepared=1;f=facts();CHECK(ziyi_gpu_runtime_set_device_info(&f));unsigned before=readCalls;
 CHECK(!ziyi_gpu_runtime_set_device_info(&f));CHECK(readCalls==before);CHECK(fsnap().error==1);++cases;
}
static void testCompletions(){
 reset();gpdComplete(2,1);gpdComplete(0,0);CHECK(!gpdCompletions[0]&&!gpdCompletions[1]);
 gpdSubmits[0]=4;gpdSubmits[1]=9;gpdComplete(0,100);CHECK(gpdCompletions[0]==1&&gpdLastCompletion[0]==modelNow);
 uint64_t first=modelNow;modelNow+=9000000000ull;
 gpdComplete(0,100);gpdComplete(0,99);gpdComplete(0,1);CHECK(gpdCompletions[0]==1&&gpdLastCompletion[0]==first);
 gpdComplete(1,200);auto s=snap();CHECK(s.ui_completions==1&&s.buddy_completions==1);
 CHECK(s.ui_last_completion_ns==first&&s.buddy_last_completion_ns==modelNow);
 CHECK(s.ui_submits==4&&s.buddy_submits==9);CHECK(!gpd_ui_gpu_active(&s,modelNow));
 gpdComplete(0,101);CHECK(gpdCompletions[0]==2&&gpdLastCompletion[0]==modelNow);
 reset();gpdComplete(0,0xfffffffeu);++modelNow;gpdComplete(0,1);CHECK(gpdCompletions[0]==2&&gpdLastFence[0]==1);
 ++modelNow;gpdComplete(0,0xfffffffeu);CHECK(gpdCompletions[0]==2);++cases;
}
static void testBootAndFrame(){
 reset();ziyi_gpu_diag_boot(77,0,0);ziyi_gpu_diag_boot(88,12,1);ziyi_gpu_diag_boot(99,13,99);
 auto s=snap();CHECK(s.epoch==77&&s.boot_failure==((12ull<<32)|1));
 ziyi_gpu_diag_boot(0,0,0);CHECK(snap().boot_failure==s.boot_failure);
 ziyi_gpu_diag_mark_assets();gpdBits|=GPD_BOOT_DRAW;ziyi_gpu_diag_frame(59940,121,300,700);
 s=snap();CHECK(s.flags==(GPD_ASSETS_VERIFIED|GPD_BOOT_DRAW));CHECK(s.fps_milli==59940&&s.copy_us_avg==121&&s.copy_us_max==300&&s.queue_us_max==700);
 CHECK(!s.ui_completions&&!s.buddy_completions);ziyi_gpu_diag_publication(4,5);CHECK(snap().publication_failure==((4ull<<32)|5));
 ziyi_gpu_diag_published();CHECK(!snap().publication_failure);CHECK(!(snap().flags&GPD_PUBLISHED));
 unsigned locks=lockCalls,reads=readCalls;ziyi_gpu_diag_facts(nullptr);ziyi_gpu_diag_snapshot(nullptr);
 CHECK(lockCalls==locks&&readCalls==reads);++cases;
}
static void testActive(){
 reset();backendPrepared=1;auto f=facts();CHECK(ziyi_gpu_runtime_set_device_info(&f));ziyi_gpu_diag_published();
 gpdComplete(1,1);auto s=snap();CHECK(!gpd_ui_gpu_active(&s,modelNow));
 gpdComplete(0,2);s=snap();CHECK(gpd_ui_gpu_active(&s,modelNow));
 CHECK(gpd_ui_gpu_active(&s,modelNow+2000000000ull));CHECK(!gpd_ui_gpu_active(&s,modelNow+2000000001ull));
 CHECK(!gpd_ui_gpu_active(&s,modelNow-1));s.ui_last_completion_ns=0;CHECK(!gpd_ui_gpu_active(&s,modelNow));s=snap();
 for(unsigned flags=0;flags<64;flags++){
  auto t=s;t.flags=flags;
  bool valid=(!(flags&GPD_READY)||((flags&7)==7))&&(!(flags&GPD_PUBLISHED)||(flags&GPD_READY));
  CHECK(bool(gpd_status_valid(&t))==valid);
  bool active=valid&&((flags&(GPD_READY|GPD_PUBLISHED))==(GPD_READY|GPD_PUBLISHED));
  CHECK(bool(gpd_ui_gpu_active(&t,modelNow))==active);
 }
 for(unsigned error=0;error<3;error++){auto t=s;if(error==0)t.boot_failure=1;if(error==1)t.publication_failure=1;if(error==2)t.facts_error=1;CHECK(!gpd_ui_gpu_active(&t,modelNow));}
 for(unsigned field=0;field<8;field++){auto t=s;switch(field){case 0:t.magic^=1;break;case 1:t.version++;break;case 2:t.bytes--;break;case 3:t.reserved=1;break;case 4:t.reserved_tail[0]=1;break;case 5:t.reserved_tail[1]=1;break;case 6:t.flags|=64;break;case 7:t.ui_completions=0;break;}CHECK(!gpd_ui_gpu_active(&t,modelNow));}
 // A duplicate wait after expiration cannot refresh the timestamp.
 modelNow+=2000000001ull;gpdComplete(0,2);s=snap();CHECK(!gpd_ui_gpu_active(&s,modelNow));
 ++cases;
}
int main(){testFacts();testCompletions();testBootAndFrame();testActive();
 printf("G37_ACTUAL_RUNTIME_DIAGNOSTICS_OS_PEER_MODEL_PASS cases=%u checks=%u\n",cases,checks);return 0;}
'''

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--source-root',type=Path,required=True);ap.add_argument('--out',type=Path,required=True)
    ap.add_argument('--cc',default='cc');a=ap.parse_args();out=a.out.resolve();out.mkdir(parents=True,exist_ok=False)
    kernel=a.source_root/'iokit/Kernel'
    if not kernel.is_dir():kernel=a.source_root
    source=(kernel/'ZiyiRuntimeXnu.cpp').read_text(encoding='utf-8')
    frozen=out/'inputs';frozen.mkdir()
    input_hashes={}
    for name in ['ZiyiRuntimeXnu.cpp','GPUStatus.h','ZiyiRuntimeFacts.h']:
        raw=(kernel/name).read_bytes();(frozen/name).write_bytes(raw);input_hashes[name]=hashlib.sha256(raw).hexdigest()
    functions={name:extract(source,name) for name in FUNCTIONS}
    # Static source assertions forbid GPU locks, MMIO, hardware guard/waits in CPU getters/diagnostics.
    cpu_only=[n for n in FUNCTIONS if n.startswith('ziyi_gpu_diag_')]+['ziyi_gpu_runtime_ready','gpdNow','gpdComplete']
    forbidden=r'\b(?:IOLockLock|IOLockUnlock|read32|write32|zrb_guard|ringRead|ringWrite|g24n_raw|g24n_pointer|ziyi_gpu_runtime_method|wait|submit)\s*\('
    for name in cpu_only:assert not re.search(forbidden,functions[name][0]),name
    handoff,_=extract(source,'ziyi_gpu_runtime_handoff')
    assert not re.search(r'__atomic_store_n\(&runtimeReady,\s*1',handoff),'handoff must not publish readiness before facts'
    globals_names=['zrb_vm runtime;','IOLock *runtimeGate;','uint64_t reservedEpoch;',
                   'bool reserveAttempted,handoffAttempted,deviceFactsReady;', 'unsigned runtimeReady,backendPrepared;',
                   'uint64_t gpdEpoch,gpdBootFailure,gpdPublicationFailure;',
                   'uint64_t gpdSubmits[2],gpdCompletions[2],gpdLastCompletion[2];',
                   'uint32_t gpdLastFence[2],gpdBits,gpdFps,gpdCopy,gpdCopyMax,gpdQueueMax;',
                   'gpd_facts gpdFacts;','zrb_device_facts deviceFacts;']
    for decl in globals_names:assert source.count('\n'+decl+'\n')==1,decl
    generated=PRELUDE+'\nnamespace {\n'+'\n'.join(globals_names)+'\n'+functions['gpdNow'][0]+'\n'+functions['gpdComplete'][0]+'\n}\n'
    generated+='\n'.join(functions[n][0] for n in FUNCTIONS if n not in ['gpdNow','gpdComplete'])+'\n'+TESTS
    cpp=out/'actual-runtime-model.cpp';cpp.write_text(generated,encoding='utf-8')
    cc=Path(a.cc);stem=cc.name.lower();suffix=cc.suffix
    if stem in ('cc','gcc','clang','clang.exe','gcc.exe'):
        candidate=cc.with_name(('clang++' if 'clang' in stem else 'g++' if 'gcc' in stem else 'c++')+suffix)
        cxx=str(candidate) if candidate.parent!=Path('.') else candidate.name
    else:cxx=str(cc)
    resolved=shutil.which(cxx) or (str(Path(cxx).resolve()) if Path(cxx).exists() else None)
    assert resolved,('C++ compiler unavailable',cxx)
    exe=out/('runtime-model.exe' if os.name=='nt' else 'runtime-model')
    cmd=[resolved,'-std=c++17','-O1','-g','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I',str(frozen),str(cpp),'-o',str(exe)]
    env=dict(os.environ);env['PATH']=str(Path(resolved).parent)+os.pathsep+env.get('PATH','');env.update(ASAN_OPTIONS='abort_on_error=1',UBSAN_OPTIONS='halt_on_error=1')
    logs=[]
    for label,command in [('compile',cmd),('run',[str(exe)])]:
        p=subprocess.run(command,env=env,text=True,capture_output=True);(out/(label+'.txt')).write_text(p.stdout+p.stderr,encoding='utf-8')
        logs.append(dict(label=label,command=command,exitCode=p.returncode));assert p.returncode==0,(label,p.stdout,p.stderr)
    assert all(hashlib.sha256((kernel/n).read_bytes()).hexdigest()==v for n,v in input_hashes.items()),'Source changed during qualification'
    run=(out/'run.txt').read_text();m=re.search(r'PASS cases=(\d+) checks=(\d+)',run);assert m
    report=dict(result='G37_ACTUAL_RUNTIME_DIAGNOSTICS_OS_PEER_MODEL_PASS',native=False,phoneOperated=False,ciOperated=False,
                scope='Extracted actual functions, exact global shapes, actual GPUStatus and Facts headers; simulated OS/lease/MMIO/clock peers, not XNU ABI or hardware proof.',
                sanitizers=['address','undefined'],cases=int(m[1]),checks=int(m[2]),sourceRoot=str(kernel.resolve()),sourceSHA256=input_hashes,
                functions=[dict(name=n,line=line,sha256=hashlib.sha256(body.encode()).hexdigest()) for n,(body,line) in functions.items()],
                cpuOnlyStaticAssertions=cpu_only,handoffDoesNotPublishReady=True,commands=logs,generatedSHA256=hashlib.sha256(cpp.read_bytes()).hexdigest(),
                helperSHA256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest())
    (out/'manifest.json').write_text(json.dumps(report,indent=2)+'\n');print(run.strip())

if __name__=='__main__':main()
