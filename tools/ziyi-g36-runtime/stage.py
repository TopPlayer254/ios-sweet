"""Stage exact G36 after original Wi-Fi staging; no old audit is relabelled."""
from pathlib import Path
import ast,hashlib,json,os,shutil
R=Path.cwd();K=R/'tools/ziyi-g36-runtime';O=R/'u1-evidence/g36-stage';O.mkdir(exist_ok=False)
sha=lambda b:hashlib.sha256(b).hexdigest();m=json.loads((K/'manifest.json').read_bytes())
assert os.environ['MACHINE_CONFIG']=='SWEET'and os.environ['MACOS_VERSION']=='13.5'
for row in m['files']:
 b=(K/'files'/row['path']).read_bytes();assert len(b)==row['bytes']and sha(b)==row['afterSHA256']
 if not row['new']:assert(K/'before'/row['path']).read_bytes()==(K/'restore-copy'/row['path']).read_bytes()and sha((K/'before'/row['path']).read_bytes())==row['beforeSHA256']
patch=K/m['patch'];assert sha(patch.read_bytes())==m['patchSHA256'];shutil.copyfile(patch,R/'dxb/patches'/m['patch'])
# Reuse original generated RPC bytes; explicitly bind reviewed implementation
# inputs to new exact source identities, never accept a changed declaration.
cache=json.loads((Path(os.environ['ZIYI_LEGACY_IIG_CACHE'])/'manifest.json').read_text())
replay=R/'tools/legacy-iig.py';s=replay.read_text();line=next(v for v in s.splitlines()if v.startswith('IMPLEMENTATION_OVERRIDE='));old=ast.literal_eval(line.split('=',1)[1]);over=dict(old);review=[]
for row in m['files']:
 p=row['path']
 if p not in cache['inputs']:continue
 assert not row['new']and p in ['iokit/conf/files.arm64','iokit/conf/Makefile.template','iokit/Kernel/IOUserClient.cpp','bsd/conf/Makefile.template','bsd/conf/files.arm64','bsd/kern/bsd_init.c','iokit/Kernel/arm/SweetFramebuffer.cpp','pexpert/arm/pe_serial.c']
 if p in over:assert over[p][1]==row['beforeSHA256'];original=over[p][0]
 else:assert cache['inputs'][p]==row['beforeSHA256'];original=row['beforeSHA256']
 over[p]=(original,row['afterSHA256']);review.append(p)
(O/'legacy-iig-before.py').write_bytes(replay.read_bytes());replay.write_text(s.replace(line,'IMPLEMENTATION_OVERRIDE='+repr(over),1))
(O/'audit.json').write_text(json.dumps(dict(result='G36_EXACT_OVERLAY_STAGED',manifestSHA256=sha((K/'manifest.json').read_bytes()),reviewedIIGImplementationInputs=review,generatedDeclarationsUnchanged=True,phoneOperated=False),indent=2)+'\n')
print('G36_EXACT_OVERLAY_STAGED',len(m['files']))
