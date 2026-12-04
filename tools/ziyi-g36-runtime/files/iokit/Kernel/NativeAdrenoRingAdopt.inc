/* SPDX-License-Identifier: MIT */
/* A662-only adoption of the real boot queue. Never programs hardware. */
namespace {
bool adoptionOverlap(const void *a,size_t an,const void *b,size_t bn)
{
    const uintptr_t x=reinterpret_cast<uintptr_t>(a),y=reinterpret_cast<uintptr_t>(b);
    return an>UINTPTR_MAX-x || bn>UINTPTR_MAX-y || (x<y+bn && y<x+an);
}

NativeAdrenoRingAdoptError adoptionSample(const NativeAdrenoRingIo &io,
    const NativeAdrenoRingCache &cache,const NativeAdrenoRingAdoption &lease,
    size_t ring_bytes,uint64_t ring_iova,volatile uint32_t *fence,
    size_t fence_bytes,uint64_t fence_iova,bool require_idle,bool initial,
    uint32_t maximum_issued,NativeAdrenoRingAdoptSnapshot &out)
{
    const uint32_t registers[NativeAdrenoAdoptRegisterCount]={
        RingBase,RingBase+1,RingControl,RingRptrAddress,RingRptrAddress+1,
        RingRptr,RingWptr,0x210,0x201,0x821,0x824
    };
    if(lease.qualified(lease.cookie,lease.epoch))return NativeAdrenoAdoptOwner;
    for(unsigned i=0;i<NativeAdrenoAdoptRegisterCount;++i) {
        if(lease.qualified(lease.cookie,lease.epoch))return NativeAdrenoAdoptOwner;
        if(io.read32(io.cookie,registers[i],&out.registers[i]))return NativeAdrenoAdoptRead;
        out.read_mask|=1u<<i;
    }
    if(lease.qualified(lease.cookie,lease.epoch))return NativeAdrenoAdoptOwner;
    if(io.readGpuBusy(io.cookie,&out.busy))return NativeAdrenoAdoptRead;
    const uint64_t base=uint64_t(out.registers[0])|(uint64_t(out.registers[1])<<32);
    const uint64_t rptr_address=uint64_t(out.registers[3])|(uint64_t(out.registers[4])<<32);
    const uint32_t control=(ilog2(ring_bytes/8)&0x3f)|(ilog2(RingBlockBytes/8)<<8);
    if(base!=ring_iova || out.registers[2]!=control ||
        rptr_address!=fence_iova+lease.rptr_shadow_offset ||
        out.registers[5]>=ring_bytes/4 || out.registers[6]!=lease.expected_wptr)
        return NativeAdrenoAdoptBinding;
    /* These are the existing G34/G35 native fault and active predicates.
     * The board lease additionally validates its actual SMMU fault state. */
    if(out.registers[9] || out.registers[10] || (out.registers[8]&0x13000282u))
        return NativeAdrenoAdoptFault;
    if(require_idle && (out.registers[5]!=lease.expected_wptr ||
        (out.registers[7]&(1u<<23)) || (out.busy&(1u<<23))))
        return NativeAdrenoAdoptActive;
    if(cache.acquire(cache.cookie,fence,fence_bytes) || io.barrier(io.cookie))
        return NativeAdrenoAdoptCache;
    if(lease.qualified(lease.cookie,lease.epoch))return NativeAdrenoAdoptOwner;
    out.rptr_shadow=fence[lease.rptr_shadow_offset/4];
    out.timestamp=fence[lease.timestamp_offset/4];
    if(out.rptr_shadow>=ring_bytes/4)return NativeAdrenoAdoptBinding;
    if((initial && out.timestamp) || (!initial && out.timestamp>maximum_issued))
        return NativeAdrenoAdoptTimestamp;
    if(lease.qualified(lease.cookie,lease.epoch))return NativeAdrenoAdoptOwner;
    return NativeAdrenoAdoptOK;
}

IOReturn adoptionStatus(NativeAdrenoRingAdoptError error)
{
    if(error==NativeAdrenoAdoptOK)return kIOReturnSuccess;
    if(error==NativeAdrenoAdoptArgument)return kIOReturnBadArgument;
    if(error==NativeAdrenoAdoptActive)return kIOReturnBusy;
    if(error==NativeAdrenoAdoptOwner || error==NativeAdrenoAdoptBinding ||
        error==NativeAdrenoAdoptTimestamp)return kIOReturnNotReady;
    return kIOReturnIOError;
}
}

