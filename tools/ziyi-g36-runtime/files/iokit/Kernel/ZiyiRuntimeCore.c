/* SPDX-License-Identifier: GPL-2.0-only */
#include "ZiyiRuntimeCore.h"
#include <string.h>
#define ZRB_PHYSICAL_END (1ull<<36)
#define ZRB_NC_RW (0x0060000000000e43ull)
#define ZRB_NC_RO (0x0060000000000ec3ull)
static int zrb_overlap(uint64_t a,uint64_t an,uint64_t b,uint64_t bn){
 return an>UINT64_MAX-a||bn>UINT64_MAX-b||(a<b+bn&&b<a+an);
}
static int zrb_cpu_overlap(const void*a,size_t n,const void*b,size_t m){
 return zrb_overlap((uintptr_t)a,n,(uintptr_t)b,m);
}
static int zrb_pa(uint64_t p,uint64_t bytes,unsigned alignment){
 return p&&!(p&(alignment-1u))&&bytes&&p<ZRB_PHYSICAL_END&&bytes<=ZRB_PHYSICAL_END-p;
}
static int zrb_error(struct zrb_vm*s,unsigned e){
 s->d.failed_stage=s->d.stage;s->d.error=e;s->d.stage=ZRB_REFUSED;s->d.poisoned=1;return e;
}
static uint64_t zrb_expected_root(const struct zrb_vm*s){return s->root_published?(s->pool_pa|3):0;}
static int zrb_read(struct zrb_vm*s,uint64_t at,uint32_t*v){
 s->d.last_mmio_address=at;s->d.last_mmio_valid=0;s->d.last_mmio_mask=0;s->d.last_mmio_expected=0;
 int q=s->boot.read32(s->boot.cookie,at,v);if(q){s->d.last_mmio_value=*v;s->d.last_mmio_valid=1;}return q;
}
static int zrb_expected32(struct zrb_vm*s,uint64_t at,uint32_t expected){
 uint32_t v=0;int q=zrb_read(s,at,&v);s->d.last_mmio_expected=expected;s->d.last_mmio_mask=UINT32_MAX;return q&&v==expected;
}
/* The inherited G24 graph is a three-level 39-bit stage1 root. Preserve its
 * whole 1536-word graph and the old guard quarter. Only empty L1[0] changes;
 * L1[1] (boot/SQE/ring) and every existing route remain exact. */
