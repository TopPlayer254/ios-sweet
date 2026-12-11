/* SPDX-License-Identifier: MIT */
#include "assets.h"
#include "sha256.h"
#include <string.h>
static uint32_t a32(const uint8_t*p){return(uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static uint64_t a64(const uint8_t*p){return a32(p)|(uint64_t)a32(p+4)<<32;}
static int a_overlap(const void*a,size_t an,const void*b,size_t bn){uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return an>UINTPTR_MAX-x||bn>UINTPTR_MAX-y||(x<y+bn&&y<x+an);}
static int a_zero(const uint8_t*p,size_t n){for(size_t i=0;i<n;i++)if(p[i])return 0;return 1;}
static void a_name(char out[64],const char*prefix,const uint8_t id[32],const char*suffix){
 const char hex[]="0123456789abcdef";size_t n=strlen(prefix);memcpy(out,prefix,n);
 for(unsigned i=0;i<4;i++){out[n++]=hex[id[i]>>4];out[n++]=hex[id[i]&15];}
 size_t s=strlen(suffix);memcpy(out+n,suffix,s+1);
}
static int a_path(const char*p,unsigned n){
 if(!n||n>255||p[0]!='/'||p[n]||p[n-1]=='/')return 0;
 unsigned start=1;
 for(unsigned i=1;i<=n;i++){
  unsigned c=(uint8_t)p[i];
  if(i==n||c=='/'){
   unsigned len=i-start;if(!len||(len==1&&p[start]=='.')||(len==2&&p[start]=='.'&&p[start+1]=='.'))return 0;
   start=i+1;
  }else if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c=='.'||c=='@'||c=='~'))return 0;
 }
 return 1;
}
#ifdef G36_ASSET_HOST_TEST
int g36_asset_test_path(const char*p,unsigned n){return a_path(p,n);}
#endif
static int a_equal_fold(const char*a,const char*b){
 for(unsigned i=0;;i++){
  unsigned x=(uint8_t)a[i],y=(uint8_t)b[i];if(x>='A'&&x<='Z')x+=32;if(y>='A'&&y<='Z')y+=32;
  if(x!=y)return 0;if(!x)return 1;
 }
}
static const char*a_relative(const char*path,const char*root){size_t n=strlen(root);return !strncmp(path,root,n)&&path[n]=='/'?path+n+1:NULL;}
int g36_assets_entry(const struct g36_asset_view*v,unsigned i,struct g36_asset_entry*out){
 if(!v||!out||!v->blob||i>=v->count)return G36_ASSET_ARGUMENT;
 const uint8_t*p=v->blob+128+(size_t)i*320;
 out->kind=a32(p);out->mode=a32(p+4);out->bytes=a64(p+8);out->data=v->blob+a64(p+16);out->sha=p+24;out->path=(const char*)p+64;return 0;
}
int g36_assets_validate(const void*input,size_t n,const uint8_t expected[32],struct g36_asset_view*out){
 if(!input||!expected||!out||n<128||n>G36_ASSET_MAX_BYTES||a_overlap(input,n,out,sizeof(*out))||a_overlap(expected,32,out,sizeof(*out)))return G36_ASSET_ARGUMENT;
 const uint8_t*b=input;uint8_t digest[32];g36_sha256(b,n,digest);if(memcmp(digest,expected,32))return G36_ASSET_HASH;
 uint32_t count=a32(b+24),flags=a32(b+32);uint64_t start=128+(uint64_t)count*320;
 if(memcmp(b,"G36ASST1",8)||a32(b+8)!=1||a32(b+12)!=128||a64(b+16)!=n||!count||count>G36_ASSET_MAX_ENTRIES||a32(b+28)!=320||
  flags>3||a32(b+36)||a64(b+40)!=(uint64_t)count*320||a64(b+48)!=start||a64(b+56)||start>n)return G36_ASSET_WIRE;
 g36_sha256(b+128,(size_t)count*320,digest);if(memcmp(digest,b+96,32))return G36_ASSET_HASH;
 struct g36_asset_view v={0};v.blob=b;v.bytes=n;v.count=count;v.flags=flags;memcpy(v.asset_id,b+64,32);memcpy(v.capsule_sha,expected,32);
 a_name(v.plugin_name,"NativeAdrenoMetal-g36-",v.asset_id,"");a_name(v.bundle_basename,"NativeAdrenoMetal-g36-",v.asset_id,".bundle");
 a_name(v.app_basename,"GPUBuddy-g36-",v.asset_id,".app");a_name(v.marker_basename,"NativeAdrenoMetal-g36-",v.asset_id,".publish");
 char metal[128]="/System/Library/Extensions/",app[128]="/Applications/",marker[128]="/System/Library/Extensions/";
 strcat(metal,v.bundle_basename);strcat(app,v.app_basename);strcat(marker,flags==2?"NativeAdrenoMetal.publish":v.marker_basename);
 struct g36_sha identity;g36_sha_init(&identity);g36_sha_update(&identity,"G36-ASSET-ID-v1",16);
 uint64_t cursor=start;unsigned files=0,infos=0,roots=0,phase=0,commits=0,auxiliary=0;
 for(unsigned i=0;i<count;i++){
  const uint8_t*p=b+128+(size_t)i*320;uint32_t kind=a32(p),mode=a32(p+4),len=a32(p+56);uint64_t bytes=a64(p+8),off=a64(p+16);
  const char*path=(const char*)p+64;
  if(kind<1||kind>3||a32(p+60)||!a_path(path,len)||!a_zero(p+64+len+1,255-len))return G36_ASSET_PATH;
  for(unsigned j=0;j<i;j++)if(a_equal_fold(path,(const char*)(b+128+(size_t)j*320+64)))return G36_ASSET_COLLISION;
  int root=!strcmp(path,metal)||!strcmp(path,app);const char*rel=a_relative(path,metal);char label='M';
  if(!rel){rel=a_relative(path,app);label='A';}
  int aux=0;
  if(flags==G36_ASSET_DIAGNOSTIC_MARKER&&!strcmp(path,G36_REGISTRAR_PATH)){
   aux=1;rel="Registrar";label='R';if(kind!=G36_ASSET_FILE||mode!=0755)return G36_ASSET_PATH;
  }
  if(flags==G36_ASSET_DIAGNOSTIC_MARKER&&!strcmp(path,G36_REGISTRATION_JOB_PATH)){
   aux=2;rel="LaunchDaemon";label='D';if(kind!=G36_ASSET_FILE||mode!=0644)return G36_ASSET_PATH;
  }
  auxiliary|=(unsigned)aux;
  if(kind==G36_ASSET_COMMIT){
   if(!flags||i+1!=count||strcmp(path,marker)||mode!=0644||bytes!=80)return G36_ASSET_PATH;
   commits++;
  }else if(!root&&!rel)return G36_ASSET_PATH;
  if(root){if(kind!=G36_ASSET_DIR)return G36_ASSET_PATH;roots|=!strcmp(path,metal)?1u:2u;}
  if(kind==G36_ASSET_DIR){
   if(phase||mode!=0755||bytes||off||!a_zero(p+24,32))return G36_ASSET_ORDER;
  }else{
   if(mode!=0644&&mode!=0755)return G36_ASSET_WIRE;
   if(bytes>64u*1024u*1024u||off!=cursor||bytes>n-cursor)return G36_ASSET_WIRE;
   g36_sha256(b+off,(size_t)bytes,digest);if(memcmp(digest,p+24,32))return G36_ASSET_HASH;
   cursor+=bytes;uint64_t aligned=(cursor+7)&~7ull;if(aligned>n||!a_zero(b+cursor,(size_t)(aligned-cursor)))return G36_ASSET_WIRE;cursor=aligned;
   if(kind==G36_ASSET_FILE){
    if(!rel)return G36_ASSET_PATH;int info=!strcmp(rel,"Info.plist");
    if(phase==2&&!info)return G36_ASSET_ORDER;phase=info?2:1;infos+=info;files++;
    g36_sha_update(&identity,&label,1);g36_sha_update(&identity,rel,strlen(rel)+1);g36_sha_update(&identity,p+4,12);g36_sha_update(&identity,p+24,32);
   }else{
    if(infos!=2)return G36_ASSET_ORDER;
    uint8_t table_sha[32];g36_sha256(b+128,(size_t)i*320,table_sha);
    const char hex[]="0123456789abcdef";char commit[80]="ZIYI-G36-READY\n";
    /* The prefix is15bytes; bind the earlier table without self-reference. */
    for(unsigned k=0;k<32;k++){commit[15+k*2]=hex[table_sha[k]>>4];commit[16+k*2]=hex[table_sha[k]&15];}commit[79]='\n';
    if(memcmp(b+off,commit,80))return G36_ASSET_HASH;
   }
  }
  /* Every parent below the two existing system directories must be an earlier
   * explicit directory entry. No inferred mkdir -p or arbitrary ancestor. */
  if(!root&&kind!=G36_ASSET_COMMIT&&!aux){
   size_t slash=(size_t)(strrchr(path,'/')-path);int found=0;
   for(unsigned j=0;j<i;j++){
    const uint8_t*q=b+128+(size_t)j*320;const char*parent=(const char*)q+64;
    if(a32(q)==G36_ASSET_DIR&&strlen(parent)==slash&&!memcmp(path,parent,slash)){found=1;break;}
   }
   if(!found)return G36_ASSET_ORDER;
  }
 }
 g36_sha_final(&identity,digest);
 if(cursor!=n||roots!=3||files<4||infos!=2||commits!=(flags?1u:0u)||
    auxiliary!=(flags==G36_ASSET_DIAGNOSTIC_MARKER?3u:0u)||memcmp(digest,v.asset_id,32))return G36_ASSET_WIRE;
 *out=v;return 0;
}
static int a_fail(struct g36_asset_receipt*r,unsigned code,int native){r->failed_state=r->state;r->state=G36_ASSET_REFUSED;r->error=code;r->native_error=(uint32_t)native;return(int)code;}
int g36_assets_install(const void*b,size_t n,const uint8_t pinned[32],const struct g36_asset_io*io,struct g36_asset_receipt*r){
 if(!io||!io->authorize||!io->absent||!io->create_verify||!r||!a_zero((const uint8_t*)r,sizeof(*r))||a_overlap(b,n,r,sizeof(*r))||a_overlap(io,sizeof(*io),r,sizeof(*r))||a_overlap(pinned,32,r,sizeof(*r)))return G36_ASSET_ARGUMENT;
 struct g36_asset_view v;int error=g36_assets_validate(b,n,pinned,&v);if(error)return a_fail(r,(unsigned)error,0);
 r->state=G36_ASSET_VALIDATED;r->count=v.count;memcpy(r->asset_id,v.asset_id,32);memcpy(r->capsule_sha,v.capsule_sha,32);
 error=io->authorize(io->ctx,&v);if(error)return a_fail(r,G36_ASSET_OWNER,error);r->state=G36_ASSET_PREFLIGHT;
 for(unsigned i=0;i<v.count;i++){struct g36_asset_entry e;g36_assets_entry(&v,i,&e);r->entry=i;error=io->absent(io->ctx,&e);if(error)return a_fail(r,G36_ASSET_NATIVE,error);}
 r->state=G36_ASSET_INSTALLING;
 for(unsigned i=0;i<v.count;i++){
  struct g36_asset_entry e;g36_assets_entry(&v,i,&e);r->entry=i;
  error=io->authorize(io->ctx,&v);if(error)return a_fail(r,G36_ASSET_OWNER,error);
  error=io->create_verify(io->ctx,&e,&r->journal[i]);r->created+=r->journal[i].created!=0;
  if(error)return a_fail(r,G36_ASSET_NATIVE,error);
  if(!r->journal[i].created||!r->journal[i].snapshot_valid||!r->journal[i].fileid||r->journal[i].mode!=e.mode)return a_fail(r,G36_ASSET_JOURNAL,0);
  if(e.kind!=G36_ASSET_DIR&&(r->journal[i].observed_bytes!=e.bytes||memcmp(r->journal[i].observed_sha,e.sha,32)))return a_fail(r,G36_ASSET_JOURNAL,0);
  r->verified++;
 }
 error=io->authorize(io->ctx,&v);if(error)return a_fail(r,G36_ASSET_OWNER,error);
 memcpy(r->plugin_name,v.plugin_name,sizeof(v.plugin_name));memcpy(r->bundle_basename,v.bundle_basename,sizeof(v.bundle_basename));memcpy(r->app_basename,v.app_basename,sizeof(v.app_basename));
 r->state=G36_ASSET_READY;return 0;
}
int g36_assets_rollback(const void*b,size_t n,const uint8_t pinned[32],const struct g36_asset_io*io,struct g36_asset_receipt*r){
 if(!io||!io->authorize||!io->remove_unchanged||!r||!r->created)return G36_ASSET_ARGUMENT;
 struct g36_asset_view v;int error=g36_assets_validate(b,n,pinned,&v);if(error)return error;
 if(r->count!=v.count||memcmp(r->asset_id,v.asset_id,32)||memcmp(r->capsule_sha,v.capsule_sha,32))return G36_ASSET_JOURNAL;
 r->state=G36_ASSET_ROLLING_BACK;r->plugin_name[0]=r->bundle_basename[0]=r->app_basename[0]=0;
 for(unsigned i=v.count;i>0;i--){
  struct g36_asset_ledger*j=&r->journal[i-1];if(!j->created||j->removed)continue;r->entry=i-1;
  if(!j->snapshot_valid||!j->fileid)return a_fail(r,G36_ASSET_JOURNAL,0);
  error=io->authorize(io->ctx,&v);if(error)return a_fail(r,G36_ASSET_OWNER,error);
  struct g36_asset_entry e;g36_assets_entry(&v,i-1,&e);error=io->remove_unchanged(io->ctx,&e,j);
  if(j->removed)r->removed++;if(error)return a_fail(r,G36_ASSET_NATIVE,error);
  if(!j->removed)return a_fail(r,G36_ASSET_JOURNAL,0);
 }
 r->state=G36_ASSET_ROLLED_BACK;return 0;
}
