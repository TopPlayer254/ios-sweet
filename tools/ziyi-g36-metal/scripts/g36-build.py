#!/usr/bin/env python3
"""Build the real iOS16 plugin/translator/Turnip in a fresh macOS CI checkout.

No image installation, trust injection, publication marker or hardware operation
is performed. The first Cargo resolution is retained, then compilation consumes
that exact lock with --locked --offline. Later reproductions may supply the
retained lock through --cargo-lock (never silently regenerate a supplied lock).
"""
from pathlib import Path
from datetime import datetime, timezone
import argparse, hashlib, importlib.util, json, os, platform, plistlib, re, shutil, subprocess, sys

ROOT=Path(__file__).resolve().parents[1]
ap=argparse.ArgumentParser(description=__doc__)
ap.add_argument('--evidence',type=Path,required=True)
ap.add_argument('--cargo-lock',type=Path)
ap.add_argument('--verify-package-only',action='store_true')
args=ap.parse_args()
E=args.evidence.resolve();E.mkdir(parents=True,exist_ok=False)
def digest(path):
 with Path(path).open('rb')as f:return hashlib.file_digest(f,'sha256').hexdigest()
def write(path,value):
 with Path(path).open('x',encoding='utf-8')as f:json.dump(value,f,indent=2);f.write('\n')
counter=0
def run(label,cmd,cwd=ROOT,env=None,timeout=2400):
 global counter
 counter+=1;prefix=E/('%02d-%s'%(counter,label))
 command=[str(x)for x in cmd]
 started=datetime.now(timezone.utc).isoformat()
 with prefix.with_suffix('.log').open('x',encoding='utf-8')as log:
  q=subprocess.run(command,cwd=cwd,env=env,stdout=log,stderr=subprocess.STDOUT,timeout=timeout)
 write(prefix.with_suffix('.json'),dict(command=command,cwd=str(cwd),startedUtc=started,
       completedUtc=datetime.now(timezone.utc).isoformat(),exitCode=q.returncode))
 if q.returncode:raise RuntimeError(label+' refused; see '+str(prefix.with_suffix('.log')))
 print('G36_METAL_BUILD_STEP_PASS',label,flush=True)
 return prefix.with_suffix('.log').read_text(encoding='utf-8')
def read(cmd):return subprocess.check_output([str(x)for x in cmd],text=True).strip()

manifest=json.loads((ROOT/'source-manifest.json').read_text(encoding='utf-8'))
assert manifest['result']=='G36_METAL_PUBLIC_SOURCE_PACKAGE'
for row in manifest['files']:
 p=ROOT/row['path'];assert p.is_file()and p.stat().st_size==row['bytes']and digest(p)==row['sha256'],row['path']
write(E/'source-package.json',dict(result='G36_SOURCE_PACKAGE_EXACT',files=len(manifest['files']),
       manifestSHA256=digest(ROOT/'source-manifest.json')))
if args.verify_package_only:
 write(E/'result.json',dict(result='G36_METAL_PACKAGE_INTEGRITY_PASS',actualIOSCompile=False,phoneOperated=False))
 raise SystemExit(0)
assert sys.platform=='darwin','Actual userspace compilation requires macOS/Xcode'
assert platform.machine() in ('arm64','x86_64'),'Requires a supported macOS build host; output remains arm64 iOS16'
cache=ROOT/'.cache';cache.mkdir(exist_ok=False)
sdk=read(['xcrun','--sdk','iphoneos','--show-sdk-path'])
write(E/'toolchain.json',dict(xcode=read(['xcodebuild','-version']),sdk=sdk,
       sdkVersion=read(['xcrun','--sdk','iphoneos','--show-sdk-version']),
       clang=read(['xcrun','--sdk','iphoneos','clang','--version']),
       rust=read(['rustup','run','1.98.0','rustc','--version']),
       host=read(['sw_vers']),machine=platform.machine(),minimumIOS='16.0'))
def clone(name,url,revision,path):
 path.mkdir(parents=True,exist_ok=False)
 run(name+'-git-init',['git','init','-q',path])
 run(name+'-git-config',['git','-C',path,'config','core.autocrlf','false'])
 run(name+'-git-remote',['git','-C',path,'remote','add','origin',url])
 run(name+'-git-fetch',['git','-c','http.version=HTTP/1.1','-C',path,'fetch','--depth=1','origin',revision],timeout=900)
 run(name+'-git-checkout',['git','-C',path,'checkout','--detach','FETCH_HEAD'],timeout=900)
 assert read(['git','-C',path,'rev-parse','HEAD'])==revision
 assert not read(['git','-C',path,'status','--porcelain','--untracked-files=all'])

mesa=cache/'mesa-work';translator=cache/'gpu-reference/metal2vulkan'
clone('mesa','https://chromium.googlesource.com/external/gitlab.freedesktop.org/mesa/mesa',
      '85fda3b36405bcaea8bffc64aa4f2651dc90770d',mesa)