static int zrb_boot_tables(const struct zrb_vm*s){
 const struct zrb_boot_view*b=&s->boot;uint64_t runtime=zrb_expected_root(s);
 for(unsigned level=0;level<3;level++)for(unsigned index=0;index<512;index++){
  uint64_t expected=0;
  if(level==0&&index==0)expected=runtime;
  if(level==0&&index==1)expected=(b->root_pa+4096)|3;
  if(level==1&&index==((ZRB_BOOT_IOVA>>21)&511))expected=(b->root_pa+8192)|3;
  unsigned first=(unsigned)(ZRB_BOOT_IOVA>>12)&511;
  if(level==2&&index>=first&&index<first+b->boot_data_count*4){
   unsigned n=index-first;
   expected=(b->boot_data_pa[n/4]+(n%4)*4096ull)|0xe03ull|((n>=12&&n<24)?0xc0ull:0x40ull);
  }
  if(b->boot_tables[level*512+index]!=expected||b->boot_mirror[level*512+index]!=expected)return 0;
 }
 const volatile uint8_t*guard=(const volatile uint8_t*)b->boot_tables;
 for(unsigned i=12288;i<16384;i++)if(guard[i]!=0xa5)return 0;
 return 1;
}
static int zrb_hardware(struct zrb_vm*s,int idle,int initial){
 struct zrb_boot_view*b=&s->boot;
 const uint64_t at[]={0x3da0804,0x3da0c04,0x3da0808,0x3da0c08,0x3da0800,0x3da0c00,
  0x3db2000,0x3da1000,0x3da1800,0x3db0000,0x3db0010,0x3db0030,0x3db0020,0x3db0024,
  0x3db0028,0x3db002c,0x3db0038,0x3db003c,0x3d7e070,0x3d7e600,0x3d7e000,
  0x3d02000,0x3d02004,0x3d02008,0x3d02010,0x3d02014,0x3d020c0,0x3d020c4,0x3d02020};
 const uint32_t want[]={0x84000000,0x300,0x84000001,0x300,0x84000005,0x302,
  0xc00027,0x1f300,1,0xc00127,0x38071,0x803519,(uint32_t)b->root_pa,(uint32_t)(b->root_pa>>32),
  0,0,0xf404ff44,0xefe4,0x100,1,0,0x61000000,0,0x20b,0x61008040,0,0x6100c000,0,1};
 for(unsigned i=0;i<sizeof(at)/sizeof(at[0]);i++)if(!zrb_expected32(s,at[i],want[i]))return 0;
 uint32_t rptr,wptr,status,intr,cp,protect,fsr,global,sp,gx;
 if(!zrb_read(s,0x3d02018,&rptr)||!zrb_read(s,0x3d0201c,&wptr)||
    !zrb_read(s,0x3d00840,&status)||!zrb_read(s,0x3d00804,&intr)||
    !zrb_read(s,0x3d02084,&cp)||!zrb_read(s,0x3d02090,&protect)||
    !zrb_read(s,0x3db0058,&fsr)||!zrb_read(s,0x3da0048,&global)||
    !zrb_read(s,0x3d7e340,&sp)||!zrb_read(s,0x3d9905c,&gx))return 0;
 if(rptr>=4096||wptr>=4096||cp||protect||(intr&0x13000282u)||(fsr&0xc00001feu)||global||(sp&0xc0)||!(gx&0x80000000u))return 0;
 if(idle&&(rptr!=wptr||(status&(1u<<23))))return 2;
 if(initial&&(rptr!=b->completed_wptr||wptr!=b->completed_wptr))return 0;
 return 1;
}
static int zrb_pool_shape(const struct zrb_vm*s){
 const volatile uint64_t*p=(const volatile uint64_t*)s->pool.cpu;
 for(unsigned i=0;i<512;i++){
  uint64_t expected=i<256?0:(s->pool_pa+(uint64_t)(i-255)*4096)|3;
  if(p[i]!=expected)return 0;
 }
 const volatile uint8_t*b=(const volatile uint8_t*)p;
 for(unsigned i=257*4096;i<ZRB_TABLE_CPU_BYTES;i++)if(b[i]!=(uint8_t)(0x96u^(i&255u)))return 0;
 return 1;
}
int zrb_guard(struct zrb_vm*s,int idle){
 if(!s||!s->initialized)return ZRB_NOT_READY;
 if(s->d.poisoned)return ZRB_POISONED;
 if(!s->boot.qualified(s->boot.cookie,s->boot.epoch,zrb_expected_root(s))||
    !s->ops.verify_nc(s->ops.cookie,&s->pool)||!zrb_boot_tables(s)||!zrb_pool_shape(s))return zrb_error(s,ZRB_OWNER);
 int hw=zrb_hardware(s,idle,0);if(hw==2)return ZRB_BUSY;
 if(!hw)return zrb_error(s,ZRB_IO);
 return ZRB_OK;
}
static int zrb_sync(struct zrb_vm*s){
 if(zrb_guard(s,1))return ZRB_OWNER;
 if(!s->boot.barrier(s->boot.cookie))return zrb_error(s,ZRB_IO);
 ++s->d.tlb_writes;
 if(!s->boot.write32(s->boot.cookie,0x3db0610,0))return zrb_error(s,ZRB_IO);
 if(zrb_guard(s,1))return ZRB_OWNER;
 ++s->d.tlb_writes;
 if(!s->boot.write32(s->boot.cookie,0x3db07f0,UINT32_MAX)||!s->boot.barrier(s->boot.cookie))return zrb_error(s,ZRB_IO);
 for(unsigned i=0;i<256;i++){
  uint32_t v=0;++s->d.tlb_polls;
  if(!zrb_read(s,0x3db07f4,&v)||v>1)return zrb_error(s,ZRB_IO);
  if(!v){
   if(!s->boot.barrier(s->boot.cookie))return zrb_error(s,ZRB_IO);
   return zrb_guard(s,1);
  }
  if(i==255)return zrb_error(s,ZRB_TIMEOUT);
  if(!s->boot.delay_us(s->boot.cookie,1))return zrb_error(s,ZRB_IO);
 }
 return zrb_error(s,ZRB_TIMEOUT);
}
static int zrb_pool_pa_valid(const struct zrb_vm*s,uint64_t pa,uint64_t n){
 const struct zrb_boot_view*b=&s->boot;
 if(!zrb_pa(pa,n,4096)||zrb_overlap(pa,n,s->pool_pa,ZRB_TABLE_CPU_BYTES)||
    zrb_overlap(pa,n,b->root_pa,16384)||zrb_overlap(pa,n,b->hfi_pa,16384)||zrb_overlap(pa,n,b->pas_metadata_pa,16384))return 0;
 for(unsigned i=0;i<b->boot_data_count;i++)if(zrb_overlap(pa,n,b->boot_data_pa[i],16384))return 0;
 return 1;
}
int zrb_prepare(struct zrb_vm*s,const struct zrb_boot_view*b,const struct zrb_ops*o,
 const struct zrb_allocation*pool,uint64_t pa){
 if(!s||!b||!o||!pool||s->initialized||s->d.stage||s->d.poisoned||
    !b->cookie||!b->qualified||!b->read32||!b->write32||!b->barrier||!b->delay_us||!b->now_us||
    !o->allocate_nc||!o->physical_page||!o->verify_nc||!o->hold||!o->retire||!o->release||!o->publish||!o->acquire||!o->submit||!o->wait||
    !b->epoch||b->chip_id!=0x06060201||b->reserved||(b->boot_data_count!=6&&b->boot_data_count!=7)||
    !b->boot_tables||!b->boot_mirror||((uintptr_t)b->boot_tables&16383u)||((uintptr_t)b->boot_mirror&7u)||
    !zrb_pa(b->root_pa,16384,16384)||!zrb_pa(b->hfi_pa,16384,16384)||!zrb_pa(b->pas_metadata_pa,16384,16384)||
    !zrb_pa(pa,ZRB_TABLE_CPU_BYTES,16384)||!pool->owner||!pool->cpu||((uintptr_t)pool->cpu&16383u)||
    pool->logical_bytes!=ZRB_TABLE_CPU_BYTES||pool->backing_bytes!=ZRB_TABLE_CPU_BYTES||
    b->ring_bytes!=16384||b->fence_bytes!=16384||b->rptr_shadow_offset!=64||b->timestamp_offset!=20||
    b->completed_wptr>=4096||!b->completed_wptr||
    (uintptr_t)b->ring!=(uintptr_t)b->boot_tables+16384||(uintptr_t)b->fence!=(uintptr_t)b->boot_tables+49152||
    zrb_cpu_overlap(s,sizeof(*s),b,sizeof(*b))||zrb_cpu_overlap(s,sizeof(*s),o,sizeof(*o))||
    zrb_cpu_overlap(s,sizeof(*s),pool,sizeof(*pool))||zrb_cpu_overlap(s,sizeof(*s),pool->cpu,ZRB_TABLE_CPU_BYTES)||
    zrb_cpu_overlap(pool->cpu,ZRB_TABLE_CPU_BYTES,(const void*)b->boot_tables,16384)||
    zrb_cpu_overlap(pool->cpu,ZRB_TABLE_CPU_BYTES,b->boot_mirror,12288)||
    zrb_cpu_overlap((const void*)b->boot_tables,16384,b->boot_mirror,12288))return ZRB_ARGUMENT;
 uint64_t reserved[10]={b->root_pa,b->hfi_pa,b->pas_metadata_pa};unsigned nr=3;
 for(unsigned i=0;i<b->boot_data_count;i++){
  if(!zrb_pa(b->boot_data_pa[i],16384,16384))return ZRB_ARGUMENT;
  reserved[nr++]=b->boot_data_pa[i];
 }
 for(unsigned i=0;i<nr;i++){
  if(zrb_overlap(pa,ZRB_TABLE_CPU_BYTES,reserved[i],16384))return ZRB_ARGUMENT;
  for(unsigned j=0;j<i;j++)if(reserved[i]==reserved[j])return ZRB_ARGUMENT;
 }
 s->boot=*b;s->ops=*o;s->pool=*pool;s->pool_pa=pa;s->initialized=1;
 s->d.epoch=b->epoch;s->d.pool_pa=pa;s->d.stage=ZRB_NEW;
 if(!b->qualified(b->cookie,b->epoch,0)||!o->verify_nc(o->cookie,pool)||!zrb_boot_tables(s)||zrb_hardware(s,1,1)!=1)return zrb_error(s,ZRB_OWNER);
 for(unsigned i=0;i<ZRB_TABLE_CPU_BYTES/4096;i++){
  uint64_t got=0;if(!o->physical_page(o->cookie,pool,(uint64_t)i*4096,&got)||got!=pa+(uint64_t)i*4096)return zrb_error(s,ZRB_MEMORY);
 }
 if(!o->hold(o->cookie,pool))return zrb_error(s,ZRB_MEMORY);
 volatile uint64_t*p=(volatile uint64_t*)pool->cpu;
 for(unsigned i=0;i<257*512;i++)p[i]=0;
 for(unsigned i=256;i<512;i++)p[i]=(pa+(uint64_t)(i-255)*4096)|3;
 volatile uint8_t*guard=(volatile uint8_t*)p;
 for(unsigned i=257*4096;i<ZRB_TABLE_CPU_BYTES;i++)guard[i]=(uint8_t)(0x96u^(i&255u));
 if(!b->barrier(b->cookie)||!zrb_pool_shape(s))return zrb_error(s,ZRB_IO);
 for(unsigned i=512;i<257*512;i++)if(p[i])return zrb_error(s,ZRB_TABLE);
 s->d.stage=ZRB_PREPARED;return ZRB_OK;
}
int zrb_activate(struct zrb_vm*s){
 if(!s||!s->initialized||s->d.stage!=ZRB_PREPARED||s->root_published)return ZRB_NOT_READY;
 if(zrb_guard(s,1)||!zrb_hardware(s,1,1))return ZRB_OWNER;
 if(s->boot.boot_tables[0]||s->boot.boot_mirror[0])return zrb_error(s,ZRB_TABLE);
 if(!s->boot.barrier(s->boot.cookie)||zrb_guard(s,1))return zrb_error(s,ZRB_OWNER);
 /* Publish only one previously invalid root entry. Matching CPU metadata is
  * updated without calls/yields; unchanged boot subtree remains retained. */
 uint64_t leaf=s->pool_pa|3;
 s->boot.boot_tables[0]=leaf;s->boot.boot_mirror[0]=leaf;__atomic_store_n(&s->root_published,1,__ATOMIC_RELEASE);
 s->d.runtime_l1_entry=leaf;s->d.root_writes=1;s->d.stage=ZRB_ROOT_LIVE;
 if(!s->boot.barrier(s->boot.cookie))return zrb_error(s,ZRB_IO);
 int q=zrb_sync(s);if(q)return q;
 s->d.stage=ZRB_ACTIVE;return ZRB_OK;
}
int zrb_set_ring_ready(struct zrb_vm*s){
 if(!s||s->d.stage!=ZRB_ACTIVE||s->ring_ready)return ZRB_NOT_READY;
 if(zrb_guard(s,1))return ZRB_OWNER;
 s->ring_ready=1;return ZRB_OK;
}
struct zrb_object*zrb_find(struct zrb_vm*s,uint64_t handle){
 unsigned slot=(unsigned)handle;
 if(!s||!slot||slot>ZRB_MAX_OBJECTS)return 0;
 struct zrb_object*b=&s->objects[slot-1];return b->used&&b->handle==handle&&b->client==s->current_client?b:0;
}
static int zrb_ready(struct zrb_vm*s){return s&&s->initialized&&s->d.stage==ZRB_ACTIVE&&s->ring_ready&&!s->d.poisoned;}
int zrb_bo_alloc(struct zrb_vm*s,uint64_t n,unsigned align,uint64_t*out){
 if(!out)return ZRB_ARGUMENT;*out=0;
 if(!zrb_ready(s))return ZRB_NOT_READY;
 if(!n||(n&4095u)||n>ZRB_MAX_BO_BYTES||align<12||align>24)return ZRB_ARGUMENT;
 uint64_t backing=(n+16383)&~16383ull;
 if(backing>ZRB_BACKING_BUDGET-s->d.owned_backing_bytes)return ZRB_MEMORY;
 struct zrb_object*b=0;unsigned slot=0;
 for(unsigned i=0;i<ZRB_MAX_OBJECTS;i++)if(!s->objects[i].used&&s->objects[i].generation<0xfffffu){b=&s->objects[i];slot=i;break;}
 if(!b)return ZRB_MEMORY;
 if(zrb_guard(s,0))return ZRB_OWNER;
 struct zrb_allocation a={0};
 if(!s->ops.allocate_nc(s->ops.cookie,n,ZRB_BACKING_BUDGET-s->d.owned_backing_bytes,&a)){
  if(a.owner||a.cpu){
   unsigned generation=b->generation+1;memset(b,0,sizeof(*b));b->generation=generation;b->used=1;
   b->handle=((uint64_t)generation<<32)|(slot+1);b->allocation=a;b->client=s->current_client;++s->d.objects;
   if(a.backing_bytes<=ZRB_BACKING_BUDGET-s->d.owned_backing_bytes)s->d.owned_backing_bytes+=a.backing_bytes;
   return zrb_error(s,ZRB_MEMORY);
  }
  return ZRB_MEMORY;
 }
 /* Retain malformed/uncertain allocations as poisoned entries; never guess
  * that an allocator error made a DMA/CPU view disappear. */
 unsigned generation=b->generation+1;memset(b,0,sizeof(*b));b->generation=generation;b->used=1;b->handle=((uint64_t)generation<<32)|(slot+1);b->allocation=a;b->client=s->current_client;
 ++s->d.objects;s->d.owned_backing_bytes+=backing;
 if(!a.owner||!a.cpu||((uintptr_t)a.cpu&16383u)||a.logical_bytes!=n||a.backing_bytes!=backing||!s->ops.verify_nc(s->ops.cookie,&a))return zrb_error(s,ZRB_MEMORY);
 for(uint64_t off=0;off<backing;off+=4096){
  uint64_t pa=0;
  if(!s->ops.physical_page(s->ops.cookie,&a,off,&pa)||!zrb_pool_pa_valid(s,pa,4096))return zrb_error(s,ZRB_MEMORY);
 }
 b->alignment=align;b->cpu_token=(generation<<12)|slot;*out=b->handle;return ZRB_OK;
}
static volatile uint64_t*zrb_pte(struct zrb_vm*s,uint64_t iova){
 uint64_t off=iova-ZRB_VA_START;
 return (volatile uint64_t*)s->pool.cpu+512+(off>>21)*512+((off>>12)&511);
}
static int zrb_range_free(struct zrb_vm*s,uint64_t at,uint64_t n){
 for(unsigned i=0;i<ZRB_MAX_OBJECTS;i++){
  struct zrb_object*b=&s->objects[i];
  if(b->used&&b->mapped&&zrb_overlap(at,n,b->iova,b->allocation.logical_bytes))return 0;
 }
 return 1;
}
int zrb_bo_map(struct zrb_vm*s,uint64_t h,uint64_t at,unsigned permissions,unsigned wb,unsigned sh,uint64_t*out){
 if(!out)return ZRB_ARGUMENT;*out=0;
 if(!zrb_ready(s))return ZRB_NOT_READY;
 struct zrb_object*b=zrb_find(s,h);if(!b)return ZRB_STALE;
 if(b->mapped)return ZRB_BUSY;
 if(!(permissions&1u)||(permissions&~3u)||wb||sh!=2)return ZRB_UNSUPPORTED;
 uint64_t n=b->allocation.logical_bytes;
 uint64_t start=s->current_va_bytes?s->current_va_start:ZRB_VA_START;
 uint64_t length=s->current_va_bytes?s->current_va_bytes:ZRB_VA_BYTES;
 if(start<ZRB_VA_START||length>ZRB_VA_BYTES||start-ZRB_VA_START>ZRB_VA_BYTES-length)return ZRB_RANGE;
 if((at&((1ull<<b->alignment)-1u))||at<start||at>=start+length||n>start+length-at||!zrb_range_free(s,at,n))return ZRB_RANGE;
 if(zrb_guard(s,1))return ZRB_BUSY;
 if(!s->ops.verify_nc(s->ops.cookie,&b->allocation))return zrb_error(s,ZRB_MEMORY);
 for(uint64_t off=0;off<n;off+=4096){
  uint64_t pa=0;if(*zrb_pte(s,at+off)||!s->ops.physical_page(s->ops.cookie,&b->allocation,off,&pa)||!zrb_pool_pa_valid(s,pa,4096))return zrb_error(s,ZRB_TABLE);
 }
 if(!s->ops.hold(s->ops.cookie,&b->allocation))return zrb_error(s,ZRB_MEMORY);
 b->held=1;b->mapped=1;b->iova=at;b->permissions=permissions;++s->d.mapped;
 for(uint64_t off=0;off<n;off+=4096){
  uint64_t pa=0;
  if(!s->ops.physical_page(s->ops.cookie,&b->allocation,off,&pa))return zrb_error(s,ZRB_MEMORY);
  *zrb_pte(s,at+off)=pa|((permissions&2u)?ZRB_NC_RW:ZRB_NC_RO);
 }
 if(!s->boot.barrier(s->boot.cookie))return zrb_error(s,ZRB_IO);
 for(uint64_t off=0;off<n;off+=4096){
  uint64_t pa=0;if(!s->ops.physical_page(s->ops.cookie,&b->allocation,off,&pa)||
   *zrb_pte(s,at+off)!=(pa|((permissions&2u)?ZRB_NC_RW:ZRB_NC_RO)))return zrb_error(s,ZRB_TABLE);
 }
 int q=zrb_sync(s);if(q)return q;*out=at;return ZRB_OK;
}
int zrb_wait(struct zrb_vm*s,uint32_t fence,uint32_t timeout){
 if(!zrb_ready(s))return ZRB_NOT_READY;
 if(!fence||fence>s->d.submitted_fence||timeout>3000000u)return ZRB_ARGUMENT;
 if(fence<=s->d.completed_fence)return ZRB_OK;
 if(zrb_guard(s,0))return ZRB_OWNER;
 uint32_t observed=0;int q=s->ops.wait(s->ops.cookie,fence,timeout,&observed);
 if(q<0)return zrb_error(s,ZRB_IO);
 if(!q)return ZRB_TIMEOUT;
 if(observed<fence||observed>s->d.submitted_fence)return zrb_error(s,ZRB_IO);
 s->d.completed_fence=observed;
 for(unsigned i=0;i<ZRB_MAX_OBJECTS;i++){
  struct zrb_object*b=&s->objects[i];
  if(b->used&&b->mapped&&b->last_fence&&b->last_fence<=observed&&
     !s->ops.acquire(s->ops.cookie,&b->allocation,0,b->allocation.logical_bytes))return zrb_error(s,ZRB_IO);
 }
 return zrb_guard(s,0);
}
int zrb_bo_free(struct zrb_vm*s,uint64_t h){
 if(!zrb_ready(s))return ZRB_NOT_READY;
 struct zrb_object*b=zrb_find(s,h);if(!b)return ZRB_STALE;
 if(b->cpu_views||b->last_fence>s->d.completed_fence)return ZRB_BUSY;
 if(zrb_guard(s,1))return ZRB_BUSY;
 if(b->mapped){
  for(uint64_t off=0;off<b->allocation.logical_bytes;off+=4096){
   uint64_t pa=0;if(!s->ops.physical_page(s->ops.cookie,&b->allocation,off,&pa)||
    *zrb_pte(s,b->iova+off)!=(pa|((b->permissions&2u)?ZRB_NC_RW:ZRB_NC_RO)))return zrb_error(s,ZRB_TABLE);
  }
  for(uint64_t off=0;off<b->allocation.logical_bytes;off+=4096)*zrb_pte(s,b->iova+off)=0;
  if(!s->boot.barrier(s->boot.cookie))return zrb_error(s,ZRB_IO);
  for(uint64_t off=0;off<b->allocation.logical_bytes;off+=4096)if(*zrb_pte(s,b->iova+off))return zrb_error(s,ZRB_TABLE);
  int q=zrb_sync(s);if(q)return q;
  b->mapped=0;--s->d.mapped;
  if(!s->ops.retire(s->ops.cookie,&b->allocation))return zrb_error(s,ZRB_MEMORY);
  b->held=0;
 }
 uint64_t bytes=b->allocation.backing_bytes;
 if(!s->ops.release(s->ops.cookie,&b->allocation))return zrb_error(s,ZRB_MEMORY);
 b->used=0;--s->d.objects;s->d.owned_backing_bytes-=bytes;return ZRB_OK;
}
int zrb_cpu_map(struct zrb_vm*s,uint64_t h,uint32_t*token,uint64_t*bytes){
 if(!token||!bytes)return ZRB_ARGUMENT;*token=0;*bytes=0;
 if(!zrb_ready(s))return ZRB_NOT_READY;
 struct zrb_object*b=zrb_find(s,h);if(!b)return ZRB_STALE;
 if(b->cpu_views==UINT32_MAX||s->d.live_cpu_views==UINT32_MAX)return ZRB_RANGE;
 ++b->cpu_views;++s->d.live_cpu_views;*token=b->cpu_token;*bytes=b->allocation.backing_bytes;return ZRB_OK;
}
int zrb_cpu_unmap(struct zrb_vm*s,uint64_t h,uint32_t token){
 if(!zrb_ready(s))return ZRB_NOT_READY;
 struct zrb_object*b=zrb_find(s,h);if(!b)return ZRB_STALE;
 if(!token||token!=b->cpu_token||!b->cpu_views)return ZRB_ARGUMENT;
 --b->cpu_views;--s->d.live_cpu_views;return ZRB_OK;
}
const struct zrb_allocation*zrb_memory_for_token(struct zrb_vm*s,uint32_t token){
 if(!zrb_ready(s)||!token)return 0;
 unsigned slot=token&4095u;struct zrb_object*b=&s->objects[slot];
 return b->used&&b->client==s->current_client&&b->cpu_token==token&&b->cpu_views?&b->allocation:0;
}
int zrb_submit(struct zrb_vm*s,const uint64_t*handles,const struct zrb_ib*ibs,size_t n,uint32_t*fence){
 if(!fence)return ZRB_ARGUMENT;*fence=0;
 if(!zrb_ready(s))return ZRB_NOT_READY;
 if(!handles||!ibs||!n||n>ZRB_MAX_IBS||s->d.submitted_fence==UINT32_MAX)return ZRB_ARGUMENT;
 if(zrb_guard(s,0))return ZRB_OWNER;
 for(size_t i=0;i<n;i++){
  struct zrb_object*b=zrb_find(s,handles[i]);
  if(!b||!b->mapped||!ibs[i].bytes||(ibs[i].bytes&3u)||ibs[i].bytes/4>0xfffffu||
     ibs[i].iova<b->iova||ibs[i].iova-b->iova>b->allocation.logical_bytes||
     ibs[i].bytes>b->allocation.logical_bytes-(ibs[i].iova-b->iova))return ZRB_RANGE;
 }
 /* Legacy ABI cannot enumerate every indirectly referenced BO. Retain and
  * publish every mapping of this one admitted client until this serial. */
 for(unsigned i=0;i<ZRB_MAX_OBJECTS;i++){
  struct zrb_object*b=&s->objects[i];
  if(b->used&&b->mapped&&b->client==s->current_client&&(!s->ops.verify_nc(s->ops.cookie,&b->allocation)||
     !s->ops.publish(s->ops.cookie,&b->allocation,0,b->allocation.logical_bytes)))return zrb_error(s,ZRB_MEMORY);
 }
 uint32_t serial=0;
 if(!s->ops.submit(s->ops.cookie,ibs,n,&serial)||serial!=s->d.submitted_fence+1)return zrb_error(s,ZRB_IO);
 s->d.submitted_fence=serial;
 for(unsigned i=0;i<ZRB_MAX_OBJECTS;i++)if(s->objects[i].used&&s->objects[i].mapped&&s->objects[i].client==s->current_client)s->objects[i].last_fence=serial;
 *fence=serial;return ZRB_OK;
}
int zrb_vm_audit(struct zrb_vm*s){
 if(zrb_guard(s,0))return ZRB_OWNER;
 for(uint64_t off=0;off<ZRB_VA_BYTES;off+=4096){
  uint64_t iova=ZRB_VA_START+off,expected=0,actual=*zrb_pte(s,iova);
  if(!actual)continue;
  for(unsigned i=0;i<ZRB_MAX_OBJECTS;i++){
   struct zrb_object*b=&s->objects[i];
   if(b->used&&b->mapped&&iova>=b->iova&&iova-b->iova<b->allocation.logical_bytes){
    uint64_t pa=0;if(!s->ops.physical_page(s->ops.cookie,&b->allocation,iova-b->iova,&pa))return zrb_error(s,ZRB_MEMORY);
    expected=pa|((b->permissions&2u)?ZRB_NC_RW:ZRB_NC_RO);break;
   }
  }
  if(actual!=expected)return zrb_error(s,ZRB_TABLE);
 }
 for(unsigned i=0;i<ZRB_MAX_OBJECTS;i++){
  struct zrb_object*b=&s->objects[i];
  if(!b->used||!b->mapped)continue;
  for(uint64_t off=0;off<b->allocation.logical_bytes;off+=4096){
   uint64_t pa=0;if(!s->ops.physical_page(s->ops.cookie,&b->allocation,off,&pa))return zrb_error(s,ZRB_MEMORY);
   if(*zrb_pte(s,b->iova+off)!=(pa|((b->permissions&2u)?ZRB_NC_RW:ZRB_NC_RO)))return zrb_error(s,ZRB_TABLE);
  }
 }
 return ZRB_OK;
}