IOReturn NativeAdrenoRing::adopt(const NativeAdrenoRingIo *io,const NativeAdrenoRingCache *cache,
    void *ring,size_t ring_bytes,uint64_t ring_iova,void *fence,size_t fence_bytes,uint64_t fence_iova,
    const NativeAdrenoRingAdoption *lease,NativeAdrenoRingAdoptReceipt *receipt)
{
    if(attached_ || poisoned_ || ring_ || fence_)return kIOReturnBusy;
    /* Do not let an output receipt overwrite retained GPU storage or inputs. */
    if(!receipt || (reinterpret_cast<uintptr_t>(receipt)&(alignof(NativeAdrenoRingAdoptReceipt)-1)) ||
        adoptionOverlap(receipt,sizeof(*receipt),this,sizeof(*this)) ||
        adoptionOverlap(receipt,sizeof(*receipt),ring,ring_bytes) ||
        adoptionOverlap(receipt,sizeof(*receipt),fence,fence_bytes) ||
        adoptionOverlap(receipt,sizeof(*receipt),lease,lease?sizeof(*lease):0) ||
        adoptionOverlap(receipt,sizeof(*receipt),io,io?sizeof(*io):0) ||
        adoptionOverlap(receipt,sizeof(*receipt),cache,cache?sizeof(*cache):0))return kIOReturnBadArgument;
    const void *inputs[]={this,io,cache,lease};
    const size_t sizes[]={sizeof(*this),io?sizeof(*io):0,cache?sizeof(*cache):0,lease?sizeof(*lease):0};
    for(unsigned i=0;i<4;++i) {
        if(adoptionOverlap(ring,ring_bytes,inputs[i],sizes[i]) ||
            adoptionOverlap(fence,fence_bytes,inputs[i],sizes[i]))return kIOReturnBadArgument;
    }
    *receipt={};receipt->stage=1;
    if(!io || !cache || !lease || !io->write32 || !io->read32 || !io->barrier ||
        !io->writeWptr || !io->readGpuBusy || !cache->publish || !cache->acquire ||
        !lease->qualified || !lease->epoch || lease->chip_id!=0x06060201u ||
        !ring || !fence || ring_bytes!=16384 || fence_bytes!=16384 ||
        ((reinterpret_cast<uintptr_t>(ring)|reinterpret_cast<uintptr_t>(fence))&16383) ||
        !ring_iova || !fence_iova || (ring_iova&16383) || (fence_iova&16383) ||
        ring_iova>((1ull<<36)-ring_bytes) || fence_iova>((1ull<<36)-fence_bytes) ||
        adoptionOverlap(ring,ring_bytes,fence,fence_bytes) ||
        (ring_iova<fence_iova+fence_bytes && fence_iova<ring_iova+ring_bytes) ||
        lease->expected_wptr>=ring_bytes/4 ||
        (lease->rptr_shadow_offset&7) || lease->rptr_shadow_offset>fence_bytes-4 ||
        (lease->timestamp_offset&3) || lease->timestamp_offset>fence_bytes-4 ||
        lease->timestamp_offset==lease->rptr_shadow_offset) {
        receipt->error=NativeAdrenoAdoptArgument;return kIOReturnBadArgument;
    }
    /* Freeze the caller's values before invoking callbacks. The resulting
     * binding is independent of later mutations of those input structs. */
    const NativeAdrenoRingIo acceptedIo=*io;
    const NativeAdrenoRingCache acceptedCache=*cache;
    const NativeAdrenoRingAdoption acceptedLease=*lease;
    receipt->stage=2;
    NativeAdrenoRingAdoptError error=adoptionSample(acceptedIo,acceptedCache,acceptedLease,ring_bytes,ring_iova,
        static_cast<volatile uint32_t *>(fence),fence_bytes,fence_iova,true,true,0,receipt->before);
    if(error) {receipt->error=error;return adoptionStatus(error);}
    receipt->stage=3;
    error=adoptionSample(acceptedIo,acceptedCache,acceptedLease,ring_bytes,ring_iova,
        static_cast<volatile uint32_t *>(fence),fence_bytes,fence_iova,true,true,0,receipt->after);
    if(error) {receipt->error=error;return adoptionStatus(error);}
    /* Only CPU metadata changes after both independent fresh observations.
     * No ring/fence byte is cleared and no register is programmed. */
    io_=acceptedIo;cache_=acceptedCache;adoption_=acceptedLease;generation_=NativeAdrenoA662;
    ring_=static_cast<volatile uint32_t *>(ring);fence_=static_cast<volatile uint32_t *>(fence);
    ring_bytes_=ring_bytes;fence_bytes_=fence_bytes;ring_iova_=ring_iova;fence_iova_=fence_iova;
    timestamp_offset_=acceptedLease.timestamp_offset;next_=acceptedLease.expected_wptr;
    rptr_shadow_=receipt->after.registers[5];seqno_=completed_=submissions_=0;
    bootstrap_pending_=false;reset_pending_=false;
    for(unsigned i=0;i<16;++i) {
        profileWindows_[i]=profileFences_[i]=profileIssueTicks_[i]=0;
        profileIssueValid_[i]=false;
    }
    adopted_=true;attached_=true;
    receipt->stage=4;return kIOReturnSuccess;
}

IOReturn NativeAdrenoRing::checkAdopted(bool complete_bindings)
{
    if(!adopted_)return kIOReturnSuccess;
    if(!adoption_.qualified || adoption_.qualified(adoption_.cookie,adoption_.epoch))return poison();
    if(complete_bindings) {
        NativeAdrenoRingAdoption current=adoption_;current.expected_wptr=next_;
        NativeAdrenoRingAdoptSnapshot snapshot{};
        if(adoptionSample(io_,cache_,current,ring_bytes_,ring_iova_,fence_,fence_bytes_,
            fence_iova_,false,false,seqno_,snapshot)!=NativeAdrenoAdoptOK)return poison();
    }
    return kIOReturnSuccess;
}
