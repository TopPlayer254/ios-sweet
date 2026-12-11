"""Build a deterministic create-only asset capsule; never mount or write HFS."""
from pathlib import Path,PurePosixPath
import argparse,hashlib,json,os,plistlib,stat,struct
MAX_BYTES=128*1024*1024;ENTRY=320;HEADER=128
def digest(b):return hashlib.sha256(b).digest()
def collect(root,label):
 root=Path(root).resolve();assert root.is_dir();rows=[]
 for path in sorted(root.rglob('*')):
  assert not path.is_symlink(),'Symlinks are not copied into this package'
  if path.is_dir():continue
  assert path.is_file();relative=path.relative_to(root).as_posix()
  assert all(c.isascii()and(c.isalnum()or c in'._-/@~')for c in relative)
  assert all(c not in['','.','..']for c in relative.split('/'))
  data=path.read_bytes();assert len(data)<=64*1024*1024
  mode=0o755 if path.stat().st_mode&0o111 or data[:4]==b'\xcf\xfa\xed\xfe'else 0o644
  rows.append(dict(label=label,relative=relative,data=data,mode=mode,sha=digest(data),source=str(path)))
 info=next(x for x in rows if x['relative']=='Info.plist');plist=plistlib.loads(info['data'])
 executable=plist['CFBundleExecutable'];assert isinstance(executable,str)and executable and'/'not in executable and executable not in['.','..']
 binary=next(x for x in rows if x['relative']==executable)['data']
 assert len(binary)>=32 and binary[:4]==b'\xcf\xfa\xed\xfe'and struct.unpack_from('<I',binary,4)[0]==0x100000c,'Require a thin ARM64 Mach-O header'
 if label=='M':assert plist.get('NSPrincipalClass')=='NativeAdrenoMetalDevice'
 return rows
def build(metal,buddy,out,marker='versioned'):
 out=Path(out);out.mkdir(parents=True,exist_ok=False)
 files=collect(metal,'M')+collect(buddy,'A')
 # All ordinary files precede the two top-level discovery Info.plists.
 files=sorted(files,key=lambda x:(x['relative']=='Info.plist',x['label'],x['relative']))
 identity=hashlib.sha256(b'G36-ASSET-ID-v1\0')
 for row in files:identity.update(row['label'].encode()+row['relative'].encode()+b'\0'+struct.pack('<IQ',row['mode'],len(row['data']))+row['sha'])
 asset_id=identity.digest();short=asset_id.hex()[:8]
 roots={'M':f'/System/Library/Extensions/NativeAdrenoMetal-g36-{short}.bundle','A':f'/Applications/GPUBuddy-g36-{short}.app'}
 directories=set(roots.values())
 for row in files:
  row['path']=roots[row['label']]+'/'+row['relative'];p=PurePosixPath(row['path']).parent
  while str(p)!=roots[row['label']]:directories.add(str(p));p=p.parent
 rows=[dict(kind=1,path=p,mode=0o755,data=b'',sha=bytes(32))for p in sorted(directories,key=lambda p:(p.count('/'),p))]
 rows +=[dict(kind=2,**{k:v for k,v in x.items()if k not in['kind']})for x in files]
 flags={'none':0,'versioned':1,'legacy':2}[marker]
 if flags:rows.append(dict(kind=3,path='/System/Library/Extensions/'+('NativeAdrenoMetal.publish'if flags==2 else f'NativeAdrenoMetal-g36-{short}.publish'),mode=0o644,data=bytes(80),sha=bytes(32)))
 assert len(rows)<=512
 start=HEADER+len(rows)*ENTRY;cursor=start;table=bytearray();payload=bytearray();manifest=[]
 for i,row in enumerate(rows):
  path=row['path'].encode();assert 0<len(path)<=255
  if row['kind']==3:
   row['data']=b'ZIYI-G36-READY\n'+hashlib.sha256(table).hexdigest().encode()+b'\n';assert len(row['data'])==80;row['sha']=digest(row['data'])
  data=row['data'];offset=0 if row['kind']==1 else cursor;size=0 if row['kind']==1 else len(data)
  entry=struct.pack('<IIQQ32sII',row['kind'],row['mode'],size,offset,row['sha'],len(path),0)+path+b'\0'*(256-len(path));assert len(entry)==320;table+=entry
  if row['kind']!=1:
   payload+=data;pad=(-len(data))%8;payload+=bytes(pad);cursor+=len(data)+pad
  manifest.append(dict(path=row['path'],kind=row['kind'],mode=oct(row['mode']),bytes=size,sha256=row['sha'].hex(),source=row.get('source')))
 assert cursor==start+len(payload)<=MAX_BYTES
 header=struct.pack('<8sIIQIIIIQQQ32s32s',b'G36ASST1',1,128,cursor,len(rows),320,flags,0,len(table),start,0,asset_id,digest(table));assert len(header)==128
 blob=header+table+payload;assert len(blob)==cursor
 (out/'assets.bin').write_bytes(blob);(out/'assets.sha256').write_bytes(hashlib.sha256(blob).hexdigest().encode()+b'\n')
 record=dict(result='G36_ASSET_CAPSULE_CREATED',bytes=len(blob),sha256=hashlib.sha256(blob).hexdigest(),assetID=asset_id.hex(),
  assetIDIsRelativeContentManifestNotSelfReferentialCapsuleSHA=True,markerMode=marker,
  pluginName=f'NativeAdrenoMetal-g36-{short}',bundleBasename=Path(roots['M']).name,appBasename=Path(roots['A']).name,
  files=manifest,existingFilesOverwritten=False,phoneOperated=False,HFSWrites=False,binaryInspectionIsHeaderOnly=True,
  absoluteMetalPluginNameSupportAssumed=False,requiresBackendPublicationAfterFullInstall=True)
 (out/'manifest.json').write_bytes((json.dumps(record,indent=2)+'\n').encode());print('G36_ASSET_CAPSULE_CREATED',len(blob),record['sha256']);return record
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('--metal',type=Path,required=True);p.add_argument('--buddy',type=Path,required=True)
 p.add_argument('--out',type=Path,required=True);p.add_argument('--marker',choices=['none','versioned','legacy'],default='versioned');a=p.parse_args();build(a.metal,a.buddy,a.out,a.marker)
