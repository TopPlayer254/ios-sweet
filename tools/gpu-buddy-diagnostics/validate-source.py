"""Source/plist checks and C fixtures. Explicitly not an iOS SDK or native result."""
from pathlib import Path
import argparse,hashlib,json,os,plistlib,subprocess
P=Path(__file__).resolve().parent;R=P.parents[2]
ap=argparse.ArgumentParser();ap.add_argument('--out',type=Path,required=True)
ap.add_argument('--cc',type=Path,default=R/'upstream/Mu-Silicium/.tools-m3/llvm-mingw-20260616-ucrt-x86_64/bin/clang.exe')
a=ap.parse_args();O=a.out.resolve();O.mkdir(parents=True,exist_ok=False)
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
env=os.environ.copy();env['PATH']=str(a.cc.resolve().parent)+os.pathsep+env['PATH']
logs=[]
for name,sources in [('checker',['test_checker.c','BuddyCheck.c']),('status',['test_status.c']),('path-policy',['test_path_policy.c','PathPolicy.c'])]:
 exe=O/(name+'.exe');cmd=[str(a.cc),'-std=c11','-O2','-Wall','-Wextra','-Werror','-I',str(P),*[str(P/s)for s in sources],'-o',str(exe)]
 q=subprocess.run(cmd,capture_output=True,text=True,env=env);(O/(name+'-compile.log')).write_text(q.stdout+q.stderr)
 assert q.returncode==0,q.stdout+q.stderr
 q=subprocess.run([str(exe)],capture_output=True,text=True,env=env);(O/(name+'.log')).write_text(q.stdout+q.stderr)
 assert q.returncode==0,q.stdout+q.stderr;logs.append(q.stdout.strip())
launch=plistlib.loads((P/'launchd.plist').read_bytes())
assert launch['ProgramArguments']==['/usr/libexec/ziyi-gpu-buddy-register-20261211'] and launch['RunAtLoad'] is True
assert 'KeepAlive' not in launch and launch['UserName']=='root'
assert launch['StandardOutPath']==launch['StandardErrorPath']=='/dev/console'
ent=plistlib.loads((P/'registrar-entitlements.plist').read_bytes())
assert ent['com.apple.private.mobileinstall.allowedSPI']==['InstallForLaunchServices']
assert not any(x in ent for x in ['com.apple.lsapplicationworkspace.rebuildappdatabases','com.apple.frontboard.shutdown','com.apple.private.MobileContainerManager.delete'])
assert len('/Applications/GPUBuddy-g36-12345678.app')==39
assert (P/'GPUStatus.h').read_bytes()==(P.parent/'gpu-diagnostics-20261211/GPUStatus.h').read_bytes(),'Restage shared contract before freezing source'
for f in ['build-macos.py','validate-source.py']:compile((P/f).read_bytes(),str(P/f),'exec')
result=dict(result='GPU_BUDDY_SOURCE_AND_C_FIXTURES_PASS',logs=logs,sourceContractSHA256=sha(P/'GPUStatus.h'),
 actualIOSCompile=False,actualIOSSigning=False,registrationNativeProven=False,phoneOperated=False)
(O/'result.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result))
