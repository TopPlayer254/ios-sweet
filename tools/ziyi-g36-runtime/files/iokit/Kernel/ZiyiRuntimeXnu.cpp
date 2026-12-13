/* SPDX-License-Identifier: GPL-2.0-only */
#include "ZiyiRuntimeCore.h"
#include "ZiyiRuntimeFacts.h"
#include "NativeAdrenoMemory.h"
#include "NativeAdrenoRing.h"
#include "NativeAdrenoABI.h"
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <vm/pmap.h>
#include <string.h>
#include <kern/clock.h>
#include "GPUStatus.h"
extern "C" uint64_t kvtophys(vm_offset_t);
extern "C" {uint64_t (*native_adreno_vm_now_us)(void)=nullptr;}

namespace {
zrb_vm runtime;
NativeAdrenoMemory *reservedTables;
NativeAdrenoRing *runtimeRing;
NativeAdrenoRingAdoptReceipt ringReceipt;
NativeAdrenoRingClock ringClock;
IOLock *runtimeGate;
uint64_t reservedEpoch;
bool reserveAttempted,handoffAttempted,deviceFactsReady;
unsigned runtimeReady,backendPrepared;
uint64_t gpdEpoch,gpdBootFailure,gpdPublicationFailure;
uint64_t gpdSubmits[2],gpdCompletions[2],gpdLastCompletion[2];
uint32_t gpdLastFence[2],gpdBits,gpdFps,gpdCopy,gpdCopyMax,gpdQueueMax;
gpd_facts gpdFacts;
uint64_t gpdNow(){uint64_t ns=0;absolutetime_to_nanoseconds(mach_absolute_time(),&ns);return ns;}
void gpdComplete(unsigned client,uint32_t serial){
 if(client>1||!serial)return;
 uint32_t old=gpdLastFence[client];
 if(!old||(int32_t)(serial-old)>0){gpdLastFence[client]=serial;
  __atomic_add_fetch(&gpdCompletions[client],1ull,__ATOMIC_RELAXED);
  __atomic_store_n(&gpdLastCompletion[client],gpdNow(),__ATOMIC_RELEASE);}
}
zrb_device_facts deviceFacts;
bool queues[2][9];
struct FenceOwner {uint32_t serial,client;};
FenceOwner fenceOwners[4096];
bool selectClient(unsigned client){
 if(client>1)return false;runtime.current_client=client;
 runtime.current_va_start=client?0x38000000ull:0x20000000ull;
 runtime.current_va_bytes=client?0x08000000ull:0x18000000ull;return true;
}
bool ownsFence(unsigned client,uint64_t serial){
 return serial&&serial<=UINT32_MAX&&fenceOwners[serial%4096].serial==serial&&fenceOwners[serial%4096].client==client;
}

NativeAdrenoMemory *memory(const zrb_allocation *a){return a?static_cast<NativeAdrenoMemory*>(a->owner):nullptr;}
int nc(void*,const zrb_allocation*a){
 NativeAdrenoMemory*m=memory(a);
 if(!m||m->quarantined()||!m->backed()||m->imported()||!m->writeCombined()||
    m->bytes()!=a->logical_bytes||m->backingBytes()!=a->backing_bytes||m->mapping()!=a->cpu||
    !a->cpu||(reinterpret_cast<uintptr_t>(a->cpu)&16383)||!a->backing_bytes||(a->backing_bytes&16383))return 0;
 NativeAdrenoCpuState cpu{};if(NativeAdrenoQueryCpu4K(&cpu)!=kIOReturnSuccess)return 0;
 for(uint64_t off=0;off<a->backing_bytes;off+=16384){
  uint64_t pa=kvtophys(reinterpret_cast<vm_offset_t>(a->cpu)+off);
  if(!pa||(pa&16383)||pa>=(1ull<<36)||NativeAdrenoQueryPageCacheMode(pa)!=NativeAdrenoCpuCacheMode::NormalUncached)return 0;
 }
 return 1;
}
int page(void*,const zrb_allocation*a,uint64_t off,uint64_t*pa){
 NativeAdrenoMemory*m=memory(a);
 if(!m||!pa||(off&4095)||off>=a->backing_bytes||m->mapping()!=a->cpu||m->backingBytes()!=a->backing_bytes)return 0;
 *pa=kvtophys(reinterpret_cast<vm_offset_t>(a->cpu)+off);
 return *pa&&!(*pa&4095)&&*pa<(1ull<<36);
}
int allocate(void*,uint64_t n,uint64_t budget,zrb_allocation*out){
 if(!out||n>SIZE_MAX||budget>SIZE_MAX)return 0;
 NativeAdrenoMemory*m=new NativeAdrenoMemory;
 if(!m)return 0;
 IOReturn q=m->allocate(static_cast<size_t>(n),36,false,static_cast<size_t>(budget<ZRB_MAX_BO_BYTES?budget:ZRB_MAX_BO_BYTES),false,false,true);
 if(q!=kIOReturnSuccess){
  if(m->backed()||m->quarantined()){m->quarantine();*out={m,m->mapping(),m->bytes(),m->backingBytes()};return 0;}
  delete m;return 0;
 }
 *out={m,m->mapping(),m->bytes(),m->backingBytes()};return 1;
}
int hold(void*,const zrb_allocation*a){auto*m=memory(a);return m&&m->holdForDevice()==kIOReturnSuccess;}
int retire(void*,const zrb_allocation*a){auto*m=memory(a);return m&&m->retireAfterQuiescence()==kIOReturnSuccess;}
int release(void*,zrb_allocation*a){
 auto*m=memory(a);if(!m||m->release(false)!=kIOReturnSuccess)return 0;delete m;*a={};return 1;
}
int publish(void*,const zrb_allocation*a,uint64_t off,uint64_t n){
 auto*m=memory(a);return m&&off<=SIZE_MAX&&n<=SIZE_MAX&&m->publishForDevice(static_cast<size_t>(off),static_cast<size_t>(n))==kIOReturnSuccess;
}
int acquire(void*,const zrb_allocation*a,uint64_t off,uint64_t n){
 auto*m=memory(a);return m&&off<=SIZE_MAX&&n<=SIZE_MAX&&m->acquireDeviceWrites(static_cast<size_t>(off),static_cast<size_t>(n))==kIOReturnSuccess;
}
int owner(void*,uint64_t epoch){
 const zrb_boot_view&b=runtime.boot;
 return !b.qualified||epoch!=b.epoch||runtime.d.poisoned||
  !b.qualified(b.cookie,epoch,runtime.root_published?(runtime.pool_pa|3):0);
}
int ringRead(void*,uint32_t reg,uint32_t*v){
 const zrb_boot_view&b=runtime.boot;
 if(owner(nullptr,b.epoch)||reg>=0x10000)return 1;
 return b.read32(b.cookie,0x3d00000ull+uint64_t(reg)*4,v)?0:1;
}
int ringWrite(void*,uint32_t reg,uint32_t v){
 const zrb_boot_view&b=runtime.boot;
 /* Runtime adoption never needs register programming other than actual WPTR.
  * Repeat the native lease check at this final volatile-store callback. */
 if(reg!=0x807||v>=4096||owner(nullptr,b.epoch))return 1;
 return b.write32(b.cookie,0x3d0201c,v)?0:1;
}
int wptr(void*c,uint32_t v){return ringWrite(c,0x807,v);}
int gpuBusy(void*,uint32_t*v){return ringRead(nullptr,0x210,v);}
int order(void*){
 const zrb_boot_view&b=runtime.boot;
 if(owner(nullptr,b.epoch))return 1;return b.barrier(b.cookie)?0:1;
}
int ringPublish(void*,const volatile uint32_t*p,size_t n){
 const zrb_boot_view&b=runtime.boot;
 if(p!=b.ring||n!=16384)return 1;return order(nullptr);
}
int fenceAcquire(void*,volatile uint32_t*p,size_t n){
 const zrb_boot_view&b=runtime.boot;
 if(p!=b.fence||n!=16384)return 1;return order(nullptr);
}
uint64_t now(void*){const zrb_boot_view&b=runtime.boot;return b.now_us?b.now_us(b.cookie):0;}
uint64_t memoryNow(){return now(nullptr);}
int idle(void*){const zrb_boot_view&b=runtime.boot;return b.delay_us&&b.delay_us(b.cookie,50)?0:1;}
uint32_t packet7(unsigned opcode,unsigned words){
 unsigned a=words,b=opcode,pa=1,pb=1;
 for(;a;a>>=1)pa^=a&1;for(;b;b>>=1)pb^=b&1;
 return 0x70000000u|words|(pa<<15)|(opcode<<16)|(pb<<23);
}
int submit(void*,const zrb_ib*ibs,size_t n,uint32_t*serial){
 if(!runtimeRing||!ibs||!n||n>NativeAdrenoAbiMaxBuffers)return 0;
 uint32_t words[NativeAdrenoAbiMaxBuffers*4];
 for(size_t i=0;i<n;i++){
  words[i*4]=packet7(0x3f,3);words[i*4+1]=static_cast<uint32_t>(ibs[i].iova);
  words[i*4+2]=static_cast<uint32_t>(ibs[i].iova>>32);words[i*4+3]=static_cast<uint32_t>(ibs[i].bytes/4);
 }
 return runtimeRing->submitFramed(words,n*4,serial)==kIOReturnSuccess;
}
int wait(void*,uint32_t serial,uint32_t timeout,uint32_t*observed){
 if(!runtimeRing)return -1;
 NativeAdrenoRingFence q=runtimeRing->wait(serial,&ringClock,timeout,observed);
 return q==NativeAdrenoRingFenceComplete?1:q==NativeAdrenoRingFenceTimeout?0:-1;
}
IOReturn ioStatus(int q){
 switch(q){case ZRB_OK:return kIOReturnSuccess;case ZRB_ARGUMENT:case ZRB_RANGE:return kIOReturnBadArgument;
 case ZRB_NOT_READY:case ZRB_OWNER:case ZRB_STALE:return kIOReturnNotReady;
 case ZRB_TIMEOUT:return kIOReturnTimeout;case ZRB_BUSY:return kIOReturnBusy;
 case ZRB_MEMORY:return kIOReturnNoResources;case ZRB_UNSUPPORTED:return kIOReturnUnsupported;
 default:return kIOReturnIOError;}
}
bool exact(const void*p,size_t n,size_t expected){return n==expected&&(expected==0||p);}
bool output(void*p,size_t*n,size_t expected){return n&&*n>=expected&&(expected==0||p);}
uint32_t timeoutUs(uint64_t ns){if(ns>=3000000000ull)return 3000000;return static_cast<uint32_t>((ns+999)/1000);}
int method(uint32_t selector,const void*in,size_t bytes,void*out,size_t*outBytes){
 if(!outBytes)return kIOReturnBadArgument;
 if(selector==NativeAdrenoMethodGetStatus){
  if(!exact(in,bytes,0)||!output(out,outBytes,sizeof(NativeAdrenoAbiStatus)))return kIOReturnBadArgument;
  *static_cast<NativeAdrenoAbiStatus*>(out)={runtime.d.poisoned?1ull:0ull,0};*outBytes=sizeof(NativeAdrenoAbiStatus);return kIOReturnSuccess;
 }
 if(!runtime.ring_ready||runtime.d.stage!=ZRB_ACTIVE||runtime.d.poisoned)return kIOReturnNotReady;
 switch(selector){
 case NativeAdrenoMethodQuery:{
  if(!exact(in,bytes,0)||!output(out,outBytes,sizeof(NativeAdrenoAbiParams)))return kIOReturnBadArgument;
  *static_cast<NativeAdrenoAbiParams*>(out)={1,39,36,0,ZRB_MAX_BO_BYTES};*outBytes=sizeof(NativeAdrenoAbiParams);return kIOReturnSuccess;}
 case NativeAdrenoMethodGetDeviceInfo:{
  if(!exact(in,bytes,0)||!output(out,outBytes,sizeof(NativeAdrenoAbiDeviceInfo)))return kIOReturnBadArgument;
  if(!deviceFactsReady)return kIOReturnNotReady;
  *static_cast<NativeAdrenoAbiDeviceInfo*>(out)={deviceFacts.chip_id,deviceFacts.gmem_bytes,deviceFacts.gmem_base,deviceFacts.uche_trap_base,
   runtime.current_va_start,runtime.current_va_bytes,deviceFacts.highest_bank_bit,deviceFacts.ubwc_swizzle,deviceFacts.macrotile_mode,deviceFacts.ubwc_version,NativeAdrenoDeviceClientIova,0};
  *outBytes=sizeof(NativeAdrenoAbiDeviceInfo);return kIOReturnSuccess;}
 case NativeAdrenoMethodBoAlloc:{
  if(!exact(in,bytes,sizeof(NativeAdrenoAbiBoAlloc))||!output(out,outBytes,sizeof(NativeAdrenoAbiBoAllocReply)))return kIOReturnBadArgument;
  const auto*r=static_cast<const NativeAdrenoAbiBoAlloc*>(in);if(r->allocation_flags)return kIOReturnUnsupported;
  uint64_t h=0;int q=zrb_bo_alloc(&runtime,r->bytes,r->align_log2,&h);if(q)return ioStatus(q);
  *static_cast<NativeAdrenoAbiBoAllocReply*>(out)={h};*outBytes=sizeof(NativeAdrenoAbiBoAllocReply);return kIOReturnSuccess;}
 case NativeAdrenoMethodBoMap:{
  if(!exact(in,bytes,sizeof(NativeAdrenoAbiBoMap))||!output(out,outBytes,sizeof(NativeAdrenoAbiBoMapReply)))return kIOReturnBadArgument;
  const auto*r=static_cast<const NativeAdrenoAbiBoMap*>(in);if(r->reserved)return kIOReturnBadArgument;
  if(runtime.d.submitted_fence>runtime.d.completed_fence){int q=zrb_wait(&runtime,runtime.d.submitted_fence,3000000);if(q)return ioStatus(q);}
  uint64_t at=0;int q=zrb_bo_map(&runtime,r->handle,r->iova,r->permissions,r->writeback,r->shareability,&at);if(q)return ioStatus(q);
  *static_cast<NativeAdrenoAbiBoMapReply*>(out)={at};*outBytes=sizeof(NativeAdrenoAbiBoMapReply);return kIOReturnSuccess;}
 case NativeAdrenoMethodBoFree:{
  if(!exact(in,bytes,sizeof(NativeAdrenoAbiBoFree)))return kIOReturnBadArgument;
  if(runtime.d.submitted_fence>runtime.d.completed_fence){int q=zrb_wait(&runtime,runtime.d.submitted_fence,3000000);if(q)return ioStatus(q);}
  int q=zrb_bo_free(&runtime,static_cast<const NativeAdrenoAbiBoFree*>(in)->handle);*outBytes=0;return ioStatus(q);}
 case NativeAdrenoMethodBoCpuMap:{
  if(!exact(in,bytes,sizeof(NativeAdrenoAbiBoCpuMap))||!output(out,outBytes,sizeof(NativeAdrenoAbiBoCpuMapReply)))return kIOReturnBadArgument;
  uint32_t token=0;uint64_t count=0;int q=zrb_cpu_map(&runtime,static_cast<const NativeAdrenoAbiBoCpuMap*>(in)->handle,&token,&count);if(q)return ioStatus(q);
  *static_cast<NativeAdrenoAbiBoCpuMapReply*>(out)={token,0,count};*outBytes=sizeof(NativeAdrenoAbiBoCpuMapReply);return kIOReturnSuccess;}
 case NativeAdrenoMethodBoCpuUnmap:{
  if(!exact(in,bytes,sizeof(NativeAdrenoAbiBoCpuUnmap)))return kIOReturnBadArgument;
  const auto*r=static_cast<const NativeAdrenoAbiBoCpuUnmap*>(in);if(r->reserved)return kIOReturnBadArgument;
  int q=zrb_cpu_unmap(&runtime,r->handle,r->token);*outBytes=0;return ioStatus(q);}
 case NativeAdrenoMethodSubmit:{
  if(!exact(in,bytes,sizeof(NativeAdrenoAbiSubmit))||!output(out,outBytes,sizeof(NativeAdrenoAbiSubmitReply)))return kIOReturnBadArgument;
  const auto*r=static_cast<const NativeAdrenoAbiSubmit*>(in);if(r->reserved||!r->buffer_count||r->buffer_count>16||r->queue>8||!queues[runtime.current_client][r->queue]||r->wait_fence>UINT32_MAX)return kIOReturnBadArgument;
  if(r->wait_fence&&!ownsFence(runtime.current_client,r->wait_fence))return kIOReturnBadArgument;
  if(r->wait_fence){int q=zrb_wait(&runtime,static_cast<uint32_t>(r->wait_fence),timeoutUs(r->wait_timeout_ns));if(q)return ioStatus(q);}
  uint64_t handles[16];zrb_ib ibs[16];for(unsigned i=0;i<r->buffer_count;i++){handles[i]=r->buffers[i].handle;ibs[i]={r->buffers[i].iova,r->buffers[i].bytes};}
  uint32_t serial=0;int q=zrb_submit(&runtime,handles,ibs,r->buffer_count,&serial);if(q)return ioStatus(q);
  fenceOwners[serial%4096]={serial,runtime.current_client};
  __atomic_add_fetch(&gpdSubmits[runtime.current_client],1ull,__ATOMIC_RELAXED);
  *static_cast<NativeAdrenoAbiSubmitReply*>(out)={serial};*outBytes=sizeof(NativeAdrenoAbiSubmitReply);return kIOReturnSuccess;}
 case NativeAdrenoMethodWaitFence:{
  if(!exact(in,bytes,sizeof(NativeAdrenoAbiWaitFence)))return kIOReturnBadArgument;
  const auto*r=static_cast<const NativeAdrenoAbiWaitFence*>(in);if(!ownsFence(runtime.current_client,r->fence))return kIOReturnBadArgument;
  int q=zrb_wait(&runtime,static_cast<uint32_t>(r->fence),timeoutUs(r->timeout_ns));
  if(!q)gpdComplete(runtime.current_client,static_cast<uint32_t>(r->fence));*outBytes=0;return ioStatus(q);}
 case NativeAdrenoMethodCreateQueue:{
  if(!exact(in,bytes,sizeof(NativeAdrenoAbiQueue))||static_cast<const NativeAdrenoAbiQueue*>(in)->queue||!output(out,outBytes,sizeof(NativeAdrenoAbiQueueReply)))return kIOReturnBadArgument;
  for(unsigned i=1;i<9;i++)if(!queues[runtime.current_client][i]){queues[runtime.current_client][i]=true;*static_cast<NativeAdrenoAbiQueueReply*>(out)={i};*outBytes=sizeof(NativeAdrenoAbiQueueReply);return kIOReturnSuccess;}
  return kIOReturnNoResources;}
 case NativeAdrenoMethodCloseQueue:{
  if(!exact(in,bytes,sizeof(NativeAdrenoAbiQueue)))return kIOReturnBadArgument;
  uint64_t id=static_cast<const NativeAdrenoAbiQueue*>(in)->queue;if(!id||id>8||!queues[runtime.current_client][id])return kIOReturnBadArgument;
  if(runtime.d.submitted_fence!=runtime.d.completed_fence)return kIOReturnBusy;
  queues[runtime.current_client][id]=false;*outBytes=0;return kIOReturnSuccess;}
 case NativeAdrenoMethodSetMetadata:case NativeAdrenoMethodGetMetadata:{
  if(!exact(in,bytes,sizeof(NativeAdrenoAbiMetadata)))return kIOReturnBadArgument;
  const auto*r=static_cast<const NativeAdrenoAbiMetadata*>(in);if(r->reserved||r->bytes>64)return kIOReturnBadArgument;
  zrb_object*b=zrb_find(&runtime,r->handle);if(!b)return kIOReturnNotReady;
  if(selector==NativeAdrenoMethodSetMetadata){memcpy(b->metadata,r->text,r->bytes);b->metadata_bytes=r->bytes;*outBytes=0;return kIOReturnSuccess;}
  if(!output(out,outBytes,sizeof(NativeAdrenoAbiMetadata)))return kIOReturnBadArgument;
  NativeAdrenoAbiMetadata result{};result.handle=r->handle;result.bytes=b->metadata_bytes<r->bytes?b->metadata_bytes:r->bytes;memcpy(result.text,b->metadata,result.bytes);
  *static_cast<NativeAdrenoAbiMetadata*>(out)=result;*outBytes=sizeof(result);return kIOReturnSuccess;}
 default:return kIOReturnUnsupported;
 }
}
}

