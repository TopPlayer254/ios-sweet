"""Check the actual G36 kernel source closure and pre-PID1 delivery edge."""
from pathlib import Path
import hashlib,importlib.util,json,os,struct
R=Path.cwd();K=R/'tools/ziyi-g36-runtime';X=R/'dxb/xnu';O=R/'u1-evidence/g36-overlay';O.mkdir(exist_ok=False)
sha=lambda b:hashlib.sha256(b).hexdigest();m=json.loads((K/'manifest.json').read_bytes());changes={v['path']:v for v in m['files']};rows=[]
for p,digest in m['baselineSourcePins'].items():
 expected=changes[p]['afterSHA256']if p in changes else digest
 b=(X/p).read_bytes();assert sha(b)==expected,('G35 baseline source changed',p)
 rows.append(dict(path=p,sha256=sha(b),unchanged=p not in changes))
for row in m['files']:
 b=(X/row['path']).read_bytes();assert sha(b)==row['afterSHA256'],row['path']
 dest=O/'sources'/row['path'];dest.parent.mkdir(parents=True,exist_ok=True);dest.write_bytes(b)
 if not row['new']:assert sha((K/'before'/row['path']).read_bytes())==row['beforeSHA256']
init=(X/'bsd/kern/bsd_init.c').read_text();hook=m['bootHook'];assert init.count(hook)==1
assert sha(init.replace(hook,'',1).encode())==changes['bsd/kern/bsd_init.c']['beforeSHA256']
assert init.index(hook)<init.index('\tload_init_program(p);')
assert'NativeAdrenoRing.cpo_CFLAGS_ADD += -DNATIVE_ADRENO_RING_DISABLE_PROFILING=1'in(X/'iokit/conf/Makefile.template').read_text()
for unit in m['cTranslationUnits']+m['cppTranslationUnits']:assert(X/'iokit/conf/files.arm64').read_text().count('iokit/Kernel/'+unit+' optional iokitcpp')==1
for unit in m['deliveryTranslationUnits']:assert(X/'bsd/conf/files.arm64').read_text().count(unit+' standard')==1
spec=importlib.util.spec_from_file_location('g36_exec',K/'backend-audit/macho_exec.py');parser=importlib.util.module_from_spec(spec);spec.loader.exec_module(parser)
raw=(R/'dxb/fakeroot/System/Library/Kernels/kernel.development.sweet').read_bytes();parsed=parser.text_symbols(raw)
def body(name):
 e=parsed['symbols'][name];assert len({(r['address'],r['section'])for r in e})==1;v=e[0];s=parsed['sections'][v['section']];end=min([a for a in parsed['addresses'][v['section']]if a>v['address']]or[s['address']+s['bytes']]);start=s['offset']+v['address']-s['address'];return v['address'],raw[start:start+end-v['address']]
def calls(name,target):
 at,b=body(name);dest=parsed['symbols'][target][0]['address'];out=[]
 for off in range(0,len(b)-3,4):
  w=struct.unpack_from('<I',b,off)[0]
  if w&0xfc000000==0x94000000:
   n=w&0x3ffffff
   if at+off+4*((n^0x2000000)-0x2000000)==dest:out.append(at+off)
 return out
delivery=calls('_bsdinit_task','_ziyi_gpu_assets_board_before_init');launch=calls('_bsdinit_task','_load_init_program')
assert len(delivery)==len(launch)==1 and delivery[0]<launch[0],('Pre-PID1 actual call edge',delivery,launch)
for name in ['_g36_assets_validate','_g36_assets_install','_ziyi_gpu_assets_register_adt','_ziyi_gpu_assets_before_init','_ziyi_gpu_assets_board_before_init','_g36_sha256']:
 at,b=body(name);assert len(b)>=16,name
(O/'audit.json').write_text(json.dumps(dict(result='G36_BASELINE_OVERLAY_AND_DELIVERY_LINK_PASS',commit=os.environ['GITHUB_SHA'],kernelSHA256=sha(raw),files=m['files'],baseline=rows,actualDeliveryCall=delivery[0],actualPID1ExecCall=launch[0],unchangedHistoricalKernelClaimed=False,nativeExecution=False,MetalPublished=False,acceleratedUI=False,phoneOperated=False),indent=2)+'\n')
print('G36_BASELINE_OVERLAY_AND_DELIVERY_LINK_PASS')
