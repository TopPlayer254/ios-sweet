"""Bind diagnostics to fresh exact source and the actual linked ARM64 kernel."""
from pathlib import Path
import argparse,hashlib,importlib.util,json,struct

def main():
 p=argparse.ArgumentParser();p.add_argument('--package',type=Path,required=True);p.add_argument('--xnu',type=Path,required=True);p.add_argument('--kernel',type=Path,required=True);p.add_argument('--out',type=Path,required=True);a=p.parse_args()
 O=a.out.resolve();O.mkdir(parents=True,exist_ok=False);K=a.package.resolve();X=a.xnu.resolve();sha=lambda b:hashlib.sha256(b).hexdigest()
 m=json.loads((K/'manifest.json').read_bytes());changed={v['path']:v for v in m['files']}
 names=['iokit/Kernel/GPUStatus.h','iokit/Kernel/ZiyiGPUHud.h','iokit/Kernel/ZiyiRuntimeXnu.cpp','iokit/Kernel/ZiyiRuntimeService.cpp','iokit/Kernel/arm/SweetFramebuffer.cpp','pexpert/arm/pe_serial.c','bsd/dev/ziyi_g36_assets/assets.c','bsd/dev/ziyi_g36_assets/assets_adt.c','bsd/dev/ziyi_g24_native.inc'];sources={}
 for n in names:
  b=(X/n).read_bytes();assert sha(b)==changed[n]['afterSHA256'];sources[n]=sha(b)
 native=(X/names[-1]).read_text();runtime=(X/names[2]).read_text();adt=(X/names[-2]).read_text()
 assert 'const struct zrb_device_facts f={0x06060201,1572864,0,0x1fffffffff000ull,15,0,0,0};'in native
 assert 'uint32_t actual[5]={},expected[5]={(uint32_t)f->uche_trap_base,(uint32_t)(f->uche_trap_base>>32),0x814,4,0x24};'in runtime
 assert 'if(!error&&matches!=31)error=4;'in runtime
 handoff=runtime.split('extern "C" int ziyi_gpu_runtime_handoff(',1)[1].split('extern "C" int ziyi_gpu_runtime_ready(',1)[0]
 assert '__atomic_store_n(&backendPrepared,1,__ATOMIC_RELEASE)'in handoff and '__atomic_store_n(&runtimeReady,1,'not in handoff
 setter=runtime.split('extern "C" int ziyi_gpu_runtime_set_device_info(',1)[1].split('extern "C" void ziyi_gpu_diag_boot(',1)[0]
 assert setter.index('matches!=31')<setter.index('if(ok){deviceFacts=*f;')<setter.index('__atomic_store_n(&runtimeReady,1u,')
 authorize=adt.split('static int delivery_authorize(',1)[1].split('static int delivery_publish(',1)[0]
 approve=adt.split('static int board_approve(',1)[1].split('static int assets_board_return(',1)[0]
 assert 'ziyi_gpu_runtime_ready'not in authorize+approve and 'current_proc()!=initproc'in approve and 'ziyi_gpu_assets_current_root_valid()'in approve
 spec=importlib.util.spec_from_file_location('g37_macho',K/'backend-audit/macho_exec.py');parser=importlib.util.module_from_spec(spec);spec.loader.exec_module(parser)
 raw=a.kernel.read_bytes();parsed=parser.text_symbols(raw);symbols=parsed['symbols']
 def body(name):
  e=symbols[name];assert len({(r['address'],r['section'])for r in e})==1;v=e[0];s=parsed['sections'][v['section']];end=min([at for at in parsed['addresses'][v['section']]if at>v['address']]or[s['address']+s['bytes']]);start=s['offset']+v['address']-s['address'];return v['address'],raw[start:start+end-v['address']]
 def calls(caller,callee):
  at,b=body(caller);dest=symbols[callee][0]['address'];out=[]
  for off in range(0,len(b)-3,4):
   w=struct.unpack_from('<I',b,off)[0]
   if w&0xfc000000==0x94000000:
    n=w&0x3ffffff
    if at+off+4*((n^0x2000000)-0x2000000)==dest:out.append(at+off)
  return out
 witnesses={}
 for n in ['_ziyi_gpu_diag_boot','_ziyi_gpu_diag_publication','_ziyi_gpu_diag_published','_ziyi_gpu_diag_frame','_ziyi_gpu_diag_snapshot','_ziyi_gpu_diag_facts','_ziyi_gpu_diag_app','_ziyi_gpu_diag_publish_snapshot','_ziyi_gpu_runtime_set_device_info']:
  at,b=body(n);assert len(b)>=16;witnesses[n]=dict(address=at,bytes=len(b),sha256=sha(b))
 fb=[n for n in symbols if 'AppleCLCD'in n and 'vsyncFired'in n];assert len(fb)==1,fb
 edges={target:calls(fb[0],target)for target in ['_ziyi_gpu_diag_frame','_ziyi_gpu_diag_snapshot','_ziyi_gpu_diag_publish_snapshot']};assert all(edges.values()),edges
 (O/'audit.json').write_text(json.dumps(dict(result='G37_EXACT_DIAGNOSTICS_SOURCE_AND_LINK_PASS',kernelSHA256=sha(raw),manifestSHA256=sha((K/'manifest.json').read_bytes()),sources=sources,witnesses=witnesses,framebufferCaller=fb[0],actualCalls=edges,strictReadinessSourceChecked=True,independentInstallSourceChecked=True,nativeExecution=False,appRegistered=False,MetalPublished=False,acceleratedUI=False,phoneOperated=False),indent=2)+'\n')
 print('G37_EXACT_DIAGNOSTICS_SOURCE_AND_LINK_PASS')
if __name__=='__main__':main()
