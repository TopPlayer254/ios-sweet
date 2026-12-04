/* Pure page/ownership arithmetic; performs no mapping or device operation. */
#include "cpu_page_policy.h"
int g36_cpu_profile_valid(const struct g36_cpu_profile*p){
 if(!p||p->compile_page!=16384||p->run_page!=16384||p->map_page!=16384)return 0;
 /* TG0=10b, TG1=01b are the ARM64 16KiB CPU granule encodings. */
 if(((p->tcr>>14)&3)!=2||((p->tcr>>30)&3)!=1||!(p->sctlr&1))return 0;
 return (p->ttbr1&UINT64_C(0x0000ffffffffc000))!=0;
}
int g36_bo_plan(const struct g36_cpu_profile*p,uint64_t requested,uint64_t budget,
 uint64_t address,int imported,struct g36_bo_plan*out){
 if(!out||!g36_cpu_profile_valid(p)||!requested||!budget||budget>UINT64_C(0x10000000)||requested>budget)return 0;
 if(imported!=0&&imported!=1)return 0;
 uint64_t backing;
 if(imported){
  /* Never expand a task-owned import to adjacent unproven bytes. */
  if(!address||((address|requested)&16383)||address>UINT64_MAX-requested)return 0;
  backing=requested;
 }else{
  if(address||requested>UINT64_MAX-16383)return 0;
  backing=(requested+16383)&~UINT64_C(16383);
  if(backing>budget)return 0;
 }
 *out=(struct g36_bo_plan){requested,backing,imported?0:backing,backing/16384,backing/4096};return 1;
}
int g36_physical_cpu_frame(uint64_t physical,uint32_t*ppnum,unsigned*subpage){
 if(!ppnum||!subpage||(physical&4095)||(physical>>14)>UINT32_MAX)return 0;
 *ppnum=(uint32_t)(physical>>14);*subpage=(unsigned)((physical>>12)&3);return 1;
}
