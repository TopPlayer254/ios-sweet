/* SPDX-License-Identifier: MIT
 * Journaled VFS only. No raw UFS/HFS write, flash, overwrite or configuration
 * patch. Snapshot-invalid partial files remain retained for manual recovery. */
#include "assets_vfs.h"
#include "sha256.h"
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/errno.h>
#include <sys/fcntl.h>
#include <sys/mount.h>
#include <sys/vnode.h>
#include <sys/vnode_internal.h>
#include <sys/vnode_if.h>
#include <sys/namei.h>
#include <sys/uio.h>
#include <pexpert/pexpert.h>

static struct g36_asset_boot_request av_request;
static struct g36_asset_receipt av_receipt;
static unsigned av_registered,av_running;
static uint8_t av_read_buffer[16384];
struct av_context {vfs_context_t context;vnode_t root;mount_t mount;};
extern char rootdevice[]; /* Defined by original bsd/kern/bsd_init.c. */
static int av_mount_valid(mount_t root){
 if(!root||rootdev==NODEV||strcmp(rootdevice,"ufsroot0")||
    !(vfs_flags(root)&MNT_ROOTFS)||vfs_isrdonly(root))return 0;
 struct vfsstatfs*s=vfs_statfs(root);
 /* Original XNU vfs_mountroot allocates this literal before init exec.
  * The BSD device name is independent; no mount(8) has changed it yet. */
 if(!s||strcmp(s->f_fstypename,"hfs")||strcmp(s->f_mntonname,"/")||
    strcmp(s->f_mntfromname,"root_device"))return 0;
 vnode_t device=vfs_devvp(root);if(!device)return 0;
 int valid=vnode_isblk(device)&&vnode_specrdev(device)==rootdev;
 vnode_put(device);return valid;
}
static int av_root(vnode_t vp,mount_t root){
 return vp&&vnode_mount(vp)==root&&av_mount_valid(root);
}
int ziyi_gpu_assets_current_root_valid(void){
 vnode_t root=vfs_rootvnode();if(!root)return 0;
 int valid=av_root(root,vnode_mount(root));vnode_put(root);return valid;
}
static int av_attrs(vnode_t vp,struct vnode_attr*a,vfs_context_t ctx){
 VATTR_INIT(a);VATTR_WANTED(a,va_uid);VATTR_WANTED(a,va_gid);VATTR_WANTED(a,va_mode);
 VATTR_WANTED(a,va_data_size);VATTR_WANTED(a,va_nlink);VATTR_WANTED(a,va_fileid);
 VATTR_WANTED(a,va_modify_time);VATTR_WANTED(a,va_change_time);
 int error=vnode_getattr(vp,a,ctx);if(error)return error;
 return (a->va_supported&a->va_active)==a->va_active?0:ENOTSUP;
}
static int av_same(const struct vnode_attr*a,const struct vnode_attr*b){
 return a->va_fileid==b->va_fileid&&a->va_data_size==b->va_data_size&&a->va_uid==b->va_uid&&a->va_gid==b->va_gid&&a->va_mode==b->va_mode&&a->va_nlink==b->va_nlink&&
 a->va_modify_time.tv_sec==b->va_modify_time.tv_sec&&a->va_modify_time.tv_nsec==b->va_modify_time.tv_nsec&&
 a->va_change_time.tv_sec==b->va_change_time.tv_sec&&a->va_change_time.tv_nsec==b->va_change_time.tv_nsec;
}
static int av_authorize(void*cookie,const struct g36_asset_view*v){
 struct av_context*c=cookie;(void)v;vnode_t current=vfs_rootvnode();int valid=current==c->root&&av_root(current,c->mount)&&!vfs_isrdonly(c->mount);
 if(current)vnode_put(current);if(!valid)return EROFS;
 return av_request.authorize?av_request.authorize(av_request.cookie):EPERM;
}
static int av_parent(struct av_context*c,const char*path,vnode_t*out){
 char parent[256];size_t n=strlen(path);if(n>=sizeof(parent))return EINVAL;memcpy(parent,path,n+1);char*slash=strrchr(parent,'/');if(!slash||slash==parent)return EINVAL;*slash=0;
 int error=vnode_open(parent,FREAD|O_DIRECTORY|O_NOFOLLOW_ANY,0,0,out,c->context);if(error)return error;
 struct vnode_attr a;error=av_attrs(*out,&a,c->context);
 if(!error&&(!av_root(*out,c->mount)||!vnode_isdir(*out)||a.va_uid||(a.va_mode&0022)))error=EPERM;
 if(error){vnode_close(*out,FREAD,c->context);*out=NULLVP;}return error;
}
static int av_absent(void*cookie,const struct g36_asset_entry*e){
 struct av_context*c=cookie;vnode_t vp=NULLVP;int error=vnode_open(e->path,FREAD|O_NOFOLLOW_ANY,0,0,&vp,c->context);
 if(!error){int closed=vnode_close(vp,FREAD,c->context);return closed?closed:EEXIST;}
 if(error!=ENOENT)printf("ZIYI G36 absent lookup errno%d path%s\n",error,e->path);return error==ENOENT?0:error;
}
static int av_snapshot(struct av_context*c,vnode_t vp,const struct g36_asset_entry*e,struct g36_asset_ledger*j){
 struct vnode_attr before,after;int error=av_attrs(vp,&before,c->context);if(error)return error;
 if(!av_root(vp,c->mount)||before.va_uid||before.va_gid||(before.va_mode&07777)!=e->mode||!before.va_fileid||
    (j->fileid&&j->fileid!=before.va_fileid))return EPERM;
 j->fileid=before.va_fileid;j->mode=e->mode;
 if(e->kind==G36_ASSET_DIR){
  if(!vnode_isdir(vp))return ENOTDIR;j->observed_bytes=0;bzero(j->observed_sha,32);j->snapshot_valid=1;return 0;
 }
 if(!vnode_isreg(vp)||before.va_nlink!=1||before.va_data_size<0||(uint64_t)before.va_data_size>64u*1024u*1024u)return EPERM;
 struct g36_sha digest;g36_sha_init(&digest);uint64_t off=0,total=(uint64_t)before.va_data_size;
 while(off<total){
  size_t part=total-off;if(part>sizeof(av_read_buffer))part=sizeof(av_read_buffer);int residual=(int)part;
  error=vn_rdwr(UIO_READ,vp,(caddr_t)av_read_buffer,(int)part,(off_t)off,UIO_SYSSPACE,0,vfs_context_ucred(c->context),&residual,vfs_context_proc(c->context));
  if(error||residual){bzero(&digest,sizeof(digest));return error?error:EIO;}
  g36_sha_update(&digest,av_read_buffer,part);off+=part;
 }
 uint8_t hash[32];g36_sha_final(&digest,hash);error=av_attrs(vp,&after,c->context);if(error)return error;if(!av_same(&before,&after))return EBUSY;
 memcpy(j->observed_sha,hash,32);j->observed_bytes=total;j->snapshot_valid=1;return 0;
}
/* The pinned installed HFS image has /Applications CNID23 owned501:501,
 * mode0755. Only the new app root named by the validated capsule may use
 * that parent. New inodes still require uid0/gid0/mode/fileid/hash snapshots.
 * Existing directories, permissions and contents are never changed. */
