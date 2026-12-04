/* Production-core test with stateful synthetic hardware/memory, no rendering. */
#include "ZiyiRuntimeCore.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <malloc.h>
#define ALLOC(n) _aligned_malloc((n),16384)
#define FREE(p) _aligned_free(p)
#else
#define ALLOC(n) aligned_alloc(16384,(n))
#define FREE(p) free(p)
#endif
static uint8_t boot_storage[9*16384],pool_storage[ZRB_TABLE_CPU_BYTES+16384];
static uint8_t *boot_cpu,*pool_cpu;
static _Alignas(16)uint64_t mirror[1536];static struct zrb_vm vm;
struct allocation {void*cpu;uint64_t n,backing,pa;unsigned refs,alive;};
static struct allocation allocations[24],pool_owner;
static struct zrb_boot_view view;static struct zrb_ops ops;
static unsigned mode,reads,writes,guards,delays,barriers,allocs,releases,publishes,acquires,submits,waits;
static uint32_t hw_rptr,hw_wptr,last_serial,done_serial;static uint64_t next_pa;
struct reg {uint64_t at;uint32_t value;};static struct reg regs[48];static unsigned nregs;
static uint64_t bootpa[7]={0x130000000ull,0x140000000ull,0x150000000ull,0x160000000ull,0x170000000ull,0x180000000ull,0x190000000ull};
static int qualified(void*c,uint64_t epoch,uint64_t root){
 assert(c==&vm&&epoch==123);++guards;
 if(mode==1||(mode==8&&vm.root_published))return 0;
 return root==(vm.root_published?(0x200000000ull|3):0);
}
static int read32(void*c,uint64_t at,uint32_t*out){
 assert(c==&vm);++reads;
 if(mode==7)return 0;
 if(at==0x3d02018){*out=hw_rptr;return 1;}
 if(at==0x3d0201c){*out=hw_wptr;return 1;}
 if(at==0x3db07f4){*out=mode==11?1:0;return 1;}
 for(unsigned i=0;i<nregs;i++)if(regs[i].at==at){*out=regs[i].value;return 1;}
 fprintf(stderr,"unbound hardware read %llx\n",(unsigned long long)at);abort();
}
static int write32(void*c,uint64_t at,uint32_t v){
 assert(c==&vm);++writes;
 assert((at==0x3db0610&&v==0)||(at==0x3db07f0&&v==UINT32_MAX));
 if((mode==9&&at==0x3db0610)||(mode==10&&at==0x3db07f0))return 0;
 return 1;
}
static int barrier(void*c){assert(c==&vm);++barriers;return mode!=12;}
static int delay(void*c,unsigned us){assert(c==&vm&&us==1);++delays;return 1;}
static uint64_t now(void*c){assert(c==&vm);return 1000+reads;}
static int verify(void*c,const struct zrb_allocation*a){
 assert(c==&vm);const struct allocation*p=a->owner;
 if(mode==2)return 0;
 return p&&p->alive&&a->cpu==p->cpu&&a->logical_bytes==p->n&&a->backing_bytes==p->backing;
}
static int page(void*c,const struct zrb_allocation*a,uint64_t off,uint64_t*pa){
 assert(c==&vm);struct allocation*p=a->owner;
 if(!p||!p->alive||(off&4095u)||off>=p->backing)return 0;
 *pa=p->pa+off;if(mode==15&&p!=&pool_owner)*pa=view.root_pa;return 1;
}
static int hold(void*c,const struct zrb_allocation*a){assert(c==&vm);struct allocation*p=a->owner;++p->refs;return 1;}
static int retire(void*c,const struct zrb_allocation*a){assert(c==&vm);struct allocation*p=a->owner;assert(p->refs);--p->refs;return 1;}
static int allocate(void*c,uint64_t n,uint64_t budget,struct zrb_allocation*out){
 assert(c==&vm);uint64_t backing=(n+16383)&~16383ull;if(mode==14||backing>budget)return 0;
 assert(allocs<24);struct allocation*a=&allocations[allocs++];
 a->cpu=ALLOC((size_t)backing);assert(a->cpu);memset(a->cpu,0,(size_t)backing);
 a->n=n;a->backing=backing;a->pa=next_pa;next_pa+=0x100000;a->alive=1;
 *out=(struct zrb_allocation){a,a->cpu,n,backing};return 1;
}
static int release(void*c,struct zrb_allocation*a){
 assert(c==&vm);struct allocation*p=a->owner;assert(p&&p->alive&&!p->refs);++releases;
 FREE(p->cpu);p->cpu=0;p->alive=0;memset(a,0,sizeof(*a));return 1;
}
static int publish(void*c,const struct zrb_allocation*a,uint64_t off,uint64_t n){
 assert(c==&vm&&a->owner&&off==0&&n==a->logical_bytes);++publishes;return mode!=16;
}
static int acquire(void*c,const struct zrb_allocation*a,uint64_t off,uint64_t n){
 assert(c==&vm&&a->owner&&off==0&&n==a->logical_bytes);++acquires;return 1;
}
static int submit(void*c,const struct zrb_ib*ibs,size_t n,uint32_t*serial){
 assert(c==&vm&&ibs&&n);++submits;assert(ibs[0].iova>=ZRB_VA_START);*serial=++last_serial;
 hw_wptr=(hw_wptr+(uint32_t)n*4+11)%4096;
 return mode!=17;
}
static int wait_fence(void*c,uint32_t fence,uint32_t timeout,uint32_t*observed){
 assert(c==&vm&&fence<=last_serial&&timeout<=3000000);++waits;
 if(mode==18)return -1;
 if(fence>done_serial)return 0;
 hw_rptr=hw_wptr;*observed=done_serial;return 1;
}
static void reg(uint64_t at,uint32_t value){assert(nregs<48);regs[nregs++]=(struct reg){at,value};}
static void reset(unsigned test,unsigned count){
 for(unsigned i=0;i<24;i++)if(allocations[i].alive&&allocations[i].cpu)FREE(allocations[i].cpu);
 boot_cpu=(uint8_t*)(((uintptr_t)boot_storage+16383)&~(uintptr_t)16383);
 pool_cpu=(uint8_t*)(((uintptr_t)pool_storage+16383)&~(uintptr_t)16383);
 memset(allocations,0,sizeof(allocations));memset(&vm,0,sizeof(vm));memset(boot_cpu,0,8*16384);memset(pool_cpu,0xcc,ZRB_TABLE_CPU_BYTES);memset(mirror,0,sizeof(mirror));
 mode=test;reads=writes=guards=delays=barriers=allocs=releases=publishes=acquires=submits=waits=0;nregs=0;
 hw_rptr=hw_wptr=303;last_serial=done_serial=0;next_pa=0x300000000ull;
 pool_owner=(struct allocation){pool_cpu,ZRB_TABLE_CPU_BYTES,ZRB_TABLE_CPU_BYTES,0x200000000ull,0,1};
 view=(struct zrb_boot_view){.cookie=&vm,.qualified=qualified,.read32=read32,.write32=write32,.barrier=barrier,.delay_us=delay,.now_us=now,
  .epoch=123,.root_pa=0x100000000ull,.hfi_pa=0x110000000ull,.pas_metadata_pa=0x120000000ull,
  .boot_tables=(volatile uint64_t*)boot_cpu,.boot_mirror=mirror,.boot_data_count=count,.chip_id=0x06060201,.completed_wptr=303,
  .ring=boot_cpu+16384,.fence=boot_cpu+49152,.ring_bytes=16384,.fence_bytes=16384,.rptr_shadow_offset=64,.timestamp_offset=20};
 for(unsigned i=0;i<count;i++)view.boot_data_pa[i]=bootpa[i];
 uint64_t*t=(uint64_t*)boot_cpu;t[1]=(view.root_pa+4096)|3;t[512+264]=(view.root_pa+8192)|3;
 for(unsigned i=0;i<count*4;i++)t[1024+i]=(bootpa[i/4]+(i%4)*4096ull)|0xe03ull|((i>=12&&i<24)?0xc0:0x40);
 memcpy(mirror,t,sizeof(mirror));memset(boot_cpu+12288,0xa5,4096);
 ops=(struct zrb_ops){&vm,allocate,page,verify,hold,retire,release,publish,acquire,submit,wait_fence};
 const uint64_t at[]={0x3da0804,0x3da0c04,0x3da0808,0x3da0c08,0x3da0800,0x3da0c00,
  0x3db2000,0x3da1000,0x3da1800,0x3db0000,0x3db0010,0x3db0030,0x3db0020,0x3db0024,
  0x3db0028,0x3db002c,0x3db0038,0x3db003c,0x3d7e070,0x3d7e600,0x3d7e000,
  0x3d02000,0x3d02004,0x3d02008,0x3d02010,0x3d02014,0x3d020c0,0x3d020c4,0x3d02020,
  0x3d00840,0x3d00804,0x3d02084,0x3d02090,0x3db0058,0x3da0048,0x3d7e340,0x3d9905c};
 const uint32_t val[]={0x84000000,0x300,0x84000001,0x300,0x84000005,0x302,
  0xc00027,0x1f300,1,0xc00127,0x38071,0x803519,0,1,0,0,0xf404ff44,0xefe4,0x100,1,0,
  0x61000000,0,0x20b,0x61008040,0,0x6100c000,0,1,0,0,0,0,0x400,0,0,0x80000000};
 for(unsigned i=0;i<sizeof(at)/sizeof(at[0]);i++)reg(at[i],val[i]);
 if(test==3)t[0]=mirror[0]=0xdead0003;
 if(test==4)t[1024+270]^=1;
 if(test==5)regs[2].value^=1;
 if(test==6)hw_wptr=304;
 if(test==13)regs[13].value|=0x10000;
}
static int prepare(void){
 struct zrb_allocation pool={&pool_owner,pool_cpu,ZRB_TABLE_CPU_BYTES,ZRB_TABLE_CPU_BYTES};
 return zrb_prepare(&vm,&view,&ops,&pool,pool_owner.pa);
}
static void ready(void){assert(prepare()==ZRB_OK);assert(!writes&&boot_cpu[0]==0);assert(zrb_activate(&vm)==ZRB_OK);assert(zrb_set_ring_ready(&vm)==ZRB_OK);assert(writes==2);}
int main(void){
 for(unsigned test=0;test<=13;test++){
  reset(test,6);int p=prepare();
  if(test==0){assert(!p);assert(zrb_activate(&vm)==ZRB_OK);assert(vm.d.root_writes==1&&writes==2);assert(zrb_set_ring_ready(&vm)==ZRB_OK);assert(zrb_vm_audit(&vm)==ZRB_OK);}
  else if(test<=7||test==12||test==13){assert(p!=ZRB_OK);assert(!writes&&!vm.d.root_writes);}
  else{assert(!p);assert(zrb_activate(&vm)!=ZRB_OK);assert(vm.root_published&&vm.d.poisoned&&pool_owner.refs==1);if(test==11)assert(vm.d.error==ZRB_TIMEOUT&&delays==255);}
 }
 for(unsigned count=6;count<=7;count++){
  reset(0,count);ready();uint8_t saved[12288];memcpy(saved,boot_cpu,sizeof(saved));
  uint64_t h=0,addr=0;assert(zrb_bo_alloc(&vm,4096,12,&h)==ZRB_OK&&h);
  struct zrb_object*b=zrb_find(&vm,h);assert(b&&b->allocation.logical_bytes==4096&&b->allocation.backing_bytes==16384);
  assert(zrb_bo_map(&vm,h,0x20000000,3,1,2,&addr)==ZRB_UNSUPPORTED);
  assert(zrb_bo_map(&vm,h,0x20000000,3,0,2,&addr)==ZRB_OK&&addr==0x20000000);
  assert(zrb_vm_audit(&vm)==ZRB_OK);
  uint32_t token=0;uint64_t bytes=0;assert(zrb_cpu_map(&vm,h,&token,&bytes)==ZRB_OK&&token&&bytes==16384);
  assert(zrb_memory_for_token(&vm,token)==&b->allocation);
  uint64_t ids[]={h};struct zrb_ib ib={addr,4};uint32_t fence=0;
  assert(zrb_submit(&vm,ids,&ib,1,&fence)==ZRB_OK&&fence==1&&submits==1);
  assert(zrb_bo_free(&vm,h)==ZRB_BUSY);assert(zrb_wait(&vm,1,0)==ZRB_TIMEOUT&&!vm.d.poisoned);
  done_serial=1;assert(zrb_wait(&vm,1,100)==ZRB_OK&&vm.d.completed_fence==1&&acquires==1);
  assert(zrb_bo_free(&vm,h)==ZRB_BUSY);assert(zrb_cpu_unmap(&vm,h,token)==ZRB_OK);
  assert(!zrb_memory_for_token(&vm,token));assert(zrb_bo_free(&vm,h)==ZRB_OK&&releases==1);
  assert(!zrb_find(&vm,h));assert(zrb_bo_free(&vm,h)==ZRB_STALE);assert(zrb_vm_audit(&vm)==ZRB_OK);
  assert(!memcmp(saved,boot_cpu,sizeof(saved)));assert(vm.d.objects==0&&vm.d.mapped==0&&vm.d.owned_backing_bytes==0);
  uint64_t next=0;assert(zrb_bo_alloc(&vm,8192,16,&next)==ZRB_OK&&next!=h);
  assert(zrb_bo_map(&vm,next,0x20001000,3,0,2,&addr)==ZRB_RANGE);
  assert(zrb_bo_map(&vm,next,0x3fff0000,1,0,2,&addr)==ZRB_OK);assert(zrb_bo_free(&vm,next)==ZRB_OK);
 }
 reset(0,6);ready();uint64_t h1,h2,addr;assert(!zrb_bo_alloc(&vm,4096,12,&h1));assert(!zrb_bo_alloc(&vm,4096,12,&h2));
 assert(!zrb_bo_map(&vm,h1,0x20000000,3,0,2,&addr));assert(zrb_bo_map(&vm,h2,0x20000000,3,0,2,&addr)==ZRB_RANGE);
 assert(zrb_bo_map(&vm,h2,0x61000000,3,0,2,&addr)==ZRB_RANGE);
 assert(zrb_bo_map(&vm,h2,0x3ffff000,3,0,2,&addr)==ZRB_OK);
 assert(zrb_cpu_unmap(&vm,h1,1)==ZRB_ARGUMENT);
 assert(zrb_vm_audit(&vm)==ZRB_OK);
 reset(0,6);ready();vm.current_client=0;vm.current_va_start=0x20000000;vm.current_va_bytes=0x18000000;
 uint64_t bb=0,buddy=0;assert(!zrb_bo_alloc(&vm,4096,12,&bb));assert(!zrb_bo_map(&vm,bb,0x20000000,3,0,2,&addr));
 uint32_t bbtoken=0;uint64_t bbbytes=0;assert(!zrb_cpu_map(&vm,bb,&bbtoken,&bbbytes));
 vm.current_client=1;vm.current_va_start=0x38000000;vm.current_va_bytes=0x08000000;
 assert(!zrb_find(&vm,bb)&&!zrb_memory_for_token(&vm,bbtoken));assert(zrb_bo_free(&vm,bb)==ZRB_STALE);
 assert(!zrb_bo_alloc(&vm,4096,12,&buddy));assert(zrb_bo_map(&vm,buddy,0x20000000,3,0,2,&addr)==ZRB_RANGE);
 assert(!zrb_bo_map(&vm,buddy,0x38000000,3,0,2,&addr));
 struct zrb_ib cross={0x20000000,4};uint32_t crossFence=0;assert(zrb_submit(&vm,&bb,&cross,1,&crossFence)==ZRB_RANGE);
 assert(!zrb_vm_audit(&vm));
 vm.current_client=0;vm.current_va_start=0x20000000;vm.current_va_bytes=0x18000000;
 assert(!zrb_find(&vm,buddy));assert(zrb_memory_for_token(&vm,bbtoken));assert(!zrb_cpu_unmap(&vm,bb,bbtoken));
 for(unsigned test=14;test<=18;test++){
  reset(0,6);ready();uint64_t h=0;mode=test;
  if(test==14){assert(zrb_bo_alloc(&vm,4096,12,&h)==ZRB_MEMORY&&!vm.d.poisoned);continue;}
  if(test==15){assert(zrb_bo_alloc(&vm,4096,12,&h)==ZRB_MEMORY&&vm.d.poisoned&&vm.d.objects==1&&!releases);continue;}
  assert(zrb_bo_alloc(&vm,4096,12,&h)==ZRB_OK);assert(zrb_bo_map(&vm,h,0x20000000,3,0,2,&addr)==ZRB_OK);
  struct zrb_ib ib={0x20000000,4};uint32_t fence=0;
  int q=zrb_submit(&vm,&h,&ib,1,&fence);
  if(test==16||test==17){assert(q&&vm.d.poisoned&&!releases);continue;}
  assert(q==ZRB_OK&&zrb_wait(&vm,fence,0)==ZRB_IO&&vm.d.poisoned&&!releases);
 }
 reset(0,6);struct zrb_boot_view bad=view;bad.boot_data_pa[0]=view.root_pa;
 struct zrb_allocation pool={&pool_owner,pool_cpu,ZRB_TABLE_CPU_BYTES,ZRB_TABLE_CPU_BYTES};
 assert(zrb_prepare(&vm,&bad,&ops,&pool,pool_owner.pa)==ZRB_ARGUMENT&&!writes);
 bad=view;bad.boot_data_count=5;assert(zrb_prepare(&vm,&bad,&ops,&pool,pool_owner.pa)==ZRB_ARGUMENT);
 bad=view;bad.boot_mirror=(uint64_t*)bad.boot_tables;assert(zrb_prepare(&vm,&bad,&ops,&pool,pool_owner.pa)==ZRB_ARGUMENT);
 puts("ZRB_ACTUAL_CORE_HOST_PASS initial14/lifecycle2/owned-map-controls/fault5/argument3; synthetic hardware only");
 return 0;
}