extern "C" int ziyi_gpu_runtime_reserve(uint64_t epoch){
 if(!epoch||reserveAttempted)return 0;reserveAttempted=true;reservedEpoch=epoch;
 runtimeGate=IOLockAlloc();if(!runtimeGate)return 0;
 reservedTables=new NativeAdrenoMemory;if(!reservedTables)return 0;
 if(reservedTables->allocate(ZRB_TABLE_CPU_BYTES,36,true,ZRB_TABLE_CPU_BYTES,false,false,true)!=kIOReturnSuccess)return 0;
 zrb_allocation a={reservedTables,reservedTables->mapping(),reservedTables->bytes(),reservedTables->backingBytes()};
 return nc(nullptr,&a);
}
extern "C" int ziyi_gpu_runtime_handoff(const zrb_boot_view*b){
 if(!b||!runtimeGate||!reservedTables||handoffAttempted||b->epoch!=reservedEpoch)return 0;handoffAttempted=true;
 IOLockLock(runtimeGate);
 zrb_allocation pool={reservedTables,reservedTables->mapping(),reservedTables->bytes(),reservedTables->backingBytes()};
 uint64_t pa=0;int ok=page(nullptr,&pool,0,&pa);
 zrb_ops o={nullptr,allocate,page,nc,hold,retire,release,publish,acquire,submit,wait};
 if(ok)ok=zrb_prepare(&runtime,b,&o,&pool,pa)==ZRB_OK;
 if(ok){
  native_adreno_vm_now_us=memoryNow;runtimeRing=new NativeAdrenoRing;
  NativeAdrenoRingIo io={nullptr,ringWrite,ringRead,order,wptr,gpuBusy,nullptr};
  NativeAdrenoRingCache cache={nullptr,ringPublish,fenceAcquire};
  NativeAdrenoRingAdoption adoption={nullptr,owner,b->epoch,b->chip_id,b->completed_wptr,b->rptr_shadow_offset,b->timestamp_offset};
  ok=runtimeRing&&runtimeRing->adopt(&io,&cache,b->ring,16384,ZRB_BOOT_IOVA,b->fence,16384,ZRB_BOOT_IOVA+32768,&adoption,&ringReceipt)==kIOReturnSuccess;
 }
 if(ok)ok=zrb_activate(&runtime)==ZRB_OK;
 if(ok){ringClock={nullptr,now,idle};ok=zrb_set_ring_ready(&runtime)==ZRB_OK;queues[0][0]=queues[1][0]=ok;selectClient(0);}
 if(ok){__atomic_store_n(&gpdEpoch,b->epoch,__ATOMIC_RELEASE);
  __atomic_fetch_or(&gpdBits,(unsigned)GPD_BOOT_DRAW,__ATOMIC_RELEASE);
  __atomic_store_n(&backendPrepared,1,__ATOMIC_RELEASE);}
 IOLockUnlock(runtimeGate);return ok;
}
extern "C" uint64_t ziyi_gpu_runtime_l1_entry(void){return __atomic_load_n(&runtime.root_published,__ATOMIC_ACQUIRE)?runtime.pool_pa|3:0;}
extern "C" int ziyi_gpu_runtime_ready(void){return __atomic_load_n(&runtimeReady,__ATOMIC_ACQUIRE)!=0;}
extern "C" int ziyi_gpu_runtime_method(uint32_t selector,const void*in,size_t bytes,void*out,size_t*outBytes){
 return ziyi_gpu_runtime_method_for_client(0,selector,in,bytes,out,outBytes);
}
extern "C" int ziyi_gpu_runtime_method_for_client(unsigned client,uint32_t selector,const void*in,size_t bytes,void*out,size_t*outBytes){
 if(!runtimeGate)return kIOReturnNotReady;IOLockLock(runtimeGate);
 int q=selectClient(client)?method(selector,in,bytes,out,outBytes):kIOReturnBadArgument;
 if(runtime.d.poisoned)__atomic_store_n(&runtimeReady,0,__ATOMIC_RELEASE);
 IOLockUnlock(runtimeGate);return q;
}
extern "C" void*ziyi_gpu_runtime_memory_for_type(uint32_t token,size_t*bytes){
 return ziyi_gpu_runtime_memory_for_type_for_client(0,token,bytes);
}
extern "C" void*ziyi_gpu_runtime_memory_for_type_for_client(unsigned client,uint32_t token,size_t*bytes){
 if(!runtimeGate||!bytes)return nullptr;IOLockLock(runtimeGate);
 const zrb_allocation*a=selectClient(client)?zrb_memory_for_token(&runtime,token):nullptr;IOBufferMemoryDescriptor*d=nullptr;
 if(a&&nc(nullptr,a)){NativeAdrenoMemory*m=memory(a);d=m->descriptor();if(d){d->retain();*bytes=m->backingBytes();}}
 if(runtime.d.poisoned)__atomic_store_n(&runtimeReady,0,__ATOMIC_RELEASE);
 IOLockUnlock(runtimeGate);return d; /* Returned descriptor is retained for IOUserClient. */
}
extern "C" int ziyi_gpu_runtime_diagnostic(zrb_diagnostic*out){
 if(!out||!runtimeGate)return 0;IOLockLock(runtimeGate);*out=runtime.d;IOLockUnlock(runtimeGate);return 1;
}
extern "C" int ziyi_gpu_runtime_set_device_info(const zrb_device_facts*f){
 if(!f||!runtimeGate||!__atomic_load_n(&backendPrepared,__ATOMIC_ACQUIRE)||deviceFactsReady||f->chip_id!=0x06060201||!f->gmem_bytes||
    (f->gmem_bytes&4095)||f->gmem_bytes>0x1000000u||(f->gmem_base&4095)||!f->uche_trap_base||
    f->highest_bank_bit>16||f->ubwc_swizzle>7||f->macrotile_mode>1||f->ubwc_version>8){
  __atomic_store_n(&gpdFacts.error,1u,__ATOMIC_RELEASE);return 0;
 }
 IOLockLock(runtimeGate);const zrb_boot_view&b=runtime.boot;
 const uint64_t addresses[5]={0x3d03824,0x3d03828,0x3d23820,0x3d2d810,0x3d2b808};
 uint32_t actual[5]={},expected[5]={(uint32_t)f->uche_trap_base,(uint32_t)(f->uche_trap_base>>32),0x814,4,0x24};
 uint32_t reads=0,matches=0,error=0;
 if(zrb_guard(&runtime,1))error=2;
 else for(unsigned i=0;i<5;i++){
  if(!b.read32(b.cookie,addresses[i],&actual[i])){error=3;break;}
  reads|=1u<<i;if(actual[i]==expected[i])matches|=1u<<i;
 }
 if(!error&&matches!=31)error=4;
 for(unsigned i=0;i<5;i++){
  __atomic_store_n(&gpdFacts.actual[i],actual[i],__ATOMIC_RELAXED);
  __atomic_store_n(&gpdFacts.expected[i],expected[i],__ATOMIC_RELAXED);
 }
 __atomic_store_n(&gpdFacts.read_mask,reads,__ATOMIC_RELAXED);
 __atomic_store_n(&gpdFacts.match_mask,matches,__ATOMIC_RELAXED);
 __atomic_store_n(&gpdFacts.error,error,__ATOMIC_RELEASE);
 int ok=!error;
 if(ok){deviceFacts=*f;__atomic_store_n(&deviceFactsReady,true,__ATOMIC_RELEASE);
  __atomic_store_n(&runtimeReady,1u,__ATOMIC_RELEASE);}
 if(runtime.d.poisoned)__atomic_store_n(&runtimeReady,0u,__ATOMIC_RELEASE);
 IOLockUnlock(runtimeGate);
 IOLog("ZIYI GPU facts error=%u read=%02x match=%02x actual=%08x/%08x/%08x/%08x/%08x expected=%08x/%08x/%08x/%08x/%08x\n",
  error,reads,matches,actual[0],actual[1],actual[2],actual[3],actual[4],expected[0],expected[1],expected[2],expected[3],expected[4]);
 return ok;
}
extern "C" void ziyi_gpu_diag_boot(uint64_t epoch,uint32_t stage,uint32_t error){
 if(epoch){uint64_t zero=0;__atomic_compare_exchange_n(&gpdEpoch,&zero,epoch,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);}
 if(stage){uint64_t zero=0,value=((uint64_t)stage<<32)|error;__atomic_compare_exchange_n(&gpdBootFailure,&zero,value,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);}
}
extern "C" void ziyi_gpu_diag_publication(uint32_t stage,uint32_t error){
 __atomic_store_n(&gpdPublicationFailure,((uint64_t)stage<<32)|error,__ATOMIC_RELEASE);
}
extern "C" void ziyi_gpu_diag_published(void){
 __atomic_store_n(&gpdPublicationFailure,0ull,__ATOMIC_RELEASE);
 __atomic_fetch_or(&gpdBits,(unsigned)GPD_PUBLISHED,__ATOMIC_RELEASE);
}
extern "C" void ziyi_gpu_diag_mark_assets(void){__atomic_fetch_or(&gpdBits,(unsigned)GPD_ASSETS_VERIFIED,__ATOMIC_RELEASE);}
extern "C" void ziyi_gpu_diag_frame(uint32_t fps,uint32_t avg,uint32_t max,uint32_t queue){
 __atomic_store_n(&gpdFps,fps,__ATOMIC_RELAXED);__atomic_store_n(&gpdCopy,avg,__ATOMIC_RELAXED);
 __atomic_store_n(&gpdCopyMax,max,__ATOMIC_RELAXED);__atomic_store_n(&gpdQueueMax,queue,__ATOMIC_RELEASE);
}
extern "C" void ziyi_gpu_diag_facts(gpd_facts*out){
 if(!out)return;*out={};out->version=1;out->bytes=sizeof(*out);
 out->error=__atomic_load_n(&gpdFacts.error,__ATOMIC_ACQUIRE);
 out->read_mask=__atomic_load_n(&gpdFacts.read_mask,__ATOMIC_RELAXED);out->match_mask=__atomic_load_n(&gpdFacts.match_mask,__ATOMIC_RELAXED);
 for(unsigned i=0;i<5;i++){out->actual[i]=__atomic_load_n(&gpdFacts.actual[i],__ATOMIC_RELAXED);out->expected[i]=__atomic_load_n(&gpdFacts.expected[i],__ATOMIC_RELAXED);}
}
extern "C" void ziyi_gpu_diag_snapshot(gpd_status*out){
 if(!out)return;*out={};out->magic=GPD_MAGIC;out->version=GPD_VERSION;out->bytes=sizeof(*out);out->snapshot_ns=gpdNow();
 unsigned ready=__atomic_load_n(&runtimeReady,__ATOMIC_ACQUIRE),prepared=__atomic_load_n(&backendPrepared,__ATOMIC_ACQUIRE);
 bool facts=__atomic_load_n(&deviceFactsReady,__ATOMIC_ACQUIRE);unsigned bits=__atomic_load_n(&gpdBits,__ATOMIC_ACQUIRE);
 out->flags=(prepared?GPD_PREPARED:0)|(facts?GPD_FACTS:0)|(ready&&prepared&&facts?GPD_READY:0)|(bits&(GPD_BOOT_DRAW|GPD_ASSETS_VERIFIED));
 if((out->flags&GPD_READY)&&(bits&GPD_PUBLISHED))out->flags|=GPD_PUBLISHED;
 out->epoch=__atomic_load_n(&gpdEpoch,__ATOMIC_ACQUIRE);out->boot_failure=__atomic_load_n(&gpdBootFailure,__ATOMIC_ACQUIRE);
 out->publication_failure=__atomic_load_n(&gpdPublicationFailure,__ATOMIC_ACQUIRE);
 out->ui_submits=__atomic_load_n(&gpdSubmits[0],__ATOMIC_RELAXED);out->ui_completions=__atomic_load_n(&gpdCompletions[0],__ATOMIC_ACQUIRE);
 out->ui_last_completion_ns=__atomic_load_n(&gpdLastCompletion[0],__ATOMIC_ACQUIRE);
 out->buddy_submits=__atomic_load_n(&gpdSubmits[1],__ATOMIC_RELAXED);out->buddy_completions=__atomic_load_n(&gpdCompletions[1],__ATOMIC_ACQUIRE);
 out->buddy_last_completion_ns=__atomic_load_n(&gpdLastCompletion[1],__ATOMIC_ACQUIRE);
 out->fps_milli=__atomic_load_n(&gpdFps,__ATOMIC_RELAXED);out->copy_us_avg=__atomic_load_n(&gpdCopy,__ATOMIC_RELAXED);
 out->copy_us_max=__atomic_load_n(&gpdCopyMax,__ATOMIC_RELAXED);out->queue_us_max=__atomic_load_n(&gpdQueueMax,__ATOMIC_ACQUIRE);
 out->facts_error=__atomic_load_n(&gpdFacts.error,__ATOMIC_ACQUIRE);
 out->facts_mask=(__atomic_load_n(&gpdFacts.read_mask,__ATOMIC_RELAXED)<<16)|__atomic_load_n(&gpdFacts.match_mask,__ATOMIC_RELAXED);
}
