"""Checker regression tests; synthetic code is never GPU/kernel qualification."""
import copy, importlib.util, json, struct, sys, tempfile, unittest
from pathlib import Path
P = Path(__file__).resolve().parent
sys.path.insert(0, str(P))
import audit_ci as a
import macho_exec

class AuditTests(unittest.TestCase):
    def test_real_stage_source_and_refusal(self):
        root = P.parents[4]
        pin = json.loads((P/'pins.json').read_text())
        stage = root/'Artifacts/ziyi/ios-sweet/20261203-g36-backend-stage-v5/source'
        boot = P.parent.parent/'boot-integration/kernel/bsd/dev'
        admission = root/'Artifacts/ziyi/ios-sweet/20261203-g36-backend-admission-v1/IOUserClient.cpp'
        with tempfile.TemporaryDirectory() as d:
            xnu = Path(d)
            for row in pin['files']:
                name = Path(row['path']).name
                src = P.parent/'files'/row['path']
                out = xnu/row['path']; out.parent.mkdir(parents=True, exist_ok=True); out.write_bytes(src.read_bytes())
            self.assertEqual(len(a.source_checks(xnu, pin)), 60)
            victim = xnu/'iokit/Kernel/ZiyiRuntimeCore.c'
            victim.write_bytes(victim.read_bytes()+b'\n')
            with self.assertRaisesRegex(ValueError, 'Source mismatch'):
                a.source_checks(xnu, pin)

    def test_real_compile_flags_only_on_ring(self):
        pin = json.loads((P/'pins.json').read_text()); units = pin['translationUnits']
        rows = []
        for unit in units:
            extra = '-DNATIVE_ADRENO_RING_DISABLE_PROFILING=1 ' if unit == 'NativeAdrenoRing.cpp' else ''
            rows.append('/x/clang -target arm64-apple-ios16.0 -DARM64_BOARD_CONFIG_SWEET '+extra+'-c /x/iokit/Kernel/'+unit+' -o /obj/'+unit+'.o')
        self.assertEqual(len(a.compile_commands('\n'.join(rows), units)), 8)
        for log in ['\n'.join(rows[:-1]), '\n'.join(rows+rows[:1]),
                    '\n'.join(rows).replace(' -c ', ' -D__builtin_xnu_types_compatible=1 -c '),
                    '\n'.join(rows).replace('-DNATIVE_ADRENO_RING_DISABLE_PROFILING=1 ', '')]:
            with self.assertRaises(ValueError):
                a.compile_commands(log, units)

    def test_implicit_c_output_exact_scope_and_object_uniqueness(self):
        command='/x/clang -c -arch arm64 -DARM64_BOARD_CONFIG_SWEET /src/iokit/Kernel/ZiyiRuntimeCore.c'
        invocation=a.compile_commands(command,['ZiyiRuntimeCore.c'])['ZiyiRuntimeCore.c']
        layout=a.object_layout('for obj in ZiyiRuntimeCore.o ; do \\\n echo /runner/dxb/build/xnu.obj/DEVELOPMENT_ARM64_SWEET/iokit/DEVELOPMENT/${obj}; done',['ZiyiRuntimeCore.c'])
        self.assertEqual(invocation['object'],'ZiyiRuntimeCore.o');self.assertTrue(invocation['implicitCOutput'])
        for invalid in [command.replace('/iokit/Kernel/','/bsd/dev/'),
                        command+' /src/iokit/Kernel/AdrenoPM4.c',
                        command.replace('ZiyiRuntimeCore.c','ZiyiRuntimeService.cpp')]:
            with self.assertRaises(ValueError):a.compile_commands(invalid,['ZiyiRuntimeCore.c','ZiyiRuntimeService.cpp'])
        with tempfile.TemporaryDirectory()as d:
            root=Path(d);wrong=root/'bsd';wrong.mkdir();(wrong/'ZiyiRuntimeCore.o').write_bytes(b'wrong')
            with self.assertRaises(ValueError):a.resolve_object(root,invocation,layout)
            right=root/layout['relativeDirectory'];right.mkdir(parents=True);(right/'ZiyiRuntimeCore.o').write_bytes(b'actual')
            self.assertEqual(a.resolve_object(root,invocation,layout),right/'ZiyiRuntimeCore.o')
            twin=root/'DEBUG_ARM64_SWEET/iokit/DEVELOPMENT';twin.mkdir(parents=True);(twin/'ZiyiRuntimeCore.o').write_bytes(b'twin')
            self.assertEqual(a.resolve_object(root,invocation,layout),right/'ZiyiRuntimeCore.o')
        for bad in ['DEBUG_ARM64_SWEET/iokit/DEVELOPMENT','DEVELOPMENT_ARM64_SWEET/bsd/DEVELOPMENT']:
            with self.assertRaises(ValueError):a.object_layout('for obj in ZiyiRuntimeCore.o ; do \\\n echo /runner/xnu.obj/'+bad+'/${obj}; done',['ZiyiRuntimeCore.c'])

    def test_linked_code_edges_and_sqe_refusals(self):
        names = list(a.WITNESSES.values())
        names = [n if n.startswith('_') else '__ZN'+n+'Ev' for n in names]
        edges = [('_ziyi_gpu_cp_continue', '_g34n_run'), ('_ziyi_gpu_cp_continue', '_g36_join_observer'), ('_ziyi_gpu_cp_continue', '_g36_boot_handoff'),
                 ('_g36_boot_handoff', '_ziyi_gpu_runtime_handoff'), ('_ziyi_gpu_runtime_handoff', '_zrb_activate'),
                 ('_ziyi_gpu_runtime_handoff', '_zrb_set_ring_ready'), ('_ziyi_gpu_runtime_wait_for_boot', '_g36_runtime_boot_state')]
        names += ['_ziyi_gpu_runtime_allow_service_open', '_ziyi_gpu_runtime_allow_client_open',
                  '_ziyi_gpu_runtime_publish_with_bundle', '_ziyi_gpu_runtime_reserve', '_ziyi_gpu_runtime_ready',
                  '_zrb_bo_alloc', '_zrb_bo_map', '_zrb_wait', '_g31_sqe_store', '_admission_caller']
        names += [n for pair in edges for n in pair]
        names = list(dict.fromkeys(names)); address = {name:0x1000+i*128 for i,name in enumerate(names)}
        raw = bytearray(bytes.fromhex('1f2003d5')*(len(names)*32)); offsets = {}
        parsed = dict(symbols={name:[dict(address=at,section=1)] for name,at in address.items()},
                      sections={1:dict(address=0x1000,bytes=len(raw),offset=0)}, addresses={1:set(address.values())})
        edges += [('_admission_caller', '_AdrenoPM4Type7'), ('_admission_caller', '_ziyi_gpu_runtime_allow_service_open'),
                  ('_admission_caller', '_ziyi_gpu_runtime_allow_client_open')]
        used = {}
        for caller,callee in edges:
            off = used.get(caller,0);used[caller]=off+4;at=address[caller]+off
            struct.pack_into('<I',raw,at-0x1000,0x94000000|(((address[callee]-at)//4)&0x3ffffff))
        sqe = [0x52800029,0xb90000a9,0xb9000082,0x52800049,0xb90000a9,0xd5033f9f,0x52800069,0xb90000a9]
        off=address['_g31_sqe_store']-0x1000;struct.pack_into('<8I',raw,off,*sqe)
        self.assertEqual(len(a.linked_checks(raw,parsed)[0]),8)
        broken=bytearray(raw);struct.pack_into('<I',broken,off+20,0xd503201f)
        with self.assertRaisesRegex(ValueError,'SQE'):
            a.linked_checks(broken,parsed)
        broken=copy.deepcopy(parsed);del broken['symbols']['_AdrenoPM4Type7']
        with self.assertRaises(ValueError): a.linked_checks(raw,broken)
        broken=bytearray(raw);struct.pack_into('<I',broken,address['_g36_boot_handoff']-0x1000,0xd503201f)
        with self.assertRaisesRegex(ValueError,'linked call'): a.linked_checks(broken,parsed)

if __name__ == '__main__': unittest.main()
