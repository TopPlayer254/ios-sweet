"""Portable tests of the actual bounded HUD and extracted console, with OS peers."""
from pathlib import Path
import argparse,hashlib,json,os,subprocess,shutil

def main():
 p=argparse.ArgumentParser();p.add_argument('--source-root',type=Path,required=True);p.add_argument('--fixtures',type=Path,required=True);p.add_argument('--out',type=Path,required=True);p.add_argument('--cc',default='cc');a=p.parse_args()
 O=a.out.resolve();O.mkdir(parents=True,exist_ok=False);X=a.source_root.resolve();F=a.fixtures.resolve();env=dict(os.environ)
 cc=Path(a.cc)
 if cc.is_file():env['PATH']=str(cc.resolve().parent)+os.pathsep+env['PATH']
 cxx=str(cc.with_name(cc.name.replace('clang','clang++')))if 'clang'in cc.name else str(cc.with_name('c++'))
 if not cc.is_file():cxx=shutil.which('clang++')if cc.name=='clang'else shutil.which('c++')
 assert cxx
 def run(cmd,name):
  q=subprocess.run(list(map(str,cmd)),capture_output=True,env=env);(O/(name+'.log')).write_bytes(q.stdout+q.stderr);assert not q.returncode,(name,q.stdout,q.stderr)
 serial=(X/'pexpert/arm/pe_serial.c').read_text();fb=(X/'iokit/Kernel/arm/SweetFramebuffer.cpp').read_text()
 timer=fb.split('AppleCLCD::vsyncFired(OSObject *owner,IOTimerEventSource *sender)',1)[1].split('AppleCLCD::addClient',1)[0]
 assert timer.index('IOLockUnlock(fb->fLock);',timer.index('if(fb->fDirty'))<timer.index('ziyi_gpu_diag_snapshot')
 assert timer.index('fb->armVsync(sender);return;')<timer.index('ziyi_gpu_diag_snapshot')
 assert timer.count('ziyi_gpu_diag_publish_snapshot()')==1
 assert 'zgh_due(&fb->fHudPaintClock,hud_ns,500000000ULL)'in timer
 assert 'zgh_due(&fb->fHudPublishClock,hud_ns,1000000000ULL)'in timer
 assert serial.index('!zs_console_region(')<serial.index('fbcon_height=288;')<serial.index('ml_io_map_wcomb(reg[0], reg[1])')
 assert 'hud_assets==1&&zgh_geometry(fWidth,fHeight,fRowBytes,fLogStripPixels)'in fb
 console=serial.split('extern unsigned char iso_font[256 * 16];',1)[1].split('#if HIBERNATION',1)[0]
 inputs=[X/'iokit/Kernel/ZiyiGPUHud.h',X/'iokit/Kernel/GPUStatus.h',X/'pexpert/arm/pe_serial.c',X/'iokit/Kernel/arm/SweetFramebuffer.cpp']
 inputs += [F/n for n in ['test_hud.c','test_console_prefix.inc','test_console_suffix.inc','ziyi_log_strip.h']]
 before={str(v):hashlib.sha256(v.read_bytes()).hexdigest()for v in inputs}
 inc=O/'include/pexpert/arm64';inc.mkdir(parents=True);shutil.copyfile(F/'ziyi_log_strip.h',inc/'ziyi_log_strip.h')
 (O/'console.c').write_text((F/'test_console_prefix.inc').read_text()+console+(F/'test_console_suffix.inc').read_text())
 for name,compiler,std,src in [('hud-c',a.cc,'c11',F/'test_hud.c'),('hud-cpp',cxx,'c++17',F/'test_hud.c'),('console',a.cc,'c11',O/'console.c')]:
  exe=O/(name+('.exe'if os.name=='nt'else''));cmd=[compiler,'-std='+std,'-O1','-g','-Wall','-Wextra','-Werror','-fsanitize=address,undefined']
  if name=='hud-cpp':cmd+=['-x','c++']
  cmd+=['-I'+str(X/'iokit/Kernel'),'-I'+str(O/'include'),src,'-o',exe]
  run(cmd,name+'-compile');run([exe],name+'-run')
 assert before=={str(v):hashlib.sha256(v.read_bytes()).hexdigest()for v in inputs}
 (O/'result.json').write_text(json.dumps(dict(result='G37_ACTUAL_HUD_AND_CONSOLE_HOST_PASS',inputs=before,sanitizers=['address','undefined'],tests=['C11 HUD','C++17 HUD','actual console flood6000/guards/legacy/geometry'],OSPeers=True,targetCompile=False,nativeExecution=False,phoneOperated=False),indent=2)+'\n')
 print('G37_ACTUAL_HUD_AND_CONSOLE_HOST_PASS')
if __name__=='__main__':main()
