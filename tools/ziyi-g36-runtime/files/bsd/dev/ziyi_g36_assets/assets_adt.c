/* SPDX-License-Identifier: MIT */
#include "assets_adt.h"
#include "sha256.h"
#include <sys/systm.h>
#include <pexpert/pexpert.h>
#include <pexpert/device_tree.h>
#include <arm/machine_routines.h>
#include <mach/vm_param.h>
#include <sys/errno.h>
#include <sys/proc_internal.h>
#include <sys/vnode.h>
#include <sys/mount.h>
extern uint64_t kvtophys(vm_offset_t);
static int adt_fail(struct g36_asset_adt_receipt*r,unsigned error){r->error=error;return(int)error;}
static int assets_register_adt_impl(const struct g36_asset_boot_request*policy,struct g36_asset_adt_receipt*r){
 if(!policy||!r||!policy->authorize||!policy->publish)return G36_ASSET_ADT_ARGUMENT;
 bzero(r,sizeof(*r));r->stage=1;
 DTEntry map=NULL,chosen=NULL;const void*range=NULL,*length=NULL,*sha=NULL;unsigned n=0;
 if(SecureDTLookupEntry(NULL,"/chosen/memory-map",&map)!=kSuccess||SecureDTLookupEntry(NULL,"/chosen",&chosen)!=kSuccess)return adt_fail(r,G36_ASSET_ADT_MISSING);
 if(SecureDTGetProperty(map,"ZiyiGPUAssets",&range,&n)!=kSuccess)return adt_fail(r,G36_ASSET_ADT_MISSING);
 if(!range||n!=16)return adt_fail(r,G36_ASSET_ADT_SIZE);uint64_t pair[2];memcpy(pair,range,16);r->physical=pair[0];r->span=pair[1];
 if(SecureDTGetProperty(chosen,"ZiyiGPUAssetsBytes",&length,&n)!=kSuccess)return adt_fail(r,G36_ASSET_ADT_MISSING);
 if(!length||n!=8)return adt_fail(r,G36_ASSET_ADT_SIZE);memcpy(&r->bytes,length,8);
 if(SecureDTGetProperty(chosen,"ZiyiGPUAssetsSHA256",&sha,&n)!=kSuccess)return adt_fail(r,G36_ASSET_ADT_MISSING);
 if(!sha||n!=32)return adt_fail(r,G36_ASSET_ADT_SIZE);memcpy(r->expected_sha,sha,32);r->stage=2;
 /* The board policy pins the capsule independently of the ADT copy. */
 if(memcmp(policy->capsule_sha,r->expected_sha,32))return adt_fail(r,G36_ASSET_ADT_HASH);
 const boot_args*args=(const boot_args*)PE_state.bootArgs;if(!args||PAGE_SIZE!=16384)return adt_fail(r,G36_ASSET_ADT_BOUNDS);
 r->phys_base=args->physBase;r->mem_size=args->memSize;r->top_of_kernel_data=args->topOfKernelData;
 if(!r->physical||(r->physical&16383)||(r->span&16383)||!r->span||r->span>G36_ASSET_MAX_BYTES||
    r->bytes<G36_ASSET_HEADER_BYTES||r->bytes>r->span||r->span!=((r->bytes+16383)&~16383ull)||
    r->mem_size!=0x80000000ull||r->phys_base>UINT64_MAX-r->mem_size||r->physical<r->phys_base||
    r->span>r->mem_size||r->physical-r->phys_base>r->mem_size-r->span||
    r->top_of_kernel_data<r->phys_base||r->top_of_kernel_data>r->phys_base+r->mem_size||
    r->physical+r->span>r->top_of_kernel_data)return adt_fail(r,G36_ASSET_ADT_BOUNDS);
 vm_offset_t va=ml_static_ptovirt((vm_offset_t)r->physical);
 if(!va||(uint64_t)va>UINT64_MAX-r->span)return adt_fail(r,G36_ASSET_ADT_MAPPING);
 for(uint64_t off=0;off<r->span;off+=16384){if(kvtophys(va+(vm_offset_t)off)!=r->physical+off)return adt_fail(r,G36_ASSET_ADT_MAPPING);r->mapped_pages++;}
 if(kvtophys(va+(vm_offset_t)r->span-1)!=r->physical+r->span-1)return adt_fail(r,G36_ASSET_ADT_MAPPING);r->stage=3;
 const uint8_t*blob=(const uint8_t*)va;
 for(uint64_t off=r->bytes;off<r->span;off++)if(blob[off])return adt_fail(r,G36_ASSET_ADT_BOUNDS);
 g36_sha256(blob,(size_t)r->bytes,r->observed_sha);if(memcmp(r->observed_sha,r->expected_sha,32))return adt_fail(r,G36_ASSET_ADT_HASH);r->stage=4;
 struct g36_asset_boot_request request=*policy;request.blob=blob;request.bytes=(size_t)r->bytes;memcpy(request.capsule_sha,r->expected_sha,32);
 if(ziyi_gpu_assets_register(&request))return adt_fail(r,G36_ASSET_ADT_REGISTER);r->stage=5;return 0;
}


