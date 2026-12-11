"""Create-only G37 diagnostic capsule. Does not mount or write a target volume."""
from pathlib import Path, PurePosixPath
import argparse, hashlib, json, plistlib, struct

MAX_BYTES=128*1024*1024
REGISTRAR='/usr/libexec/ziyi-gpu-buddy-register-20261211'
LAUNCHD='/System/Library/LaunchDaemons/org.ziyi.gpu-buddy-register-20261211.plist'
JOB={'Label':'org.ziyi.gpu-buddy-register-20261211','ProgramArguments':[REGISTRAR],
     'RunAtLoad':True,'UserName':'root','StandardOutPath':'/dev/console',
     'StandardErrorPath':'/dev/console','ProcessType':'Background'}

def digest(data):return hashlib.sha256(data).digest()

def thin_arm64(data, executable=False):
    assert len(data)>=32 and data[:4]==b'\xcf\xfa\xed\xfe' and struct.unpack_from('<I',data,4)[0]==0x100000c,'Require a thin ARM64 Mach-O header'
    if executable:assert struct.unpack_from('<I',data,12)[0]==2,'Registrar must have an MH_EXECUTE header'

def collect(root,label):
    original=Path(root);assert not original.is_symlink(),'Bundle root must not be a symlink'
    root=original.resolve();assert root.is_dir();rows=[]
    for path in sorted(root.rglob('*')):
        assert not path.is_symlink(),'Symlinks are not copied into this capsule'
        if path.is_dir():continue
        assert path.is_file();relative=path.relative_to(root).as_posix()
        assert all(c.isascii() and (c.isalnum() or c in '._-/@~') for c in relative)
        assert all(c not in ('','.','..') for c in relative.split('/'))
        data=path.read_bytes();assert len(data)<=64*1024*1024
        mode=0o755 if path.stat().st_mode&0o111 or data[:4]==b'\xcf\xfa\xed\xfe' else 0o644
        rows.append(dict(label=label,relative=relative,data=data,mode=mode,sha=digest(data),source=str(path)))
    info=next(row for row in rows if row['relative']=='Info.plist');plist=plistlib.loads(info['data'])
    executable=plist['CFBundleExecutable'];assert isinstance(executable,str) and executable and '/' not in executable and executable not in ('.','..')
    thin_arm64(next(row for row in rows if row['relative']==executable)['data'])
    if label=='M':assert plist.get('NSPrincipalClass')=='NativeAdrenoMetalDevice'
    if label=='A':assert executable=='GPUBuddy','Receiver hashes the fixed GPUBuddy executable name'
    return rows

def content(metal,buddy,registrar,launchd):
    rows=collect(metal,'M')+collect(buddy,'A')
    for source,label,relative,mode in [(registrar,'R','Registrar',0o755),(launchd,'D','LaunchDaemon',0o644)]:
        p=Path(source);assert not p.is_symlink() and p.is_file()
        data=p.read_bytes();assert 0<len(data)<=64*1024*1024
        if label=='R':thin_arm64(data,executable=True)
        else:
            job=plistlib.loads(data)
            assert job==JOB and type(job['RunAtLoad']) is bool,'Require exact fixed launchd job, root/RunAtLoad, no KeepAlive or app-path/hash cycle'
        rows.append(dict(label=label,relative=relative,data=data,mode=mode,sha=digest(data),source=str(p.resolve())))
    return rows

