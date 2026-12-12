"""Actual staged assets.c + pinned SHA under ASAN/UBSAN; synthetic VFS only."""
from pathlib import Path
import argparse, copy, hashlib, importlib.util, json, os, plistlib, shutil, struct, subprocess

P=Path(__file__).resolve().parent
ROOT=P.parents[2]
OLD=P.parent/'gpu-g36-delivery-20261203'

def module(path,name):
    s=importlib.util.spec_from_file_location(name,path);m=importlib.util.module_from_spec(s);s.loader.exec_module(m);return m

VALIDATOR=r'''
#include "assets.h"
#include "sha256.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned callbacks;
static int authorize(void*c,const struct g36_asset_view*v){(void)c;(void)v;callbacks++;return 13;}
static int absent(void*c,const struct g36_asset_entry*e){(void)c;(void)e;callbacks++;return 13;}
static int create(void*c,const struct g36_asset_entry*e,struct g36_asset_ledger*j){(void)c;(void)e;(void)j;callbacks++;return 13;}
int main(int argc,char**argv){
 assert(argc==4||argc==5);FILE*f=fopen(argv[1],"rb");assert(f);assert(!fseek(f,0,SEEK_END));long n=ftell(f);assert(n>=128);assert(!fseek(f,0,SEEK_SET));
 unsigned char*b=malloc((size_t)n);assert(b&&fread(b,1,(size_t)n,f)==(size_t)n);assert(!fclose(f));
 unsigned char pin[32];g36_sha256(b,(size_t)n,pin);
 if(argc==5){assert(strlen(argv[4])==64);for(unsigned i=0;i<32;i++){unsigned value;assert(sscanf(argv[4]+2*i,"%2x",&value)==1);pin[i]=(unsigned char)value;}}
 struct g36_asset_view v;int q=g36_assets_validate(b,(size_t)n,pin,&v),expected=atoi(argv[2]);
 if(q!=expected){fprintf(stderr,"validate mismatch actual=%d expected=%d\n",q,expected);abort();}
 if(!q)assert(v.flags==(unsigned)atoi(argv[3]));
 else{
  struct g36_asset_receipt*r=calloc(1,sizeof(*r));assert(r);struct g36_asset_io io={NULL,authorize,absent,create,NULL};
  assert(g36_assets_install(b,(size_t)n,pin,&io,r)==expected);assert(!callbacks&&!r->created&&!r->verified);free(r);
 }
 free(b);printf("G37_ACTUAL_ASSET_VALIDATOR_CASE_PASS error=%d flags=%s callbacks=%u\n",q,argv[3],callbacks);return 0;
}
'''

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--source-root',type=Path,required=True);ap.add_argument('--out',type=Path,required=True);ap.add_argument('--cc',default='cc');a=ap.parse_args()
    out=a.out.resolve();out.mkdir(parents=True,exist_ok=False);frozen=out/'inputs';frozen.mkdir()
    source=a.source_root
    for candidate in [source/'bsd/dev/ziyi_g36_assets',source/'files/bsd/dev/ziyi_g36_assets',source]:
        if (candidate/'assets.c').is_file():source=candidate;break
    hashes={}
    for name in ['assets.c','assets.h']+(['assets_adt.c'] if (source/'assets_adt.c').exists() else []):
        raw=(source/name).read_bytes();(frozen/name).write_bytes(raw);hashes[name]=hashlib.sha256(raw).hexdigest()
    for name in ['sha256.c','sha256.h']:
        raw=(OLD/name).read_bytes();(frozen/name).write_bytes(raw);hashes[name]=hashlib.sha256(raw).hexdigest()
    original_raw=(OLD/'test_assets.c').read_bytes();original=original_raw.decode();model=original
    model=model.replace('assert(view.count>6&&view.flags==1);','assert(view.count>6&&(view.flags==1||view.flags==3));')
    old_parent='if(!strcmp(p,"/Applications")||!strcmp(p,"/System/Library/Extensions"))return 1;'
    new_parent='if(!strcmp(p,"/Applications")||!strcmp(p,"/System/Library/Extensions")||!strcmp(p,"/usr/libexec")||!strcmp(p,"/System/Library/LaunchDaemons"))return 1;'
    assert old_parent in model and model!=original;model=model.replace(old_parent,new_parent)
    # Xcode 16 deprecates sprintf under -Werror. Adapt only the derived host
    # peer; keep the historical fixture, SHA vectors and production bytes exact.
    old_hex='sprintf(hex+2*j,"%02x",d[j]);'
    new_hex='assert(snprintf(hex+2*j,sizeof(hex)-2*j,"%02x",d[j])==2);'
    assert model.count(old_hex)==2
    model=model.replace(old_hex,new_hex)
    (frozen/'test_assets_model.c').write_text(model,encoding='utf-8');(frozen/'validate_case.c').write_text(VALIDATOR,encoding='utf-8')
    (frozen/'pack.py').write_bytes((P/'pack.py').read_bytes());(frozen/'legacy-pack.py').write_bytes((OLD/'pack.py').read_bytes())
    pack=module(frozen/'pack.py','diag_pack');legacy=module(frozen/'legacy-pack.py','legacy_pack')
    fixture=out/'fixture';fixture.mkdir();metal=fixture/'Metal.bundle';buddy=fixture/'Buddy.app';metal.mkdir();buddy.mkdir()
    def macho(filetype):return struct.pack('<8I',0xfeedfacf,0x100000c,0,filetype,0,0,0,0)+b'SYNTHETIC_HEADER_ONLY_FIXTURE'
    (metal/'Metal').write_bytes(macho(6));(buddy/'GPUBuddy').write_bytes(macho(2))
    (metal/'Assets').mkdir();(metal/'Assets/icon@2x.png').write_bytes(b'SYNTHETIC_RESOURCE')
    (metal/'Info.plist').write_bytes(plistlib.dumps(dict(CFBundleExecutable='Metal',NSPrincipalClass='NativeAdrenoMetalDevice')))
    (buddy/'Info.plist').write_bytes(plistlib.dumps(dict(CFBundleExecutable='GPUBuddy',CFBundleIdentifier='org.ziyi.gpu-buddy')))
    registrar=fixture/'Registrar';registrar.write_bytes(macho(2));launchd=fixture/'launchd.plist';launchd.write_bytes(plistlib.dumps(pack.JOB))
    # Explicit build-input refusals: helper architecture/type, plist program, retries,
    # and app executable binding. These do not create a capsule output directory.
    input_cases=0
    def reject_build(label):
        nonlocal input_cases
        target=out/('refused-'+label)
        try:pack.build(metal,buddy,registrar,launchd,target)
        except (AssertionError,ValueError,plistlib.InvalidFileException):pass
        else:raise AssertionError('Packer accepted '+label)
        assert not target.exists();input_cases+=1
    reg_original=registrar.read_bytes();job_original=launchd.read_bytes()
    for name,value in [('not-macho',b'wrong'),('fat-macho',b'\xca\xfe\xba\xbe'+reg_original[4:]),('x86',reg_original[:4]+struct.pack('<I',0x1000007)+reg_original[8:]),('not-executable',reg_original[:12]+struct.pack('<I',6)+reg_original[16:])]:
        registrar.write_bytes(value);reject_build(name)
    registrar.write_bytes(reg_original)
    jobs=[dict(pack.JOB,ProgramArguments=['/usr/libexec/other']),dict(pack.JOB,ProgramArguments=[pack.REGISTRAR,'--retry']),dict(pack.JOB,KeepAlive=True),dict(pack.JOB,UserName='mobile'),dict(pack.JOB,RunAtLoad=False),dict(pack.JOB,Program='/bin/sh')]
    for i,job in enumerate(jobs):launchd.write_bytes(plistlib.dumps(job));reject_build('job-'+str(i))
    launchd.write_bytes(b'not a plist');reject_build('malformed-plist');launchd.write_bytes(job_original)
    info_original=(buddy/'Info.plist').read_bytes();(buddy/'Other').write_bytes(macho(2))
    (buddy/'Info.plist').write_bytes(plistlib.dumps(dict(CFBundleExecutable='Other')));reject_build('unbound-app-executable')
    (buddy/'Info.plist').write_bytes(info_original);(buddy/'Other').unlink()
    first=pack.build(metal,buddy,registrar,launchd,out/'capsule');again=pack.build(metal,buddy,registrar,launchd,out/'repeat')
    assert first['sha256']==again['sha256'] and first['assetID']==again['assetID']
    files=pack.content(metal,buddy,registrar,launchd);rows,asset_id,roots=pack._layout(files)
    assert first['assetID']==asset_id.hex() and set(row['label'] for row in files)==set('AMRD')
    assert all(any(row['path']==root or row['path'].startswith(root+'/') for root in roots.values()) for row in rows if row['kind']==1)
    assert rows[-1]['kind']==3 and len([row for row in rows if row['path']==pack.REGISTRAR])==1
    # Each auxiliary's bytes affect relative assetID and A/M versioned roots.
    for label in ['R','D']:
        changed=copy.deepcopy(files);row=next(x for x in changed if x['label']==label)
        row['data']+=b'\n';row['sha']=pack.digest(row['data']);_,new_id,new_roots=pack._layout(changed)
        assert new_id!=asset_id and all(new_roots[k]!=roots[k] for k in roots)
    corpus=out/'corpus';corpus.mkdir();cases=[]
    def encoded(name,modified,code,flags=3,id_value=asset_id,pin=None):
        blob,_=pack._encode(modified,id_value,flags);raw_case(name,blob,code,flags,pin)
    def raw_case(name,blob,code,flags=3,pin=None):
        path=corpus/(name+'.bin');path.write_bytes(blob);cases.append(dict(name=name,path=str(path),expectedError=code,flags=flags,pin=pin,sha256=pack.digest(blob).hex()))
    original_blob=(out/'capsule/assets.bin').read_bytes();raw_case('valid-diagnostic',original_blob,0)
    encoded('unknown-flags',rows,3,flags=4)
    encoded('aux-under-old-flags',rows,4,flags=1)
    encoded('aux-under-legacy-flags',rows,4,flags=2)
    for label in ['R','D']:
        subset=[row for row in files if row['label']!=label];new_rows,new_id,_=pack._layout(subset)
        encoded('missing-'+label,new_rows,3,id_value=new_id)
        changed=copy.deepcopy(files);row=next(x for x in changed if x['label']==label);row['mode']=0o644 if label=='R' else 0o755
        new_rows,new_id,_=pack._layout(changed);encoded('wrong-mode-'+label,new_rows,4,id_value=new_id)
        changed=copy.deepcopy(rows);next(x for x in changed if x['path']==(pack.REGISTRAR if label=='R' else pack.LAUNCHD))['path']+='.old'
        encoded('wrong-path-'+label,changed,4)
    subset=[row for row in files if row['label'] not in 'RD'];new_rows,new_id,_=pack._layout(subset);encoded('missing-both',new_rows,3,id_value=new_id)
    changed=copy.deepcopy(rows);changed[0]['path']='/Unapproved/Target';encoded('unknown-root',changed,4)
    changed=copy.deepcopy(rows);extra=copy.deepcopy(next(x for x in changed if x['path']==pack.REGISTRAR));extra['path']='/usr/libexec/arbitrary-diagnostic-helper';changed.insert(2,extra);encoded('unknown-aux',changed,4)
    changed=copy.deepcopy(rows);extra=dict(kind=1,path='/usr/libexec',mode=0o755,data=b'',sha=bytes(32));changed.insert(0,extra);encoded('forbidden-parent-directory',changed,4)
    changed=copy.deepcopy(rows);target=next(x for x in changed if x['path']==pack.REGISTRAR);target.update(kind=1,data=b'',sha=bytes(32));encoded('registrar-directory-kind',changed,4)
    changed=copy.deepcopy(rows);extra=copy.deepcopy(next(x for x in changed if x['path']==pack.REGISTRAR));extra['path']=extra['path'].upper();changed.insert(-3,extra);encoded('casefold-duplicate',changed,5)
    changed=copy.deepcopy(rows);target=next(x for x in changed if x['path']==pack.REGISTRAR);changed.remove(target);changed.insert(-1,target);encoded('aux-after-discovery',changed,6)
    encoded('marker-not-last',[rows[-1]]+rows[:-1],4)
    encoded('missing-marker',rows[:-1],3)
    tampered=bytearray(original_blob);tampered[-88]^=1;raw_case('full-sha-tamper',tampered,2,pin=pack.digest(original_blob).hex())
    # A newly pinned outer digest cannot hide a payload or table hash mismatch.
    first_file=next(i for i,row in enumerate(rows) if row['kind']==2)
    off=struct.unpack_from('<Q',original_blob,128+first_file*320+16)[0]
    tampered=bytearray(original_blob);tampered[off]^=1;raw_case('payload-hash-tamper',tampered,2)
    tampered=bytearray(original_blob);tampered[128+64+1]^=1;raw_case('table-hash-tamper',tampered,2)
    tampered=bytearray(original_blob);entry=128+(len(rows)-1)*320;off=struct.unpack_from('<Q',tampered,entry+16)[0]
    tampered[off]^=1;tampered[entry+24:entry+56]=pack.digest(tampered[off:off+80]);tampered[96:128]=pack.digest(tampered[128:128+len(rows)*320])
    raw_case('marker-content-tamper-after-repin',tampered,2)
    for marker in ['none','versioned','legacy']:
        record=legacy.build(metal,buddy,out/('baseline-'+marker),marker)
        raw_case('old-baseline-'+marker,(out/('baseline-'+marker)/'assets.bin').read_bytes(),0,flags={'none':0,'versioned':1,'legacy':2}[marker])
    cc=shutil.which(a.cc) or str(Path(a.cc).resolve());assert Path(cc).is_file()
    env=dict(os.environ);env['PATH']=str(Path(cc).parent)+os.pathsep+env.get('PATH','');env.update(ASAN_OPTIONS='abort_on_error=1',UBSAN_OPTIONS='halt_on_error=1')
    logs=[]
    def run(label,cmd):
        cmd=list(map(str,cmd));q=subprocess.run(cmd,env=env,text=True,capture_output=True)
        (out/(label+'.txt')).write_text(q.stdout+q.stderr,encoding='utf-8');logs.append(dict(label=label,command=cmd,exitCode=q.returncode));assert q.returncode==0,(label,q.stdout,q.stderr)
    exes={}
    for name,driver in [('validate','validate_case.c'),('model','test_assets_model.c')]:
        exe=out/(name+('.exe' if os.name=='nt' else ''));exes[name]=exe
        run('compile-'+name,[cc,'-std=c11','-O1','-g','-Wall','-Wextra','-Werror','-DG36_ASSET_HOST_TEST=1','-fsanitize=address,undefined','-fno-omit-frame-pointer',frozen/'sha256.c',frozen/'assets.c',frozen/driver,'-o',exe])
    for case in cases:run(case['name'],[exes['validate'],case['path'],case['expectedError'],case['flags']]+([case['pin']] if case['pin'] else []))
    run('diagnostic-vfs-model',[exes['model'],out/'capsule/assets.bin'])
    run('baseline-vfs-model',[exes['model'],out/'baseline-versioned/assets.bin'])
    assert all(hashlib.sha256((source/n).read_bytes()).hexdigest()==hashes[n] for n in hashes if (source/n).is_file()),'Staged source changed during tests'
    frozen_hashes={p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in frozen.iterdir() if p.is_file()}
    record=dict(result='G37_DIAGNOSTIC_CAPSULE_ACTUAL_PARSER_MODEL_PASS',native=False,phoneOperated=False,HFSWrites=False,ciOperated=False,ASAN=True,UBSAN=True,
        actualParserCompiled=True,cryptoPeer='Unmodified pinned G36 SHA256 implementation; known vectors in reused model',
        VFSModel='Existing test_assets.c with only flags1/3 accepted and two preexisting auxiliary parent directories added and two bounded, length-asserted snprintf hex conversions in model; historical fixture/production untouched',
        productionSourceSHA256=hashes,compiledProductionSources=['assets.c','sha256.c'],frozenInputSHA256=frozen_hashes,originalVFSModelSHA256=hashlib.sha256(original_raw).hexdigest(),
        oldPackerSHA256=hashlib.sha256((OLD/'pack.py').read_bytes()).hexdigest(),capsuleCases=len(cases),inputRefusals=input_cases,
        deterministicCapsule=True,bothAuxiliaryContentsAffectRelativeAssetID=True,noPathHashCycle=True,actualAppleArtifactsUsed=False,cases=cases,commands=logs)
    (out/'manifest.json').write_text(json.dumps(record,indent=2)+'\n',encoding='utf-8');print(record['result'],'capsuleCases='+str(len(cases)),'inputRefusals='+str(input_cases))

if __name__=='__main__':main()