static int av_newdir_parent_owner(const struct g36_asset_entry*e,const struct vnode_attr*a){
 if(!e||!a||(a->va_mode&0022))return 0;
 if(!a->va_uid)return 1;
 if(e->kind!=G36_ASSET_DIR||a->va_uid!=501||a->va_gid!=501||
    (a->va_mode&07777)!=0755||a->va_fileid!=23)return 0;
 char expected[96]="/Applications/GPUBuddy-g36-";const char hex[]="0123456789abcdef";
 size_t at=strlen(expected);
 for(unsigned i=0;i<4;i++){expected[at++]=hex[av_receipt.asset_id[i]>>4];expected[at++]=hex[av_receipt.asset_id[i]&15];}
 memcpy(expected+at,".app",5);
 return !strcmp(e->path,expected);
}
static int av_newdir(struct av_context*c,const struct g36_asset_entry*e,struct g36_asset_ledger*j){
 struct nameidata nd;struct vnode_attr va;vnode_t vp=NULLVP,dvp=NULLVP;int error;
 NDINIT(&nd,CREATE,OP_MKDIR,LOCKPARENT|NOCROSSMOUNT,UIO_SYSSPACE,(user_addr_t)e->path,c->context);
 nd.ni_cnd.cn_flags|=WILLBEDIR;nd.ni_flag=NAMEI_COMPOUNDMKDIR|NAMEI_NOFOLLOW_ANY;
 error=namei(&nd);if(error)return error;vp=nd.ni_vp;dvp=nd.ni_dvp;
 if(vp){error=EEXIST;goto done;}
 struct vnode_attr parent;error=av_attrs(dvp,&parent,c->context);if(error)goto done;
 if(!av_root(dvp,c->mount)||!vnode_isdir(dvp)||!av_newdir_parent_owner(e,&parent)){
  printf("ZIYI G36 mkdir parent refused uid%u gid%u mode%o cnid%llu\n",parent.va_uid,parent.va_gid,parent.va_mode,(unsigned long long)parent.va_fileid);
  error=EPERM;goto done;
 }
 VATTR_INIT(&va);VATTR_SET(&va,va_type,VDIR);VATTR_SET(&va,va_mode,e->mode);VATTR_SET(&va,va_uid,0);VATTR_SET(&va,va_gid,0);
 error=vn_authorize_mkdir(dvp,&nd.ni_cnd,&va,c->context,NULL);
 if(error){printf("ZIYI G36 mkdir authorize errno%d uid%u gid%u mode%o cnid%llu\n",error,parent.va_uid,parent.va_gid,parent.va_mode,(unsigned long long)parent.va_fileid);goto done;}
 error=vn_create(dvp,&vp,&nd,&va,0,0,NULL,c->context);if(error){printf("ZIYI G36 mkdir create errno%d\n",error);goto done;}j->created=1;
 error=av_snapshot(c,vp,e,j);if(error)goto done;
 error=VNOP_FSYNC(vp,MNT_WAIT,c->context);if(!error)error=VNOP_FSYNC(dvp,MNT_WAIT,c->context);
done:
 nameidone(&nd);if(vp)vnode_put(vp);if(dvp)vnode_put(dvp);return error;
}
static int av_create(void*cookie,const struct g36_asset_entry*e,struct g36_asset_ledger*j){
 struct av_context*c=cookie;if(e->kind==G36_ASSET_DIR)return av_newdir(c,e,j);
 vnode_t parent=NULLVP,file=NULLVP;int error=av_parent(c,e->path,&parent);if(error)return error;
 int flags=FREAD|FWRITE;error=vnode_open(e->path,flags|O_CREAT|O_EXCL|O_NOFOLLOW_ANY,(int)e->mode,0,&file,c->context);
 if(error)goto done;j->created=1;
 struct vnode_attr fresh;error=av_attrs(file,&fresh,c->context);if(error)goto close_file;
 if(!av_root(file,c->mount)||!vnode_isreg(file)||fresh.va_uid||fresh.va_gid||(fresh.va_mode&07777)!=e->mode||fresh.va_nlink!=1||fresh.va_data_size||!fresh.va_fileid){error=EPERM;goto close_file;}
 j->fileid=fresh.va_fileid;j->mode=e->mode;
 if(e->bytes){
  int residual=(int)e->bytes;error=vn_rdwr(UIO_WRITE,file,(caddr_t)e->data,(int)e->bytes,0,UIO_SYSSPACE,IO_SYNC,
   vfs_context_ucred(c->context),&residual,vfs_context_proc(c->context));if(!error&&residual)error=EIO;
 }
 if(!error)error=VNOP_FSYNC(file,MNT_WAIT,c->context);
 if(!error)error=VNOP_FSYNC(parent,MNT_WAIT,c->context);
close_file:
 {int close_error=vnode_close(file,flags,c->context);file=NULLVP;if(!error)error=close_error;}
 /* Snapshot even a failed partial write when possible. Rollback may delete
  * only this recorded CNID and these exact observed bytes, never guesses. */
 {int opened=vnode_open(e->path,FREAD|O_NOFOLLOW_ANY,0,0,&file,c->context);
  if(!opened){int snap=av_snapshot(c,file,e,j);if(!error)error=snap;int closed=vnode_close(file,FREAD,c->context);file=NULLVP;if(!error)error=closed;}
  else if(!error)error=opened;}
 if(!error&&(j->observed_bytes!=e->bytes||memcmp(j->observed_sha,e->sha,32)))error=EIO;
done:
 if(file)vnode_close(file,flags,c->context);if(parent){int closed=vnode_close(parent,FREAD,c->context);if(!error)error=closed;}return error;
}
static int av_remove(void*cookie,const struct g36_asset_entry*e,struct g36_asset_ledger*j){
 struct av_context*c=cookie;struct nameidata nd;vnode_t vp=NULLVP,dvp=NULLVP;int error;
 if(!j->created||!j->snapshot_valid||j->removed||!j->fileid)return EINVAL;
 NDINIT(&nd,DELETE,e->kind==G36_ASSET_DIR?OP_RMDIR:OP_UNLINK,LOCKPARENT|NOCROSSMOUNT,UIO_SYSSPACE,(user_addr_t)e->path,c->context);
 nd.ni_flag=NAMEI_NOFOLLOW_ANY;error=namei(&nd);if(error)return error;vp=nd.ni_vp;dvp=nd.ni_dvp;
 if(!vp){error=ENOENT;goto done;}
 struct g36_asset_ledger current=*j;current.snapshot_valid=0;error=av_snapshot(c,vp,e,&current);if(error)goto done;
 if(current.fileid!=j->fileid||current.mode!=j->mode||current.observed_bytes!=j->observed_bytes||memcmp(current.observed_sha,j->observed_sha,32)){error=EBUSY;goto done;}
 if(!av_root(dvp,c->mount)||!vnode_isdir(dvp)){error=EPERM;goto done;}
 if(e->kind==G36_ASSET_DIR)error=vn_rmdir(dvp,&vp,&nd,NULL,c->context);
 else error=vn_remove(dvp,&vp,&nd,0,NULL,c->context);
 if(!error){j->removed=1;error=VNOP_FSYNC(dvp,MNT_WAIT,c->context);}
done:
 nameidone(&nd);if(vp)vnode_put(vp);if(dvp)vnode_put(dvp);return error;
}
int ziyi_gpu_assets_register(const struct g36_asset_boot_request*r){
 if(!r||!r->blob||!r->bytes||r->bytes>G36_ASSET_MAX_BYTES||!r->authorize||!r->publish)return EINVAL;
 uint8_t digest=0,backup=0;for(unsigned i=0;i<32;i++){digest|=r->capsule_sha[i];backup|=r->rollback_evidence_sha[i];}if(!digest||!backup)return EINVAL;
 unsigned expected=0;if(!__atomic_compare_exchange_n(&av_registered,&expected,1,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return EALREADY;
 av_request=*r;__atomic_store_n(&av_registered,2,__ATOMIC_RELEASE);return 0;
}
const struct g36_asset_receipt*ziyi_gpu_assets_receipt(void){return &av_receipt;}
/* Only a completed preflight collision, with zero creates, may select
 * read-only reuse. Partial/mismatched sets refuse; never repair or remove. */
static int av_reuse_error(struct g36_asset_receipt*r,unsigned error,int native){
 r->failed_state=r->state;r->state=G36_ASSET_REFUSED;r->error=error;r->native_error=(uint32_t)native;return(int)error;
}
static int av_verify_existing(struct av_context*c){
 struct g36_asset_view v;struct g36_asset_receipt*r=&av_receipt;
 int error=g36_assets_validate(av_request.blob,av_request.bytes,av_request.capsule_sha,&v);
 if(error)return error;
 /* Refuse to discard any current-boot creation/rollback journal. */
 if(r->state!=G36_ASSET_REFUSED||r->failed_state!=G36_ASSET_PREFLIGHT||
    r->error!=G36_ASSET_NATIVE||r->native_error!=EEXIST||r->created||r->verified||r->removed)return EINVAL;
 for(unsigned i=0;i<G36_ASSET_MAX_ENTRIES;i++)if(r->journal[i].created||r->journal[i].snapshot_valid||r->journal[i].removed)return EINVAL;
 bzero(r,sizeof(*r));r->state=G36_ASSET_VERIFYING;r->count=v.count;
 memcpy(r->asset_id,v.asset_id,32);memcpy(r->capsule_sha,v.capsule_sha,32);
 for(unsigned i=0;i<v.count;i++){
  struct g36_asset_entry e;vnode_t vp=NULLVP;r->entry=i;
  error=g36_assets_entry(&v,i,&e);if(error)return av_reuse_error(r,G36_ASSET_WIRE,error);
  error=av_authorize(c,&v);if(error)return av_reuse_error(r,G36_ASSET_OWNER,error);
  error=vnode_open(e.path,FREAD|O_NOFOLLOW_ANY,0,0,&vp,c->context);
  if(error)return av_reuse_error(r,G36_ASSET_NATIVE,error);
  error=av_snapshot(c,vp,&e,&r->journal[i]);
  int closed=vnode_close(vp,FREAD,c->context);if(!error)error=closed;
  if(error)return av_reuse_error(r,G36_ASSET_NATIVE,error);
  if(!r->journal[i].snapshot_valid||!r->journal[i].fileid||r->journal[i].created||r->journal[i].removed||
     r->journal[i].mode!=e.mode||r->journal[i].observed_bytes!=e.bytes||
     memcmp(r->journal[i].observed_sha,e.sha,32))return av_reuse_error(r,G36_ASSET_JOURNAL,0);
  r->verified++;
 }
 error=av_authorize(c,&v);if(error)return av_reuse_error(r,G36_ASSET_OWNER,error);
 memcpy(r->plugin_name,v.plugin_name,sizeof(v.plugin_name));memcpy(r->bundle_basename,v.bundle_basename,sizeof(v.bundle_basename));memcpy(r->app_basename,v.app_basename,sizeof(v.app_basename));
 r->state=G36_ASSET_REUSED;return 0;
}
/* G44: update an installed diagnostic set. Only the two fixed registrar
 * files can be shared. Neither is ever marked created in this boot. */
static unsigned av_shared(const struct g36_asset_entry *e){
 if(e->kind!=G36_ASSET_FILE)return 0;
 if(!strcmp(e->path,G36_REGISTRAR_PATH))return 1;
 if(!strcmp(e->path,G36_REGISTRATION_JOB_PATH))return 2;
 return 0;
}
static int av_shared_read(struct av_context*c,const struct g36_asset_entry*e,struct g36_asset_ledger*j){
 vnode_t vp=NULLVP;
 int err=vnode_open(e->path,FREAD|O_NOFOLLOW_ANY,0,0,&vp,c->context);
 if(err)return err;
 err=av_snapshot(c,vp,e,j);
 int closed=vnode_close(vp,FREAD,c->context);
 if(err||closed)return err?err:closed;
 if(!j->snapshot_valid||!j->fileid||j->created||j->removed||j->mode!=e->mode||
    j->observed_bytes!=e->bytes||memcmp(j->observed_sha,e->sha,32))return EINVAL;
 return 0;
}
static int av_update(struct av_context*c){
 struct g36_asset_receipt*r=&av_receipt;
 struct g36_asset_view v;
 int err=g36_assets_validate(av_request.blob,av_request.bytes,av_request.capsule_sha,&v);
 if(err)return err;
 if(v.flags!=G36_ASSET_DIAGNOSTIC_MARKER||r->count!=v.count||v.count<3||
    r->state!=G36_ASSET_REFUSED||r->failed_state!=G36_ASSET_PREFLIGHT||
    r->native_error!=EEXIST||r->error!=G36_ASSET_NATIVE||r->created||r->removed||r->verified||
    memcmp(v.asset_id,r->asset_id,32)||memcmp(v.capsule_sha,r->capsule_sha,32))return EINVAL;
 struct g36_asset_entry e;
 if(g36_assets_entry(&v,r->entry,&e))return EINVAL;
 if(!av_shared(&e))return av_verify_existing(c);
 unsigned shared=0;
 r->state=G36_ASSET_PREFLIGHT;r->error=r->failed_state=r->native_error=0;
 for(unsigned pass=0;pass<2;pass++){
  if(pass)r->state=G36_ASSET_INSTALLING;
  for(unsigned i=0;i<v.count;i++){
   r->entry=i;
   if(g36_assets_entry(&v,i,&e))return av_reuse_error(r,G36_ASSET_WIRE,EINVAL);
   if((err=av_authorize(c,&v)))return av_reuse_error(r,G36_ASSET_OWNER,err);
   struct g36_asset_ledger*j=&r->journal[i];
   unsigned bit=av_shared(&e);
   if(!pass){
    if(j->created||j->removed||j->snapshot_valid||(shared&bit))return av_reuse_error(r,G36_ASSET_JOURNAL,EINVAL);
    shared|=bit;
    err=bit?av_shared_read(c,&e,j):av_absent(c,&e);
   }else if(bit){
    err=av_shared_read(c,&e,j);
   }else{
    err=av_create(c,&e,j);
    r->created+=j->created!=0;
    if(!err&&(!j->created||!j->snapshot_valid||!j->fileid||j->removed||j->mode!=e.mode||
       j->observed_bytes!=e.bytes||memcmp(j->observed_sha,e.sha,32)))return av_reuse_error(r,G36_ASSET_JOURNAL,EINVAL);
   }
   if(err)return av_reuse_error(r,G36_ASSET_NATIVE,err);
   if(pass)r->verified++;
  }
  if(shared!=3)return av_reuse_error(r,G36_ASSET_JOURNAL,EINVAL);
 }
 if((err=av_authorize(c,&v)))return av_reuse_error(r,G36_ASSET_OWNER,err);
 memcpy(r->plugin_name,v.plugin_name,sizeof(v.plugin_name));
 memcpy(r->bundle_basename,v.bundle_basename,sizeof(v.bundle_basename));
 memcpy(r->app_basename,v.app_basename,sizeof(v.app_basename));
 r->state=G36_ASSET_READY;return 0;
}
static int av_run(int rollback){
 if(__atomic_load_n(&av_registered,__ATOMIC_ACQUIRE)!=2)return ENOENT;
 struct av_context context={.context=vfs_context_kernel(),.root=vfs_rootvnode()};if(!context.root)return ENOENT;context.mount=vnode_mount(context.root);
 struct g36_asset_io io={&context,av_authorize,av_absent,av_create,av_remove};int error;
 if(!av_root(context.root,context.mount)||vfs_isrdonly(context.mount)){error=EROFS;goto done;}
 if(rollback)error=g36_assets_rollback(av_request.blob,av_request.bytes,av_request.capsule_sha,&io,&av_receipt);
 else {
  error=g36_assets_install(av_request.blob,av_request.bytes,av_request.capsule_sha,&io,&av_receipt);
  if(error==G36_ASSET_NATIVE&&av_receipt.state==G36_ASSET_REFUSED&&
     av_receipt.failed_state==G36_ASSET_PREFLIGHT&&av_receipt.native_error==EEXIST&&!av_receipt.created)
   error=av_update(&context);
 }
done:
 vnode_put(context.root);bzero(av_read_buffer,sizeof(av_read_buffer));return error;
}
int ziyi_gpu_assets_before_init(void){
 unsigned enabled=0;if(!PE_parse_boot_argn("ziyi_assets",&enabled,sizeof(enabled))||enabled!=1)return ENOENT;
 unsigned expected=0;if(!__atomic_compare_exchange_n(&av_running,&expected,1,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return EALREADY;
 int error=av_run(0);if(!error){error=av_request.authorize(av_request.cookie);if(!error)error=av_request.publish(av_request.cookie,&av_receipt);}
 printf("ZIYI assets state=%u failed=%u entry=%u created=%u verified=%u error=%d native=%u\n",av_receipt.state,av_receipt.failed_state,av_receipt.entry,av_receipt.created,av_receipt.verified,error,av_receipt.native_error);
 __atomic_store_n(&av_running,error?3:2,__ATOMIC_RELEASE);return error;
}
int ziyi_gpu_assets_rollback_before_init(void){
 unsigned state=__atomic_load_n(&av_running,__ATOMIC_ACQUIRE);if(state!=2&&state!=3)return EBUSY;
 unsigned expected=state;if(!__atomic_compare_exchange_n(&av_running,&expected,1,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return EBUSY;
 int error=av_run(1);__atomic_store_n(&av_running,error?3:4,__ATOMIC_RELEASE);return error;
}
