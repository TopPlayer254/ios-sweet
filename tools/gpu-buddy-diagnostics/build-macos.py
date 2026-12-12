"""Build/sign the actual iOS16 arm64 app and one-shot registrar; no installation."""
from pathlib import Path
import argparse,hashlib,json,platform,plistlib,subprocess,zipfile
P=Path(__file__).resolve().parent
ap=argparse.ArgumentParser()
ap.add_argument('--out',type=Path,required=True)
ap.add_argument('--sign',default='-',help='codesign identity; default ad-hoc, never an Apple identity claim')
a=ap.parse_args()
assert platform.system()=='Darwin','Requires actual Apple SDK/compiler; no substitute host success'
O=a.out.resolve();O.mkdir(parents=True,exist_ok=False)
app=O/'Payload/GPUBuddy.app';app.mkdir(parents=True)
commands=[]
def run(name,args):
 args=list(map(str,args));q=subprocess.run(args,capture_output=True,text=True,timeout=300)
 (O/(name+'.log')).write_bytes((q.stdout+q.stderr).encode())
 commands.append(dict(label=name,argv=args,exitCode=q.returncode))
 assert q.returncode==0,(name,q.stdout,q.stderr)
 return q.stdout.strip()
def sha(path):return hashlib.sha256(path.read_bytes()).hexdigest()
manifest=json.loads((P/'source-manifest.json').read_text())
assert manifest['schema']=='GPD_APP_SOURCE_2'
for row in manifest['files']:
 f=P/row['path'];assert f.is_file() and f.stat().st_size==row['bytes'] and sha(f)==row['sha256'],row
sdk=run('sdk',['xcrun','--sdk','iphoneos','--show-sdk-path']);assert Path(sdk).is_dir()
run('xcode-version',['xcodebuild','-version'])
run('sdk-version',['xcrun','--sdk','iphoneos','--show-sdk-version'])
run('metal',['xcrun','--sdk','iphoneos','metal','-target','air64-apple-ios16.0','-std=ios-metal2.3','-c',P/'BuddyShaders.metal','-o',O/'BuddyShaders.air'])
run('metallib',['xcrun','--sdk','iphoneos','metallib',O/'BuddyShaders.air','-o',app/'default.metallib'])
common=['xcrun','--sdk','iphoneos','clang','-target','arm64-apple-ios16.0','-isysroot',sdk,
 '-fobjc-arc','-fblocks','-O2','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations','-I',P]
run('compile-app',common+[P/'main.m',P/'Registry.m',P/'BuddyCheck.c','-framework','UIKit',
 '-framework','Foundation','-framework','Metal','-framework','QuartzCore','-framework','CoreGraphics','-o',app/'GPUBuddy'])
registrar=O/'GPUBuddyRegistrar'
run('compile-registrar',common+[P/'Registrar.m',P/'Registry.m',P/'PathPolicy.c','-framework','Foundation','-o',registrar])
info=dict(CFBundleIdentifier='org.ziyi.GPUBuddy',CFBundleExecutable='GPUBuddy',CFBundleName='GPU Buddy',
 CFBundleDisplayName='GPU Buddy',CFBundlePackageType='APPL',CFBundleShortVersionString='0.2',CFBundleVersion='2',
 MinimumOSVersion='16.0',LSRequiresIPhoneOS=True,UIDeviceFamily=[1],
 UISupportedInterfaceOrientations=['UIInterfaceOrientationPortrait'],UIFileSharingEnabled=True,
 UILaunchScreen={},CFBundleDevelopmentRegion='en')
partial=O/'asset-info.plist'
run('icons',['xcrun','--sdk','iphoneos','actool',P/'Assets.xcassets','--compile',app,'--platform','iphoneos',
 '--minimum-deployment-target','16.0','--target-device','iphone','--app-icon','AppIcon','--output-partial-info-plist',partial])
info.update(plistlib.loads(partial.read_bytes()));(app/'Info.plist').write_bytes(plistlib.dumps(info))
appent=O/'app-entitlements.plist';appent.write_bytes(plistlib.dumps({'get-task-allow':True}))
regent=O/'registrar-entitlements.plist';regent.write_bytes((P/'registrar-entitlements.plist').read_bytes())
run('sign-registrar',['codesign','--force','--sign',a.sign,'--entitlements',regent,registrar])
run('verify-registrar',['codesign','--verify','--strict',registrar])
run('registrar-entitlements',['codesign','-d','--entitlements',':-',registrar])
# Nothing inside the app may change after this signature/pin computation.
run('sign-app',['codesign','--force','--sign',a.sign,'--entitlements',appent,app])
run('verify-app',['codesign','--verify','--strict',app])
run('app-entitlements',['codesign','-d','--entitlements',':-',app])
for label,binary in [('app',app/'GPUBuddy'),('registrar',registrar)]:
 run(label+'-architecture',['lipo','-verify_arch','arm64',binary])
 run(label+'-macho',['otool','-l',binary])
(O/'launchd.plist').write_bytes((P/'launchd.plist').read_bytes())
with zipfile.ZipFile(O/'GPUBuddy.ipa','w',zipfile.ZIP_DEFLATED)as z:
 for f in sorted(app.rglob('*')):
  if f.is_file():z.write(f,f.relative_to(O).as_posix())
files={str(f.relative_to(O)):sha(f)for f in sorted(O.rglob('*'))if f.is_file()}
(O/'build.json').write_text(json.dumps(dict(result='GPU_BUDDY_IOS16_APP_AND_REGISTRAR_BUILT',
 commands=commands,files=files,sourceManifestSHA256=sha(P/'source-manifest.json'),
 executableSHA256=sha(app/'GPUBuddy'),infoSHA256=sha(app/'Info.plist'),registrarSHA256=sha(registrar),
 signingIdentity=a.sign,adHocSigning=a.sign=='-',appInstalled=False,registrationNativeProven=False,
 nativeMetalTestRun=False,hardwareBackendProven=False,SpringBoardAccelerationProven=False),indent=2)+'\n')
print('GPU_BUDDY_IOS16_APP_AND_REGISTRAR_BUILT',flush=True)