def _layout(files,flags=3):
    files=sorted((dict(row) for row in files),key=lambda row:(row['relative']=='Info.plist',row['label'],row['relative']))
    identity=hashlib.sha256(b'G36-ASSET-ID-v1\0')
    for row in files:
        assert digest(row['data'])==row['sha']
        identity.update(row['label'].encode()+row['relative'].encode()+b'\0'+struct.pack('<IQ',row['mode'],len(row['data']))+row['sha'])
    asset_id=identity.digest();short=asset_id.hex()[:8]
    roots={'M':f'/System/Library/Extensions/NativeAdrenoMetal-g36-{short}.bundle','A':f'/Applications/GPUBuddy-g36-{short}.app'}
    directories=set(roots.values())
    for row in files:
        if row['label'] in roots:
            row['path']=roots[row['label']]+'/'+row['relative'];parent=PurePosixPath(row['path']).parent
            while str(parent)!=roots[row['label']]:directories.add(str(parent));parent=parent.parent
        else:row['path']={'R':REGISTRAR,'D':LAUNCHD}[row['label']]
    rows=[dict(kind=1,path=p,mode=0o755,data=b'',sha=bytes(32)) for p in sorted(directories,key=lambda p:(p.count('/'),p))]
    rows += [dict(kind=2,**row) for row in files]
    if flags:rows.append(dict(kind=3,path='/System/Library/Extensions/'+('NativeAdrenoMetal.publish' if flags==2 else f'NativeAdrenoMetal-g36-{short}.publish'),mode=0o644,data=bytes(80),sha=bytes(32)))
    return rows,asset_id,roots

def _encode(rows,asset_id,flags):
    assert 0<len(rows)<=512
    start=128+len(rows)*320;cursor=start;table=bytearray();payload=bytearray();manifest=[]
    for row in rows:
        row=dict(row);path=row['path'].encode();assert 0<len(path)<=255
        if row['kind']==3:
            row['data']=b'ZIYI-G36-READY\n'+digest(table).hex().encode()+b'\n';assert len(row['data'])==80;row['sha']=digest(row['data'])
        data=row['data'];offset=0 if row['kind']==1 else cursor;size=0 if row['kind']==1 else len(data)
        table+=struct.pack('<IIQQ32sII',row['kind'],row['mode'],size,offset,row['sha'],len(path),0)+path+bytes(256-len(path))
        if row['kind']!=1:
            payload+=data;pad=(-len(data))%8;payload+=bytes(pad);cursor+=len(data)+pad
        manifest.append(dict(path=row['path'],kind=row['kind'],mode=oct(row['mode']),bytes=size,sha256=row['sha'].hex(),source=row.get('source')))
    assert cursor==start+len(payload)<=MAX_BYTES
    header=struct.pack('<8sIIQIIIIQQQ32s32s',b'G36ASST1',1,128,cursor,len(rows),320,flags,0,len(table),start,0,asset_id,digest(table))
    blob=header+table+payload;assert len(blob)==cursor
    return blob,manifest

def build(metal,buddy,registrar,launchd,out):
    files=content(metal,buddy,registrar,launchd);rows,asset_id,roots=_layout(files)
    blob,manifest=_encode(rows,asset_id,3)
    out=Path(out);out.mkdir(parents=True,exist_ok=False)
    (out/'assets.bin').write_bytes(blob);(out/'assets.sha256').write_text(digest(blob).hex()+'\n',encoding='ascii')
    record=dict(result='G37_DIAGNOSTIC_ASSET_CAPSULE_CREATED',flags=3,bytes=len(blob),sha256=digest(blob).hex(),assetID=asset_id.hex(),
        assetIDIsRelativeContentManifestNotSelfReferentialCapsuleSHA=True,identityExtras={'R':'Registrar','D':'LaunchDaemon'},
        pluginName=Path(roots['M']).name.removesuffix('.bundle'),bundleBasename=Path(roots['M']).name,appBasename=Path(roots['A']).name,
        files=manifest,auxiliaryParentsMustAlreadyExist=['/usr/libexec','/System/Library/LaunchDaemons'],
        existingFilesOverwritten=False,phoneOperated=False,HFSWrites=False,binaryInspectionIsHeaderOnly=True,
        codeSignatureValidated=False,actualAppleArtifactQualified=False,requiresIndependentReceiverValidation=True,
        requiresBackendPublicationAfterFullInstall=True,packerSHA256=digest(Path(__file__).read_bytes()).hex())
    (out/'manifest.json').write_text(json.dumps(record,indent=2)+'\n',encoding='utf-8')
    print(record['result'],len(blob),record['sha256']);return record

if __name__=='__main__':
    p=argparse.ArgumentParser()
    for name in ('metal','buddy','registrar','launchd','out'):p.add_argument('--'+name,type=Path,required=True)
    a=p.parse_args();build(a.metal,a.buddy,a.registrar,a.launchd,a.out)