/* Always report the ADT receiver terminal result, including pre-VFS refusal.
 * This is diagnostic output only; the implementation and all guards remain. */
int ziyi_gpu_assets_register_adt(const struct g36_asset_boot_request*policy,struct g36_asset_adt_receipt*r){
 printf("ZIYI G36 assets ADT enter\n");
 int error=assets_register_adt_impl(policy,r);
 printf("ZIYI G36 assets ADT return stage=%u error=%d adt_error=%u\n",
  (policy&&r&&policy->authorize&&policy->publish)?r->stage:0,error,
  (policy&&r&&policy->authorize&&policy->publish)?r->error:0);
 return error;
}

extern int ziyi_gpu_runtime_ready(void);
extern int ziyi_gpu_runtime_publish_with_bundle(const char*);
extern void ziyi_gpu_runtime_print_publication_diagnostic(void);
extern int ziyi_gpu_diag_app(const char*,const uint8_t[32],const uint8_t[32]);
static struct g36_asset_delivery_policy delivery_policy;
static struct g36_asset_adt_receipt delivery_adt;
static unsigned delivery_started;
static int delivery_authorize(void*cookie){
 /* Installation approval is bound to boot phase/root/capsule, independently
  * of GPU readiness. Accelerator publication keeps its own strict gate. */
 if(cookie!=&delivery_policy||!delivery_policy.approve)return EPERM;
 return delivery_policy.approve(delivery_policy.cookie,&delivery_policy);
}
static int delivery_publish(void*cookie,const struct g36_asset_receipt*r){
 if(delivery_authorize(cookie)||!r||r->error||
    !((r->state==G36_ASSET_READY&&(r->created==r->count||(r->count>2&&r->created==r->count-2))&&!r->removed)||
      (r->state==G36_ASSET_REUSED&&!r->created&&!r->removed))||
    r->verified!=r->count||!r->count||
    memcmp(r->asset_id,delivery_policy.asset_id,32)||
    memcmp(r->capsule_sha,delivery_policy.capsule_sha,32))return EPERM;
 /* Runtime independently checks NativeAdrenoMetal-g36- followed by exactly
  * eight lower-case hex characters before registering its real service. */
 struct g36_asset_view view;
 if(g36_assets_validate((const void*)ml_static_ptovirt((vm_offset_t)delivery_adt.physical),
    (size_t)delivery_adt.bytes,delivery_policy.capsule_sha,&view))return EINVAL;
 /* Bind complete installed-set cardinality to the independently validated capsule. */
 if(r->count!=view.count)return EPERM;
 char app[128]="/Applications/",binary_path[160],info_path[160];strlcat(app,r->app_basename,sizeof(app));
 snprintf(binary_path,sizeof(binary_path),"%s/GPUBuddy",app);snprintf(info_path,sizeof(info_path),"%s/Info.plist",app);
 uint8_t binary[32]={0},info[32]={0};unsigned found=0;
 for(unsigned i=0;i<view.count;i++){
  struct g36_asset_entry e;if(g36_assets_entry(&view,i,&e))return EINVAL;
  if(r->state==G36_ASSET_READY&&r->created!=r->count){
   const struct g36_asset_ledger*j=&r->journal[i];
   int shared=e.kind==G36_ASSET_FILE&&(!strcmp(e.path,G36_REGISTRAR_PATH)||!strcmp(e.path,G36_REGISTRATION_JOB_PATH));
   if(!j->snapshot_valid||!j->fileid||j->removed||j->created!=(unsigned)!shared||
      j->mode!=e.mode||j->observed_bytes!=e.bytes||memcmp(j->observed_sha,e.sha,32))return EPERM;
  }
  if(e.kind!=G36_ASSET_FILE)continue;
  if(!strcmp(e.path,binary_path)){memcpy(binary,e.sha,32);found|=1;}
  if(!strcmp(e.path,info_path)){memcpy(info,e.sha,32);found|=2;}
 }
 if(found!=3||!ziyi_gpu_diag_app(app,binary,info))return EIO;
 /* Not-ready is a GPU diagnostic, not an app installation failure. The real
  * publisher still refuses and records its reason without fabricating a device. */
 int ready=ziyi_gpu_runtime_ready();int published=ziyi_gpu_runtime_publish_with_bundle(r->plugin_name);
 return !ready||published?0:EIO;
}
const struct g36_asset_adt_receipt*ziyi_gpu_assets_adt_receipt(void){return &delivery_adt;}
int ziyi_gpu_assets_deliver_before_init(const struct g36_asset_delivery_policy*p){
 if(!p||!p->approve)return EINVAL;
 unsigned enabled=0;if(!PE_parse_boot_argn("ziyi_assets",&enabled,sizeof(enabled))||enabled!=1)return ENOENT;
 uint8_t capsule=0,id=0,rollback=0;for(unsigned i=0;i<32;i++){
  capsule|=p->capsule_sha[i];id|=p->asset_id[i];rollback|=p->rollback_evidence_sha[i];
 }if(!capsule||!id||!rollback)return EINVAL;
 unsigned expected=0;if(!__atomic_compare_exchange_n(&delivery_started,&expected,1,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return EALREADY;
 delivery_policy=*p;int error=delivery_authorize(&delivery_policy);if(error)return error;
 struct g36_asset_boot_request request={0};request.cookie=&delivery_policy;
 request.authorize=delivery_authorize;request.publish=delivery_publish;
 memcpy(request.capsule_sha,p->capsule_sha,32);memcpy(request.rollback_evidence_sha,p->rollback_evidence_sha,32);
 error=ziyi_gpu_assets_register_adt(&request,&delivery_adt);if(error)return error;
 return ziyi_gpu_assets_before_init();
}
static int board_approve(void*cookie,const struct g36_asset_delivery_policy*p){
 if(cookie!=&delivery_adt||p!=&delivery_policy||!current_proc()||
    current_proc()!=initproc||proc_pid(current_proc())!=1)return EPERM;
 unsigned preuser=0,assets=0;
 if(!PE_parse_boot_argn("ziyi_gpu_preuser",&preuser,sizeof(preuser))||preuser!=2||
    !PE_parse_boot_argn("ziyi_assets",&assets,sizeof(assets))||assets!=1)return EPERM;
 if(!ziyi_gpu_assets_current_root_valid())return EROFS;
 /* This fixed board policy authorizes exclusively new versioned paths.
  * The qualified image packer binds the rollback-contract SHA to independently
  * verified G21/G34 seals. It is not a backup of current userdata and cannot
  * authorize replacement. Full capsule/mapping checks precede any VFS call. */
 uint8_t rollback=0;for(unsigned i=0;i<32;i++)rollback|=p->rollback_evidence_sha[i];
 return rollback?0:EPERM;
}
/* Labels identify the terminal gate; errors retain their original errno. */
static int assets_board_return(const char*stage,int error){
 printf("ZIYI G36 assets board return stage=%s error=%d\n",stage,error);
 return error;
}
int ziyi_gpu_assets_board_before_init(void){
 printf("ZIYI G36 assets board enter runtime_ready=%u\n",ziyi_gpu_runtime_ready()!=0);
 unsigned expected=0;if(!__atomic_compare_exchange_n(&delivery_started,&expected,1,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return assets_board_return("once",EALREADY);
 DTEntry chosen=NULL;const void*sha=NULL;unsigned n=0;
 if(SecureDTLookupEntry(NULL,"/chosen",&chosen)!=kSuccess)return assets_board_return("chosen",ENOENT);
 if(SecureDTGetProperty(chosen,"ZiyiGPUAssetsSHA256",&sha,&n)!=kSuccess||!sha||n!=32)return assets_board_return("capsule-property",EINVAL);
 memcpy(delivery_policy.capsule_sha,sha,32);
 if(SecureDTGetProperty(chosen,"ZiyiGPURollbackSHA256",&sha,&n)!=kSuccess||!sha||n!=32)return assets_board_return("rollback-property",EINVAL);
 memcpy(delivery_policy.rollback_evidence_sha,sha,32);
 delivery_policy.cookie=&delivery_adt;delivery_policy.approve=board_approve;
 int error=delivery_authorize(&delivery_policy);if(error)return assets_board_return("authorize",error);
 struct g36_asset_boot_request request={0};request.cookie=&delivery_policy;
 request.authorize=delivery_authorize;request.publish=delivery_publish;
 memcpy(request.capsule_sha,delivery_policy.capsule_sha,32);
 memcpy(request.rollback_evidence_sha,delivery_policy.rollback_evidence_sha,32);
 error=ziyi_gpu_assets_register_adt(&request,&delivery_adt);if(error)return assets_board_return("adt-register",error);
 memcpy(delivery_adt.rollback_evidence_sha,delivery_policy.rollback_evidence_sha,32);
 struct g36_asset_view view;
 error=g36_assets_validate((const void*)ml_static_ptovirt((vm_offset_t)delivery_adt.physical),
  (size_t)delivery_adt.bytes,delivery_policy.capsule_sha,&view);if(error)return assets_board_return("capsule-validate",error);
 if(view.flags!=G36_ASSET_DIAGNOSTIC_MARKER)return assets_board_return("marker-policy",EPERM);
 memcpy(delivery_policy.asset_id,view.asset_id,32);
 error=ziyi_gpu_assets_before_init();ziyi_gpu_runtime_print_publication_diagnostic();return assets_board_return("vfs-publish",error);
}
