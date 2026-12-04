"""Compile and execute the actual runtime core under ASAN/UBSAN."""
from pathlib import Path
import argparse,hashlib,json,os,subprocess
P=Path(__file__).resolve().parent;R=P.parents[3]
ap=argparse.ArgumentParser();ap.add_argument('--out',type=Path,required=True);ap.add_argument('--cc',default=str(R/'upstream/Mu-Silicium/.tools-m3/llvm-mingw-20260616-ucrt-x86_64/bin/clang.exe'));a=ap.parse_args()
O=a.out.resolve();O.mkdir(parents=True,exist_ok=False);cc=Path(a.cc);env=dict(os.environ)
if cc.is_file():env['PATH']=str(cc.resolve().parent)+os.pathsep+env['PATH']
exe=O/'runtime.exe'
for name,args in [('compile',[a.cc,'-O1','-g','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',P/'ZiyiRuntimeCore.c',P/'test_runtime.c','-o',exe]),('run',[exe])]:
 q=subprocess.run(list(map(str,args)),capture_output=True,text=True,env=env);(O/(name+'.log')).write_bytes((q.stdout+q.stderr).encode());assert q.returncode==0,q.stdout+q.stderr
inputs=[P/'ZiyiRuntimeBoot.h',P/'ZiyiRuntimeCore.h',P/'ZiyiRuntimeCore.c',P/'test_runtime.c',P/'run_host.py']
(O/'audit.json').write_bytes((json.dumps(dict(result='ZRB_ACTUAL_CORE_HOST_PASS',sources={str(p.relative_to(R)):hashlib.sha256(p.read_bytes()).hexdigest()for p in inputs},nativeExecution=False,hardwareQualified=False,MetalPublished=False,linkedInKernel=False,phoneOperated=False),indent=2)+'\n').encode())
print('ZRB_ACTUAL_CORE_HOST_PASS')
