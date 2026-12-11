"""Compile actual pre-MMIO G23 admission prefix and G36 CAS/BSD-wait functions.

Only OS calls are mocked. G23 is deliberately stopped immediately after its
first admission guard, before CMDDB mappings; this is admission evidence only.
The complete G23 transport adapter is separately exercised by test_native.c.
"""
from pathlib import Path
import argparse,subprocess,os,json,hashlib
ap=argparse.ArgumentParser();ap.add_argument('--source-root',type=Path);ap.add_argument('--repo',type=Path,default=Path('.'));ap.add_argument('--files',type=Path,default=Path('tools/ziyi-g36-runtime/files'));ap.add_argument('--out',type=Path,required=True);ap.add_argument('--cc',default='cc');a=ap.parse_args()
source_root=a.source_root if a.source_root is not None else a.repo.resolve()/a.files
P=source_root/'bsd/dev';O=a.out.resolve();O.mkdir(parents=True,exist_ok=False)
native=(P/'ziyi_g23_native.inc').read_text();inc=(P/'ziyi_g24_native.inc').read_text();probe=(P/'ziyi_gpu_probe.c').read_text()
def fn(s,marker):
 start=s.index(marker);at=s.index('{',start);depth=1;end=at+1
 while depth:
  depth+=(s[end]=='{')-(s[end]=='}');end+=1
 return s[start:end]
prefix=native[native.index('__attribute__((noinline)) int ziyi_gpu_startup_prepare('):native.index(' /* Own DT no-map CMDDB reservation')]
assert '(preuser!=1&&preuser!=2)' in prefix and prefix.rstrip().endswith('return 0;}')
admission='''#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#define CHECK(x) do{if(!(x))abort();}while(0)
#define bzero(p,n) memset(p,0,n)
#define GS_POISON 4
#define GS_ARGUMENT 1
struct zg_state {unsigned gmu_enabled;};
struct gs_record {unsigned state,error;};
static struct zg_state zg;
static struct {unsigned mode;struct gs_record record;}g23;
static unsigned startup=1,preuser,adt=1,adt_calls;
static int PE_parse_boot_argn(const char*n,void*out,unsigned bytes){
 CHECK(bytes==sizeof(unsigned));
 if(!strcmp(n,"ziyi_gpu_startup"))*(unsigned*)out=startup;
 else {CHECK(!strcmp(n,"ziyi_gpu_preuser"));*(unsigned*)out=preuser;}return 1;
}
static int zg_adt_check(struct zg_state*s,int first){CHECK(s==&zg&&!first);adt_calls++;return adt;}
'''+prefix+'''return 1;}
int main(void){
 zg.gmu_enabled=2;
 for(preuser=0;preuser<16;preuser++){
  adt_calls=0;int ok=ziyi_gpu_startup_prepare(&zg);
  CHECK(ok==(preuser==1||preuser==2));CHECK(adt_calls==(unsigned)ok);
 }
 for(preuser=1;preuser<=2;preuser++){
  startup=0;adt_calls=0;CHECK(!ziyi_gpu_startup_prepare(&zg)&&!adt_calls);startup=1;
  zg.gmu_enabled=1;CHECK(!ziyi_gpu_startup_prepare(&zg)&&!adt_calls);zg.gmu_enabled=2;
  adt=0;CHECK(!ziyi_gpu_startup_prepare(&zg)&&adt_calls==1);adt=1;
  struct zg_state wrong={2};adt_calls=0;CHECK(!ziyi_gpu_startup_prepare(&wrong)&&!adt_calls);
 }
 puts("G36_ACTUAL_G23_ADMISSION_PREFIX_PASS modes1and2 otherModesAndContextRefused noMMIO native0");
}
'''
failure=fn(inc,'static int g36_runtime_fail(');state=fn(inc,'__attribute__((noinline)) static int g36_runtime_boot_state(');wait=fn(probe,'__attribute__((noinline)) static int ziyi_gpu_runtime_wait_for_boot(')
enums=inc[inc.index('enum { G36_FAIL_CONTEXT_ADT'):inc.index('static uint64_t g36_terminal_failure;')]
latch='''#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do{if(!(x))abort();}while(0)
static unsigned mode=2,g36_transferred,g36_reserve_failed,g36_handoff_failed,sleeps,starts,ready;
static uint64_t g36_terminal_failure,g36_reserved_epoch=7;
static unsigned diag_calls;
static void ziyi_gpu_diag_boot(uint64_t e,unsigned s,unsigned x){CHECK(e==7&&s&&x);diag_calls++;}
static int g36_runtime_mode(void){return mode==2;}
static int ziyi_gpu_runtime_ready(void){return ready;}
static void ziyi_gpu_probe_start(void){starts++;}
static void zg_sleep(unsigned ms){CHECK(ms==50);sleeps++;}
'''+enums+failure+'\n'+state+'\n'+wait+'''
int main(void){
 CHECK(!g36_runtime_boot_state());g36_runtime_fail(1,23);CHECK(g36_runtime_boot_state()==-1);
 g36_runtime_fail(2,99);CHECK(g36_terminal_failure==((1ull<<32)|23));
 CHECK(!ziyi_gpu_runtime_wait_for_boot()&&starts==1&&sleeps==0);
 g36_terminal_failure=0;mode=1;g36_runtime_fail(3,99);CHECK(!g36_terminal_failure&&diag_calls==1);
 mode=2;CHECK(!ziyi_gpu_runtime_wait_for_boot()&&sleeps==12000&&g36_runtime_boot_state()==-1);
 g36_terminal_failure=0;g36_transferred=ready=1;sleeps=0;
 CHECK(!ziyi_gpu_runtime_wait_for_boot()&&!sleeps&&g36_runtime_boot_state()==1);
 puts("G36_ACTUAL_CAS_WAIT_PASS firstFailureImmutable mode1Noop failImmediate timeout12000 readyImmediate native0");
}
'''
env=dict(os.environ);cc=Path(a.cc)
if cc.is_file():env['PATH']=str(cc.resolve().parent)+os.pathsep+env['PATH']
def run(cmd,label):
 q=subprocess.run(list(map(str,cmd)),capture_output=True,text=True,env=env)
 (O/(label+'.log')).write_text(q.stdout+q.stderr)
 assert q.returncode==0,(label,q.stdout,q.stderr)
for name,source in [('admission',admission),('latch',latch)]:
 c=O/(name+'.c');c.write_text(source);exe=O/(name+('.exe'if os.name=='nt'else ''))
 run([a.cc,'-std=c11','-O1','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',c,'-o',exe],name+'-compile');run([exe],name+'-run')
(O/'audit.json').write_text(json.dumps(dict(result='G36_ACTUAL_ADMISSION_FAILURE_LATCH_HOST_PASS',sourceHashes={p.name:hashlib.sha256(p.read_bytes()).hexdigest()for p in [P/'ziyi_g23_native.inc',P/'ziyi_g24_native.inc',P/'ziyi_gpu_probe.c']},actualPreMMIOAdmissionPrefix=True,actualCASAndWait=True,nativeExecution=False,phoneOperated=False),indent=2)+'\n')
print('G36_ACTUAL_ADMISSION_FAILURE_LATCH_HOST_PASS')
