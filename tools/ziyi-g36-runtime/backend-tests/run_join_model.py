"""Actual observer, join, CPU/live guard and mode2 branch; OS/GPU IO mocked.

This is a deterministic CPU model, never a native GPU claim. Shader/CP tests
remain separate. No function under test is reimplemented by this harness.
"""
from pathlib import Path
import argparse,hashlib,json,os,subprocess

def function(s,marker):
    start=s.index(marker);at=s.index('{',start);depth=1;end=at+1
    while depth:
        depth+=(s[end]=='{')-(s[end]=='}');end+=1
    return s[start:end]

def main():
    p=argparse.ArgumentParser();p.add_argument('--source-root',type=Path,required=True);p.add_argument('--out',type=Path,required=True);p.add_argument('--cc',default='cc');a=p.parse_args()
    src=a.source_root/'bsd/dev/ziyi_g24_native.inc';s=src.read_text();o=a.out.resolve();o.mkdir(parents=True,exist_ok=False)
    names=['static int g36_observer_stop_requested(', 'static void g36_observer_stopped(', 'static int g36_runtime_fail(',
      'static uint32_t g36_boot_cpu_bad(', 'static int g36_boot_qualified(', '__attribute__((noinline)) static int g36_join_observer(', 'static void g31_observer(']
    tested='\n'.join(function(s,n) for n in names)
    continuation=function(s,'__attribute__((noinline)) int ziyi_gpu_cp_continue(')
    branch=function(continuation,'if(g36_runtime_mode())')
    assert branch.index('g36_join_observer')<branch.index('g34n_emit_final')<branch.index('g36_boot_handoff')
    enums=s[s.index('enum { G36_FAIL_CONTEXT_ADT'):s.index('static uint64_t g36_terminal_failure;')]
    model=r'''#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"check line%d: %s\n",__LINE__,#x);abort();}}while(0)
#define G24_DONE 20
#define GP_NATIVE_ALL 511
#define G34_DONE 10
#define G33_COMPLETE 5
#define G31_BYTES 128
#define G24_CTL 0
#define G24_GDSC 1
#define THREAD_CONTINUE_NULL NULL
typedef void*processor_t;typedef int wait_result_t;
struct gr {uint64_t epoch;unsigned phase,error,proofs,verified_pixels,presented,rptr,wptr,stage;};
struct g24_workspace{struct gr r;};
struct zg_state{unsigned hfi_memory,hfi_owner;};static struct zg_state zg;
static struct{struct g24_workspace w;struct zg_state*s;unsigned pages,owner;}g24n;
static struct{struct gr r;}g34n;
static struct{struct{unsigned stage,error;}route;unsigned armed_ack;}g33n;
static struct{unsigned progress,armed,ready,error,started,worker_cpu,observer_cpu;}g31;
static unsigned mode=2,cpu=1,lease=1,cp=1,table=1,validation_fail,validation_n,raw_fail,raw_n;
static unsigned g36_transferred,g36_observer_stop,g36_observer_ack,g36_handoff_cpu_bad,g36_handoff_live_bad;
static uint64_t g36_reserved_epoch=7,g36_terminal_failure,ticks;
static unsigned sleeps,pairs,pages,trigger_page,observer_running,schedule_observer,finals,handoffs,parked;
static void ziyi_gpu_diag_boot(uint64_t e,unsigned s,unsigned x){CHECK(e==7&&s);(void)x;}
static jmp_buf observer_exit,branch_exit;
static int g36_runtime_mode(void){return mode==2;}
static uint64_t g36_runtime_root(void){return 0;}
static int g24n_lease(void){return lease;}
static int g29_cp_verified(struct g24_workspace*w){CHECK(w==&g24n.w);return cp;}
static unsigned cpu_number(void){return cpu;}
static int hop_xnu_validate(void*p,void*q){(void)p;(void)q;return ++validation_n!=validation_fail;}
static int g24n_tables(void){return table;}
static int g24n_qualified(void*p,uint64_t e,unsigned phase){CHECK(p==g24n.s&&e==7&&phase==G24_DONE);return validation_fail!=3;}
static uint64_t g24_register_address(unsigned x,unsigned y){CHECK(!x&&y==G24_GDSC);return 0x03d00004;}
static int g24n_raw(uint64_t at,uint32_t*out){raw_n++;if(raw_n==raw_fail)return 0;*out=at==0x03d7e340?0:0x80000000u;return 1;}
static uint64_t zg_ticks(void*p){(void)p;return ticks;}
static processor_t cpu_to_processor(int x){return(void*)(uintptr_t)(x+1);}
static processor_t thread_bind(processor_t p){CHECK((unsigned)(uintptr_t)p==g31.observer_cpu+1);return p;}
static void thread_block(void*p){CHECK(!p);}
static void thread_terminate_self(void){longjmp(observer_exit,1);}
static int g31_snapshot(uint8_t*b){memset(b,0,G31_BYTES);return 1;}
static int g32_emit_record(uint32_t sample,const uint8_t*b){(void)sample;(void)b;
 pairs++;for(unsigned page=0;page<2;page++){pages++;ticks+=19200000u*150/1000;if(trigger_page==pages)g36_observer_stop=1;}return 1;}
static void run_observer(void);
static void zg_sleep(unsigned ms){
 if(ms==60000){parked++;longjmp(branch_exit,1);}sleeps++;ticks+=(uint64_t)ms*19200000/1000;
 if(schedule_observer&&!observer_running){schedule_observer=0;run_observer();}
}
'''+enums+tested+r'''
static void run_observer(void){unsigned old=cpu;cpu=g31.observer_cpu;observer_running=1;
 if(!setjmp(observer_exit))g31_observer(NULL,0);observer_running=0;cpu=old;}
static int g34n_emit_final(void*p){CHECK(p==g24n.s&&!g31.ready&&g36_observer_ack);finals++;return 1;}
static int g36_boot_handoff(void*p){CHECK(finals==1);validation_n=raw_n=0;int ok=g36_boot_qualified(p,7,0);handoffs+=ok;return ok;}
static void continuation(void*ctx){'''+branch+r'''}
static void reset(void){
 memset(&g24n,0,sizeof(g24n));memset(&g34n,0,sizeof(g34n));memset(&g33n,0,sizeof(g33n));memset(&g31,0,sizeof(g31));
 g24n.s=&zg;g24n.w.r=(struct gr){7,G24_DONE,0,GP_NATIVE_ALL,4096,1,103,103,0};
 g34n.r=(struct gr){7,0,0,511,0,0,303,303,G34_DONE};g33n.route.stage=G33_COMPLETE;
 g31.progress=3;g31.started=1;g31.worker_cpu=1;g31.observer_cpu=0;g31.armed=1;g31.ready=1;
 mode=2;cpu=1;lease=cp=table=1;g36_reserved_epoch=7;
 g36_transferred=g36_observer_stop=g36_observer_ack=g36_handoff_cpu_bad=g36_handoff_live_bad=0;
 g36_terminal_failure=ticks=0;sleeps=pairs=pages=trigger_page=observer_running=schedule_observer=finals=handoffs=parked=0;
 validation_fail=validation_n=raw_fail=raw_n=0;
}
int main(void){
 reset();CHECK(!g36_boot_qualified(&zg,7,0)&&(g36_handoff_cpu_bad&(1u<<12))&&!raw_n); /* native race state */
 reset();schedule_observer=1;if(!setjmp(branch_exit))continuation(&zg);
 CHECK(g36_observer_stop&&g36_observer_ack&&!g31.ready&&!g31.error&&finals==1&&handoffs==1&&parked==1&&!g36_terminal_failure&&pages==4);
 reset();trigger_page=3;run_observer();CHECK(pages==4&&pairs==2&&!g31.ready&&g36_observer_ack); /* request during first page: finish BOTH */
 reset();g31.ready=0;g36_observer_ack=1;CHECK(g36_join_observer(&zg)&&!sleeps);
 reset();CHECK(!g36_join_observer(&zg)&&sleeps==300&&(g36_terminal_failure>>32)==G36_FAIL_OBSERVER_JOIN&&!g36_observer_ack);
 reset();g31.error=6;CHECK(!g36_join_observer(&zg)&&!sleeps&&(g36_terminal_failure>>32)==G36_FAIL_OBSERVER_ERROR);
 reset();g31.started=0;CHECK(!g36_join_observer(&zg)&&!g36_observer_stop);
 reset();mode=1;g36_observer_stop=1;run_observer();CHECK(pairs>2&&pages==pairs*2&&!g36_observer_ack&&!g36_terminal_failure); /* legacy duration preserved */
 for(unsigned bad=0;bad<15;bad++){
  reset();g31.ready=0;g36_observer_ack=1;uint64_t epoch=7,root=0;void*ctx=&zg;
  switch(bad){case 0:ctx=NULL;break;case 1:epoch=8;break;case 2:root=1;break;case 3:lease=0;break;
   case 4:g24n.w.r.error=1;break;case 5:g24n.w.r.verified_pixels=0;break;case 6:g24n.w.r.rptr=104;break;case 7:cp=0;break;
   case 8:g34n.r.proofs=0;break;case 9:g34n.r.wptr=304;break;case 10:g33n.route.error=1;break;case 11:g31.progress=2;break;
   case 12:g31.ready=1;break;case 13:cpu=0;break;case 14:g36_observer_ack=0;break;}
  CHECK(!g36_boot_qualified(ctx,epoch,root)&&(g36_handoff_cpu_bad&(1u<<bad))&&!raw_n);
 }
 for(unsigned bad=1;bad<=6;bad++){
  reset();g31.ready=0;g36_observer_ack=1;
  if(bad<=2)validation_fail=bad;else if(bad==3)table=0;else if(bad==4)validation_fail=3;else raw_fail=bad-4;
  CHECK(!g36_boot_qualified(&zg,7,0)&&g36_handoff_live_bad==(1u<<(bad-1)));
 }
 puts("G36_ACTUAL_OBSERVER_JOIN_MODEL_PASS raceRefused stopAtPairBoundary readyAckBeforeFinalAndHandoff mode1Preserved timeoutErrorPark all15CpuAnd6LiveRefusals native0");
}
'''
    (o/'model.c').write_text(model)
    env=dict(os.environ);cc=Path(a.cc)
    if cc.is_file():env['PATH']=str(cc.resolve().parent)+os.pathsep+env['PATH']
    env.update(ASAN_OPTIONS='abort_on_error=1',UBSAN_OPTIONS='halt_on_error=1')
    exe=o/'model.exe'
    for label,cmd in [('compile',[a.cc,'-std=c11','-O1','-g','-Wall','-Wextra','-Werror','-Wno-misleading-indentation','-fsanitize=address,undefined',str(o/'model.c'),'-o',str(exe)]),('run',[str(exe)])]:
        q=subprocess.run(cmd,env=env,capture_output=True,text=True);(o/(label+'.log')).write_text(q.stdout+q.stderr);assert q.returncode==0,q.stdout+q.stderr
    (o/'audit.json').write_text(json.dumps(dict(result='G36_ACTUAL_OBSERVER_JOIN_MODEL_PASS',actualSourceSHA256=hashlib.sha256(src.read_bytes()).hexdigest(),testedFunctions=names,actualMode2Branch=True,syntheticOSAndGpuIO=True,nativeExecution=False,phoneOperated=False),indent=2)+'\n')
    print('G36_ACTUAL_OBSERVER_JOIN_MODEL_PASS')

if __name__=='__main__':main()
