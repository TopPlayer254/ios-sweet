"""Compile actual parent-ownership predicate with pinned HFS metadata cases."""
from pathlib import Path
import argparse,hashlib,json,os,subprocess

def main():
    p=argparse.ArgumentParser();p.add_argument('--source-root',type=Path,required=True);p.add_argument('--cc',default='cc');p.add_argument('--out',type=Path,required=True);a=p.parse_args()
    src=a.source_root/'bsd/dev/ziyi_g36_assets/assets_vfs.c';s=src.read_text();start=s.index('static int av_newdir_parent_owner(');at=s.index('{',start);end=at+1;depth=1
    while depth:depth+=(s[end]=='{')-(s[end]=='}');end+=1
    fn=s[start:end]
    assert 'a->va_fileid!=23' in fn and 'a->va_uid!=501||a->va_gid!=501' in fn and '07777)!=0755' in fn
    for token in ['O_CREAT|O_EXCL|O_NOFOLLOW_ANY','NAMEI_COMPOUNDMKDIR|NAMEI_NOFOLLOW_ANY',
                  'VATTR_SET(&va,va_uid,0);VATTR_SET(&va,va_gid,0);',
                  'before.va_uid||before.va_gid','a.va_uid||(a.va_mode&0022)']:
        assert token in s,token
    code='''#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x))abort();}while(0)
#define G36_ASSET_DIR 1
struct g36_asset_entry{const char*path;unsigned kind;};
struct vnode_attr{unsigned va_uid,va_gid,va_mode;uint64_t va_fileid;};
static struct{uint8_t asset_id[32];}av_receipt;
'''+fn+'''
int main(void){
 av_receipt.asset_id[0]=0xb1;av_receipt.asset_id[1]=0x27;av_receipt.asset_id[2]=0x8b;av_receipt.asset_id[3]=0x8d;
 struct g36_asset_entry e={"/Applications/GPUBuddy-g36-b1278b8d.app",G36_ASSET_DIR};
 struct vnode_attr native={501,501,0755,23};
 CHECK(native.va_uid||(native.va_mode&0022)); /* original guard reproducibly refuses the measured parent */
 CHECK(av_newdir_parent_owner(&e,&native));
 for(unsigned bad=0;bad<9;bad++){
  struct vnode_attr a=native;struct g36_asset_entry other=e;
  switch(bad){case 0:a.va_uid=502;break;case 1:a.va_gid=0;break;case 2:a.va_mode=0775;break;case 3:a.va_mode=0777;break;
   case 4:a.va_fileid=24;break;case 5:other.kind=2;break;case 6:other.path="/Applications/Other.app";break;
   case 7:other.path="/Applications/GPUBuddy-g36-b1278b8d.app/_CodeSignature";break;
   case 8:other.path="/System/Library/Extensions/NativeAdrenoMetal-g36-b1278b8d.bundle";break;}
  CHECK(!av_newdir_parent_owner(&other,&a));
 }
 av_receipt.asset_id[0]^=1;CHECK(!av_newdir_parent_owner(&e,&native));av_receipt.asset_id[0]^=1;
 struct vnode_attr root={0,0,0755,123};CHECK(av_newdir_parent_owner(&e,&root));
 root.va_mode=0777;CHECK(!av_newdir_parent_owner(&e,&root));
 root.va_mode=01755;CHECK(av_newdir_parent_owner(&e,&root)); /* original root-owned rule preserved */
 CHECK(!av_newdir_parent_owner(NULL,&native)&&!av_newdir_parent_owner(&e,NULL));
 puts("G36_ACTUAL_APPS_PARENT_RULE_PASS measured501501cnid23mode755 exactAppOnly nineRefusals assetIdentityBinding rootRulePreserved noWrites");
}
'''
    out=a.out.resolve();out.mkdir(parents=True,exist_ok=False);(out/'parent.c').write_text(code);exe=out/'parent.exe'
    env=dict(os.environ);cc=Path(a.cc)
    if cc.is_file():env['PATH']=str(cc.resolve().parent)+os.pathsep+env['PATH']
    env.update(ASAN_OPTIONS='abort_on_error=1',UBSAN_OPTIONS='halt_on_error=1')
    for label,cmd in [('compile',[a.cc,'-std=c11','-O1','-g','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',str(out/'parent.c'),'-o',str(exe)]),('run',[str(exe)])]:
        q=subprocess.run(cmd,env=env,capture_output=True,text=True);(out/(label+'.log')).write_text(q.stdout+q.stderr);assert not q.returncode,q.stdout+q.stderr
    (out/'audit.json').write_text(json.dumps(dict(result='G36_ACTUAL_APPS_PARENT_RULE_PASS',sourceSHA256=hashlib.sha256(src.read_bytes()).hexdigest(),existingParentChanged=False,newInodesStillRootOwned=True,exclusiveNoFollowRulesRetained=True,phoneOperated=False,nativeInstallProven=False),indent=2)+'\n')
    print('G36_ACTUAL_APPS_PARENT_RULE_PASS')

if __name__=='__main__':main()
