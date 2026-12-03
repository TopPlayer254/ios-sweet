"""Build a real iOS16 app and Metal library. Does not install or launch it."""
from pathlib import Path
import argparse,hashlib,json,platform,plistlib,subprocess,zipfile
P=Path(__file__).resolve().parent
ap=argparse.ArgumentParser();ap.add_argument('--out',type=Path,required=True);a=ap.parse_args()
assert platform.system()=='Darwin','Requires real Apple SDK/compiler; no substitute success'
O=a.out.resolve();O.mkdir(parents=True,exist_ok=False);app=O/'Payload/GPUBuddy.app';app.mkdir(parents=True)
commands=[]
def run(name,args):
 q=subprocess.run(list(map(str,args)),capture_output=True,text=True);(O/(name+'.log')).write_bytes((q.stdout+q.stderr).encode());commands.append(list(map(str,args)))
 assert q.returncode==0,(name,q.stdout,q.stderr)
 return q.stdout.strip()
sdk=run('sdk',['xcrun','--sdk','iphoneos','--show-sdk-path']);assert Path(sdk).is_dir()
run('metal',['xcrun','--sdk','iphoneos','metal','-target','air64-apple-ios16.0','-std=ios-metal2.3','-c',P/'BuddyShaders.metal','-o',O/'BuddyShaders.air'])
run('metallib',['xcrun','--sdk','iphoneos','metallib',O/'BuddyShaders.air','-o',app/'default.metallib'])
run('compile',['xcrun','--sdk','iphoneos','clang','-target','arm64-apple-ios16.0','-isysroot',sdk,'-fobjc-arc','-fblocks','-O2','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations',
 P/'main.m',P/'BuddyCheck.c','-framework','UIKit','-framework','Foundation','-framework','Metal','-framework','QuartzCore','-framework','CoreGraphics','-o',app/'GPUBuddy'])
info=dict(CFBundleIdentifier='org.ziyi.GPUBuddy',CFBundleExecutable='GPUBuddy',CFBundleName='GPU Buddy',CFBundleDisplayName='GPU Buddy',
 CFBundlePackageType='APPL',CFBundleShortVersionString='0.1',CFBundleVersion='1',MinimumOSVersion='16.0',LSRequiresIPhoneOS=True,
 UIDeviceFamily=[1],UISupportedInterfaceOrientations=['UIInterfaceOrientationPortrait'],UIFileSharingEnabled=True,
 UILaunchScreen={},CFBundleDevelopmentRegion='en')
partial=O/'asset-info.plist'
run('icons',['xcrun','--sdk','iphoneos','actool',P/'Assets.xcassets','--compile',app,'--platform','iphoneos','--minimum-deployment-target','16.0','--target-device','iphone','--app-icon','AppIcon','--output-partial-info-plist',partial])
info.update(plistlib.loads(partial.read_bytes()));(app/'Info.plist').write_bytes(plistlib.dumps(info))
ent=O/'entitlements.plist';ent.write_bytes(plistlib.dumps({'get-task-allow':True}))
run('sign',['codesign','--force','--sign','-','--entitlements',ent,app]);run('verify-sign',['codesign','--verify','--strict',app])
run('macho',['otool','-l',app/'GPUBuddy'])
with zipfile.ZipFile(O/'GPUBuddy.ipa','w',zipfile.ZIP_DEFLATED)as z:
 for f in app.rglob('*'):
  if f.is_file():z.write(f,f.relative_to(O).as_posix())
files={str(f.relative_to(O)):hashlib.sha256(f.read_bytes()).hexdigest()for f in O.rglob('*')if f.is_file()}
(O/'build.json').write_bytes((json.dumps(dict(result='GPU_BUDDY_IOS16_APP_BUILT',commands=commands,files=files,appInstalled=False,
 nativeMetalTestRun=False,hardwareBackendProven=False,SpringBoardAccelerationProven=False),indent=2)+'\n').encode())
print('GPU_BUDDY_IOS16_APP_BUILT',flush=True)