clone('translator','https://github.com/steelbrain/metal2vulkan.git',
      '624bab3918de5b978e1101517abca2b4fa426565',translator)
identity=importlib.util.spec_from_file_location('g36_patch_identity',ROOT/'scripts/mesa_patch_identity.py')
module=importlib.util.module_from_spec(identity);identity.loader.exec_module(module)
pins=json.loads((ROOT/'scripts/data/adreno-compiler-inputs.json').read_text())
assert len(pins['patches'])==25
for number,name in enumerate(pins['patches']):run('mesa-patch-%02d'%number,['git','-C',mesa,'apply',ROOT/name])
module.validate_recorded_patches(ROOT,mesa,pins)
write(E/'mesa-patches.json',dict(result='G36_MESA_PATCH_INVERSE_EXACT',base=pins['mesa']['commit'],
 patches=[dict(path=n,sha256=digest(ROOT/n))for n in pins['patches']],
 sourceDiffSHA256=hashlib.sha256(subprocess.check_output(['git','-C',mesa,'diff','HEAD','--binary'])).hexdigest()))

venv=cache/'mesa-venv'
run('python-venv',[sys.executable,'-m','venv',venv])
run('python-dependencies',[venv/'bin/pip','install','meson==1.9.2','mako==1.3.10','packaging==25.0','pyyaml==6.0.3','ply==3.11'])
run('python-dependency-record',[venv/'bin/pip','freeze','--all'])
env=dict(os.environ)
llvm_prefix=read(['brew','--prefix','llvm@21'])
bison_prefix=read(['brew','--prefix','bison'])
flex_prefix=read(['brew','--prefix','flex'])
env['PATH']=':'.join([str(venv/'bin'),llvm_prefix+'/bin',bison_prefix+'/bin',flex_prefix+'/bin',env['PATH']])
env['CARGO_HOME']=str(cache/'cargo-home')
env['UNIXNU_RECORD_HASHES']='1'
env['IPHONEOS_DEPLOYMENT_TARGET']='16.0'
env['LLVM_CONFIG']=llvm_prefix+'/bin/llvm-config'
write(E/'build-environment.json',{k:env[k]for k in ['CARGO_HOME','UNIXNU_RECORD_HASHES','IPHONEOS_DEPLOYMENT_TARGET','LLVM_CONFIG']})
run('policy-host-compile',['xcrun','clang','-std=c11','-O1','-g','-Wall','-Wextra','-Werror',
    '-fsanitize=address,undefined','-I',ROOT/'drivers/AdrenoMetal',ROOT/'test_metal_policy.c','-o',E/'metal-policy'])
run('policy-host-run',[E/'metal-policy'])
run('test-policy-host-compile',['xcrun','clang','-std=c11','-O1','-g','-Wall','-Wextra','-Werror',
    '-fsanitize=address,undefined','-DZIYI_GPU_BUDDY_TEST=1','-I',ROOT/'drivers/AdrenoMetal',ROOT/'test_metal_policy.c','-o',E/'metal-test-policy'])
run('test-policy-host-run',[E/'metal-test-policy'])

# Manifest generation applies, then inversely checks all translator patches.
# It assembles the two exact AIR fixtures, but never executes them on a GPU.
run('bridge-manifest',[sys.executable,ROOT/'scripts/build-adreno-metal-bridge.py','--target','ios','--manifest-only'],env=env)
cargo_manifest=ROOT/'build/adreno-metal-bridge/Cargo.toml';lock=cargo_manifest.parent/'Cargo.lock'
assert not lock.exists()
if args.cargo_lock:
 assert args.cargo_lock.is_file();shutil.copyfile(args.cargo_lock,lock)
 lock_origin='supplied retained lock, no regeneration'
else:
 run('cargo-generate-lock',['cargo','+1.98.0','generate-lockfile','--manifest-path',cargo_manifest],env=env)
 lock_origin='first resolution from pinned source manifests; exact output retained'
assert lock.is_file()
shutil.copyfile(lock,E/'Cargo.lock')
# metadata is intentionally unfiltered so its dependency inventory covers the
# complete retained lock. Fetch that same graph before entering offline mode.
run('cargo-fetch-locked',['cargo','+1.98.0','fetch','--locked','--manifest-path',cargo_manifest],env=env)
assert digest(lock)==digest(E/'Cargo.lock')
metadata_cmd=['cargo','+1.98.0','metadata','--locked','--offline','--format-version','1','--manifest-path',str(cargo_manifest)]
metadata_q=subprocess.run(metadata_cmd,cwd=ROOT,env=env,capture_output=True,text=True,timeout=300)
(E/'cargo-metadata.stderr').write_bytes(metadata_q.stderr.encode())
(E/'cargo-metadata.stdout.json').write_bytes(metadata_q.stdout.encode())
assert metadata_q.returncode==0,metadata_q.stderr
dependency_metadata=json.loads(metadata_q.stdout)
write(E/'cargo-dependencies.json',dict(lockSHA256=digest(lock),lockOrigin=lock_origin,
 packages=[{k:p.get(k)for k in ['name','version','source','license']}for p in dependency_metadata['packages']]))

