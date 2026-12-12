"""Create-only source manifest; never changes the original app or shared header."""
from pathlib import Path
import hashlib,json
P=Path(__file__).resolve().parent
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
assert (P/'GPUStatus.h').read_bytes()==(P.parent/'gpu-diagnostics-20261211/GPUStatus.h').read_bytes()
names=['main.m','Registry.h','Registry.m','GPUStatus.h','Registrar.m','BuddyCheck.c','BuddyCheck.h',
 'BuddyShaders.metal','build-macos.py','launchd.plist','registrar-entitlements.plist','README.md',
 'test_checker.c','test_status.c','PathPolicy.c','PathPolicy.h','test_path_policy.c','validate-source.py','freeze-source.py']
sources=[P/n for n in names]+[f for f in sorted((P/'Assets.xcassets').rglob('*'))if f.is_file()]
base=P.parent/'gpu-buddy-20261203'
manifest=dict(schema='GPD_APP_SOURCE_2',files=[dict(path=f.relative_to(P).as_posix(),bytes=f.stat().st_size,sha256=sha(f))for f in sources],
 originalBaseFiles={n:sha(base/n)for n in ['main.m','BuddyCheck.c','BuddyCheck.h','BuddyShaders.metal','build-macos.py']},
 validation=dict(path='validation-v1/result.json',sha256=sha(P/'validation-v1/result.json'),actualIOSCompile=False),
 readOnlyDiscovery={n:sha(P/n/'report.json')for n in ['target-cache-discovery','target-container-discovery']},
 phoneOperated=False,actualIOSCompile=False,actualIOSSigning=False,nativeRegistrationProven=False)
with (P/'source-manifest.json').open('x',encoding='utf-8')as f:json.dump(manifest,f,indent=2);f.write('\n')
print('GPU_BUDDY_SOURCE_FROZEN',len(sources),sha(P/'source-manifest.json'))
