/* SPDX-License-Identifier: MIT */
/* Stateful in-memory VFS peer for actual installer/parser code. It neither
 * mounts HFS nor writes userdata; host completion is not native VFS proof. */
#include "assets.h"
#include "sha256.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct node {char path[256];uint8_t*data;size_t bytes;uint64_t id;unsigned kind,mode,present;};
static struct node nodes[514];static unsigned count,authorizes,preflight,creates,removes,cases;
static unsigned fail_auth,fail_absent,fail_create,unknown_partial,corrupt_snapshot,bad_mode;
static struct g36_asset_receipt receipt;
static const uint8_t*blob;static size_t blob_bytes;static uint8_t pinned[32];
static struct g36_asset_view view;
extern int g36_asset_test_path(const char*,unsigned);
static void path_tests(void){
 const char*good[]={"/Applications/GPUBuddy-g36-0123abcd.app/AppIcon60x60@2x.png",
  "/Applications/GPUBuddy-g36-0123abcd.app/cache~old/icon@3x.png"};
 const char*bad[]={"relative@2x.png","/Applications//a","/Applications/../a","/Applications/./a",
  "/Applications/%2e%2e/a","/Applications/a%2fb","/Applications/a%00b","/Applications/a?b",
  "/Applications/a#b","/Applications/a:b","/Applications/a\\b","/Applications/a\nb",
  "/Applications/a/","/Applications/a b","/Applications/a\x7f"};
 for(unsigned i=0;i<sizeof(good)/sizeof(good[0]);i++){assert(g36_asset_test_path(good[i],(unsigned)strlen(good[i])));cases++;}
 for(unsigned i=0;i<sizeof(bad)/sizeof(bad[0]);i++){assert(!g36_asset_test_path(bad[i],(unsigned)strlen(bad[i])));cases++;}
 char nul[]="/Applications/a\0b";assert(!g36_asset_test_path(nul,sizeof(nul)-1));cases++;
 char longpath[258];memset(longpath,'a',257);longpath[0]='/';longpath[257]=0;
 assert(!g36_asset_test_path(longpath,257));cases++;
}
static void reset(void){
 for(unsigned i=0;i<count;i++)free(nodes[i].data);memset(nodes,0,sizeof(nodes));memset(&receipt,0,sizeof(receipt));
 count=authorizes=preflight=creates=removes=0;fail_auth=fail_absent=fail_create=unknown_partial=corrupt_snapshot=bad_mode=0;
 strcpy(nodes[0].path,"/private/var/root/untouched-config");nodes[0].id=9;nodes[0].present=1;nodes[0].kind=2;nodes[0].mode=0600;
 nodes[0].data=malloc(9);assert(nodes[0].data);memcpy(nodes[0].data,"ORIGINAL",9);nodes[0].bytes=9;count=1;
}
static struct node*find(const char*path){for(unsigned i=0;i<count;i++)if(nodes[i].present&&!strcmp(nodes[i].path,path))return nodes+i;return NULL;}
static void sentinel(void){struct node*n=find("/private/var/root/untouched-config");assert(n&&n->id==9&&n->bytes==9&&!memcmp(n->data,"ORIGINAL",9));}
static int authorize(void*ctx,const struct g36_asset_view*v){assert(ctx==nodes&&v->blob==blob);return ++authorizes==fail_auth?13:0;}
static int absent(void*ctx,const struct g36_asset_entry*e){assert(ctx==nodes);if(++preflight==fail_absent)return 5;return find(e->path)?17:0;}
static int parent_exists(const char*path){
 char p[256];strcpy(p,path);char*slash=strrchr(p,'/');assert(slash);*slash=0;
 if(!strcmp(p,"/Applications")||!strcmp(p,"/System/Library/Extensions"))return 1;
 struct node*n=find(p);return n&&n->kind==G36_ASSET_DIR;
}
static int create_verify(void*ctx,const struct g36_asset_entry*e,struct g36_asset_ledger*j){
 assert(ctx==nodes&&preflight==view.count);assert(parent_exists(e->path));if(find(e->path))return 17;assert(count<514);
 struct node*n=nodes+count++;strcpy(n->path,e->path);n->id=1000+count;n->present=1;n->kind=e->kind;n->mode=e->mode;
 j->created=1;j->fileid=n->id;j->mode=e->mode;++creates;
 if(e->kind!=G36_ASSET_DIR){
  n->bytes=(size_t)e->bytes;if(creates==fail_create)n->bytes/=2;
  if(n->bytes){n->data=malloc(n->bytes);assert(n->data);memcpy(n->data,e->data,n->bytes);}
  if(creates==corrupt_snapshot&&n->bytes)n->data[0]^=1;
  g36_sha256(n->data,n->bytes,j->observed_sha);j->observed_bytes=n->bytes;
 }
 j->snapshot_valid=creates!=unknown_partial;if(creates==bad_mode)j->mode^=1;
 if(e->kind==G36_ASSET_COMMIT)assert(receipt.verified+1==view.count);
 return creates==fail_create||creates==unknown_partial?5:0;
}
static int remove_unchanged(void*ctx,const struct g36_asset_entry*e,struct g36_asset_ledger*j){
 assert(ctx==nodes);struct node*n=find(e->path);if(!n||n->id!=j->fileid||n->mode!=j->mode)return 16;
 if(n->kind==G36_ASSET_DIR){
  size_t prefix=strlen(n->path);for(unsigned i=0;i<count;i++)if(nodes[i].present&&nodes+i!=n&&!strncmp(nodes[i].path,n->path,prefix)&&nodes[i].path[prefix]=='/')return 66;
 }else{uint8_t hash[32];g36_sha256(n->data,n->bytes,hash);if(n->bytes!=j->observed_bytes||memcmp(hash,j->observed_sha,32))return 16;}
 n->present=0;j->removed=1;removes++;return 0;
}
static struct g36_asset_io io={nodes,authorize,absent,create_verify,remove_unchanged};
static int install(void){return g36_assets_install(blob,blob_bytes,pinned,&io,&receipt);}
static int rollback(void){return g36_assets_rollback(blob,blob_bytes,pinned,&io,&receipt);}
static void check_no_mutation(void){assert(!creates&&!removes);sentinel();assert(!receipt.plugin_name[0]);cases++;}
static void sha_tests(void){
 const struct {const char*s;const char*h;}vectors[]={
  {"","e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
  {"abc","ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"}};
 for(unsigned i=0;i<2;i++){uint8_t d[32];char hex[65];g36_sha256(vectors[i].s,strlen(vectors[i].s),d);for(unsigned j=0;j<32;j++)sprintf(hex+2*j,"%02x",d[j]);assert(!strcmp(hex,vectors[i].h));}
 uint8_t*data=malloc(1000000);assert(data);memset(data,'a',1000000);
 const unsigned chunks[]={1,7,63,64,65,8192};for(unsigned i=0;i<6;i++){
  struct g36_sha s;g36_sha_init(&s);for(size_t at=0;at<1000000;){size_t n=1000000-at;if(n>chunks[i])n=chunks[i];g36_sha_update(&s,data+at,n);at+=n;}
  uint8_t d[32];char hex[65];g36_sha_final(&s,d);for(unsigned j=0;j<32;j++)sprintf(hex+2*j,"%02x",d[j]);assert(!strcmp(hex,"cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"));
 }free(data);cases+=8;
}
int main(int argc,char**argv){
 assert(argc==2||(argc==3&&!strcmp(argv[2],"--validate-only")));sha_tests();path_tests();FILE*f=fopen(argv[1],"rb");assert(f);assert(!fseek(f,0,SEEK_END));long n=ftell(f);assert(n>128&&(unsigned long)n<G36_ASSET_MAX_BYTES);assert(!fseek(f,0,SEEK_SET));
 uint8_t*owned=malloc((size_t)n);assert(owned&&fread(owned,1,(size_t)n,f)==(size_t)n&&!fclose(f));blob=owned;blob_bytes=(size_t)n;g36_sha256(blob,blob_bytes,pinned);
 assert(g36_assets_validate(blob,blob_bytes,pinned,&view)==0);assert(view.count>6&&view.flags==1);
 if(argc==3){printf("G36_ACTUAL_CAPSULE_HOST_VALIDATE_PASS bytes=%zu entries=%u pathCases=19; no native VFS proof\n",blob_bytes,view.count);free(owned);return 0;}
 reset();
 assert(!install()&&receipt.state==G36_ASSET_READY&&receipt.verified==view.count&&receipt.created==view.count);
 assert(!strcmp(receipt.plugin_name,view.plugin_name)&&!strcmp(receipt.bundle_basename,view.bundle_basename));sentinel();cases++;
 /* A second fresh transaction sees an occupied target and changes nothing. */
 memset(&receipt,0,sizeof(receipt));creates=removes=0;assert(install()==G36_ASSET_NATIVE&&receipt.native_error==17);check_no_mutation();
 reset();assert(!install());assert(!rollback()&&receipt.state==G36_ASSET_ROLLED_BACK&&removes==view.count);sentinel();cases++;
 for(unsigned fail=1;fail<=view.count;fail++){
  reset();fail_absent=fail;assert(install()==G36_ASSET_NATIVE);check_no_mutation();
  reset();fail_create=fail;assert(install()==G36_ASSET_NATIVE);assert(receipt.created==fail&&!receipt.plugin_name[0]);
  assert(!rollback()&&removes==fail);sentinel();cases++;
 }
 for(unsigned fail=1;fail<=view.count+2;fail++){
  reset();fail_auth=fail;assert(install()==G36_ASSET_OWNER&&!receipt.plugin_name[0]);sentinel();cases++;
 }
 for(unsigned which=0;which<4;which++){
  reset();assert(!install());struct node*target=NULL;
  for(unsigned i=0;i<view.count;i++){struct g36_asset_entry e;g36_assets_entry(&view,i,&e);if(e.kind==G36_ASSET_FILE&&e.bytes){target=find(e.path);break;}}
  assert(target);
  if(which==0)target->data[0]^=1;if(which==1)target->id++;if(which==2)target->mode^=1;
  if(which==3)fail_auth=authorizes+1;
  assert(rollback()!=0&&target->present);sentinel();cases++;
 }
 reset();unknown_partial=3;assert(install()==G36_ASSET_NATIVE);assert(rollback()==G36_ASSET_JOURNAL);sentinel();cases++;
 for(unsigned i=0;i<view.count;i++){
  struct g36_asset_entry e;g36_assets_entry(&view,i,&e);if(e.kind!=G36_ASSET_FILE||!e.bytes)continue;
  reset();corrupt_snapshot=i+1;assert(install()==G36_ASSET_JOURNAL&&!receipt.plugin_name[0]);assert(!rollback());sentinel();cases++;
 }
 reset();bad_mode=1;assert(install()==G36_ASSET_JOURNAL);sentinel();cases++;
 /* Every ordinary corrupt bit is rejected against the original expected SHA
  * before a filesystem callback; these are synthetic fuzz inputs only. */
 for(size_t bit=0;bit<blob_bytes*8;bit++){
  owned[bit/8]^=(uint8_t)(1u<<(bit%8));struct g36_asset_view rejected;assert(g36_assets_validate(blob,blob_bytes,pinned,&rejected)==G36_ASSET_HASH);owned[bit/8]^=(uint8_t)(1u<<(bit%8));
 }
 reset();assert(!g36_assets_validate(blob,blob_bytes,pinned,&view));assert(!install());sentinel();cases++;
 printf("G36_ACTUAL_DELIVERY_ENGINE_HOST_PASS cases=%u capsuleBitsRejected=%zu shaVectors=8; SYNTHETIC VFS ONLY\n",cases,blob_bytes*8);
 reset();free(nodes[0].data);free(owned);return 0;
}