run('native-header-closure',[sys.executable,ROOT/'scripts/check-native-header-closure.py','--out',E/'native-header-closure'],env=env)
run('turnip-ios',[sys.executable,ROOT/'scripts/build-turnip-darwin.py','--target','ios',
    '--abi-directory',ROOT/'drivers/AdrenoZiyi'],env=env)
compiler=shutil.which('glslangValidator',path=env['PATH'])or shutil.which('glslang',path=env['PATH'])
assert compiler,'A real GLSL-to-SPIR-V compiler is required'
run('metal-plugin-ios',[sys.executable,ROOT/'scripts/build-adreno-metal-plugin.py',
    '--gpu-abi-dir','drivers/AdrenoZiyi','--turnip-replay','off','--scanout-copy','off',
    '--quartzcore-display-state','off','--turnip-debug','sysmem,noubwc,nobin,nolrz','--iosurface-shadow','--gpu-buddy-test','--shader-compiler',compiler],env=env)
assert digest(lock)==digest(E/'Cargo.lock'),'The compilation changed the retained Cargo.lock'

bundle=ROOT/'build/adreno-metal-plugin/NativeAdrenoMetal.bundle'
exe=bundle/'NativeAdrenoMetal';vulkan=bundle/'libvulkan_freedreno.dylib'
assert exe.is_file()and vulkan.is_file()
trust=json.loads((bundle.parent/'trust.json').read_text())
assert not trust['publication_marker_created']and not trust['installed_on_phone']
info=plistlib.loads((bundle/'Info.plist').read_bytes());assert info['MinimumOSVersion']=='16.0'
write(E/'bundle-info.json',info)
for name,p in [('plugin',exe),('turnip',vulkan)]:
 hdr=p.read_bytes()[:16];assert int.from_bytes(hdr[:4],'little')==0xfeedfacf
 assert int.from_bytes(hdr[4:8],'little')==0x100000c
 assert int.from_bytes(hdr[8:12],'little')&0xffffff==0
 load=run(name+'-load-commands',['xcrun','otool','-l',p])
 blocks=re.findall(r'cmd LC_BUILD_VERSION\s+(.*?)(?=Load command|$)',load,re.S)
 assert len(blocks)==1 and re.search(r'platform\s+(?:2|IOS)\b',blocks[0])and re.search(r'minos\s+16\.0\b',blocks[0]),name
 deps=run(name+'-dependencies',['xcrun','otool','-L',p])
 assert '/opt/homebrew'not in deps and '/usr/local/opt'not in deps,'Host runtime dependency in iOS binary'
 run(name+'-codesign-verify',['codesign','--verify','--strict',p])
symbols=run('turnip-exports',['xcrun','nm','-gU',vulkan]);assert ' T _vk_icdGetInstanceProcAddr'in symbols
assert not any(p.name=='NativeAdrenoMetal.publish'for p in bundle.rglob('*'))
deliver=E/'deliverables';deliver.mkdir()
shutil.copytree(bundle,deliver/bundle.name)
shutil.copyfile(bundle.parent/'trust.json',deliver/'trust.json')
for rel in ['build/adreno-metal-bridge/build-ios.log','.cache/mesa-tu-ios-build.log','.cache/mesa-tu-ios-configure.log',
            'build/mesa-tu-ios/builtin-build-profile.json']:
 p=ROOT/rel
 if p.is_file():shutil.copyfile(p,E/Path(rel).name)
write(E/'result.json',dict(result='G36_REAL_IOS16_METAL_TURNIP_BUILD_PASS',createdUtc=datetime.now(timezone.utc).isoformat(),
 sourceManifestSHA256=digest(ROOT/'source-manifest.json'),CargoLockSHA256=digest(lock),
 pluginSHA256=digest(exe),TurnipSHA256=digest(vulkan),trust=trust,
 actualObjectiveCCompile=True,actualRustBridgeCompile=True,actualTurnipCompile=True,
 minimumIOS='16.0',A740Replay=False,privateQuartzCorePatching=False,
 installedOnPhone=False,MetalPublished=False,nativeGPUAPITest=False,acceleratedUIProven=False,
 remaining='Kernel BO/map/submit/fence ABI and iOS16 runtime/IOSurface/display qualification'))
print('G36_REAL_IOS16_METAL_TURNIP_BUILD_PASS; no native hardware claim',flush=True)
