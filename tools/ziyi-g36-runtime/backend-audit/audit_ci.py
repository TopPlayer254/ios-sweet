"""G36 backend auditor generation 3; object paths from actual linker filelist.

Run from the CI checkout with --xnu dxb/xnu --kernel <unstripped ARM64 kernel>
--build-log <verbose full build log> --objects-root <BUILD/obj/DEVELOPMENT_ARM64_SWEET>
--macho-tools tools/ziyi-hw --out u1-evidence/g36-backend.
The object root is searched recursively; duplicate basenames are refused.
"""
from pathlib import Path
import argparse, hashlib, importlib.util, json, os, re, shlex, struct

P = Path(__file__).resolve().parent
sha = lambda b: hashlib.sha256(b).hexdigest()
WITNESSES = {
    'ZiyiRuntimeCore.c': '_zrb_submit', 'cpu_page_policy.c': '_g36_bo_plan',
    'AdrenoPM4.c': '_AdrenoPM4Type7', 'NativeAdrenoMemory.cpp': '18NativeAdrenoMemory8allocate',
    'NativeAdrenoCpu.cpp': 'NativeAdrenoQueryCpu4K',
    'NativeAdrenoRing.cpp': '16NativeAdrenoRing12submitFramed',
    'ZiyiRuntimeXnu.cpp': '_ziyi_gpu_runtime_handoff',
    'ZiyiRuntimeService.cpp': '__GLOBAL__sub_I_ZiyiRuntimeService.cpp'}

def require(value, reason):
    if not value:
        raise ValueError(reason)

def source_checks(xnu, pin):
    rows = []
    for row in pin['files']:
        data = (xnu / row['path']).read_bytes()
        require(sha(data) == row['sha256'], 'Source mismatch: ' + row['path'])
        rows.append(dict(path=row['path'], sha256=sha(data), bytes=len(data)))
    native = (xnu / 'bsd/dev/ziyi_g24_native.inc').read_text()
    probe = (xnu / 'bsd/dev/ziyi_gpu_probe.c').read_text()
    service = (xnu / 'iokit/Kernel/ZiyiRuntimeService.cpp').read_text()
    ring = (xnu / 'iokit/Kernel/NativeAdrenoRing.cpp').read_text()
    for token in ['g34n.r.stage!=G34_DONE', 'g34n.r.proofs!=511',
                  'g34n.r.rptr!=303||g34n.r.wptr!=303', 'b.completed_wptr=303',
                  'if(!ziyi_gpu_runtime_handoff(&b))',
                  'mov w9,#1\\nstr w9,[%1]\\nstr %w2,[%0]\\nmov w9,#2\\nstr w9,[%1]\\ndsb sy\\nmov w9,#3\\nstr w9,[%1]']:
        require(token in native, 'Boot invariant missing: ' + token)
    continuation = native.split('__attribute__((noinline)) int ziyi_gpu_cp_continue(void*ctx){', 1)[1]
    require(continuation.index('g34n_run(ctx,ok)') < continuation.index('if(g36_runtime_mode())') <
            continuation.index('g36_join_observer(ctx)') < continuation.index('g34n_emit_final(ctx)') <
            continuation.index('g36_boot_handoff(ctx)') < continuation.index('printf("ZIYI G36 boot worker parked;') <
            continuation.index('g35n_run(ctx)'), 'Mode2 must join observer, freeze final evidence, hand off and park before cleanup')
    observer = native.split('static void g31_observer(void*arg,wait_result_t wr){',1)[1].split('__attribute__((noinline)) static int g31_observer_start',1)[0]
    require(observer.index('if(!g32_emit_record(i+2,snapshot))') < observer.index('if(g36_observer_stop_requested())break;') <
            observer.index('__atomic_store_n(&g31.ready,0,__ATOMIC_RELEASE)') < observer.index('g36_observer_stopped();'),
            'Observer stop/ack must follow a complete frozen page pair and ready0')
    for token in ['__atomic_store_n(&g36_observer_stop,1,__ATOMIC_RELEASE)',
                  '__atomic_store_n(&g36_observer_ack,1,__ATOMIC_RELEASE)',
                  'for(unsigned n=0;n<300;n++)', 'g36_runtime_fail(G36_FAIL_OBSERVER_JOIN,3000)',
                  'if(__atomic_load_n(&g31.ready,__ATOMIC_ACQUIRE))bad|=1u<<12;',
                  'if(!__atomic_load_n(&g36_observer_ack,__ATOMIC_ACQUIRE)||__atomic_load_n(&g31.error,__ATOMIC_ACQUIRE))bad|=1u<<14;']:
        require(token in native, 'Bounded observer join guard missing: '+token)
    require('if(mode==2)return ziyi_gpu_runtime_wait_for_boot();' in probe and
            'if(mode!=1)return 0;' in probe, 'Mode1/mode2 branches missing')
    require('backboardd' not in service and 'MetalPlugin' not in service and 'if(strcmp(name,"GPUBuddy")==0)return 1;' in service,'Vulkan-only admission failed')
    for token in ['object==published' , 'client->getProvider()==published&&client->admitted()',
                  'ownerPid_==proc_selfpid()', 'return expected==pid;',
                  'setProperty("ZiyiVulkanOnly",true)', 'setProperty("NativeSandboxGrantProcess","GPUBuddy")', 'strcmp(name,"GPUBuddy")==0',
                  'extern "C" int ziyi_gpu_runtime_publish(void){return 0;}',
                  '__asm__("__GLOBAL__sub_I_ZiyiRuntimeService.cpp")']:
        require(token in service, 'Service admission/publication invariant missing: ' + token)
    require('#if NATIVE_ADRENO_RING_DISABLE_PROFILING' in ring and 'const bool profiling = false;' in ring,
            'Profiling compile gate missing')
    g23 = (xnu / 'bsd/dev/ziyi_g23_native.inc').read_text()
    require('(preuser!=1&&preuser!=2)' in g23 and 'if(s!=&zg||' in g23,
            'G23 actual admission must accept only reviewed modes1/2 and retain context guard')
    for token in ['static uint64_t g36_terminal_failure;',
                  '__atomic_compare_exchange_n(&g36_terminal_failure,&expected,value,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)',
                  'uint64_t expected=0,value=((uint64_t)stage<<32)|error;',
                  'if(__atomic_load_n(&g36_terminal_failure,__ATOMIC_ACQUIRE))return -1;',
                  'g36_runtime_fail(G36_FAIL_OBSERVER,G24_E_OWNER);for(;;)',
                  'g36_runtime_fail(G36_FAIL_HANDOFF,1)',
                  'g36_runtime_fail(G36_FAIL_DEVICE_FACTS,1)']:
        require(token in native, 'Terminal failure invariant missing: ' + token)
    boot_state = native.split('__attribute__((noinline)) static int g36_runtime_boot_state(void){', 1)[1].split('}',1)[0]
    require(boot_state.index('__atomic_load_n(&g36_terminal_failure') < boot_state.index('if(g36_reserve_failed'),
            'Terminal failure must precede ready/reserve decisions')
    for token in ['if(state){', 'return 0;', 'g36_runtime_fail(G36_FAIL_BOOT_TIMEOUT,600);',
                  'g36_runtime_fail(G36_FAIL_STARTUP,g23.record.error)',
                  'g36_runtime_fail(G36_FAIL_WORKER_CREATE,(unsigned)kr)',
                  'g36_runtime_fail(G36_FAIL_WORKER_EXIT,zg.clocks.error)']:
        require(token in probe, 'BSD failure fallback invariant missing: ' + token)
    return rows

def compile_commands(log, units):
    found = {unit: [] for unit in units}
    for line in log.splitlines():
        if '-c ' not in line or not any('/'+unit in line for unit in units):
            continue
        try:
            args = shlex.split(line)
        except ValueError:
            continue
        ci = next((i for i, a in enumerate(args) if Path(a).name in ('clang', 'clang++')), None)
        if ci is None:
            continue
        args = args[ci:]
        sources = [a for a in args if a.endswith(('.c', '.cpp'))]
        if len(sources) != 1 or Path(sources[0]).name not in found:
            continue
        unit = Path(sources[0]).name
        require('-c' in args, 'Incomplete compile command: ' + unit)
        implicit = '-o' not in args
        if implicit:
            require(unit.endswith('.c') and not unit.endswith('.cpp') and
                    Path(sources[0]).parent.as_posix().endswith('/iokit/Kernel'),
                    'Only one real flat iokit C input may use the implicit C_RULE output: ' + unit)
            output = Path(unit).with_suffix('.o').name
        else:
            require(args.count('-o') == 1 and args.index('-o')+1 < len(args), 'Invalid explicit output: ' + unit)
            output = args[args.index('-o')+1]
        require(any(a.startswith('-DARM64_BOARD_CONFIG_SWEET') for a in args) and
                any('arm64' in a for a in args), 'Not real SWEET ARM64 command: ' + unit)
        require(not any(x in a for a in args for x in ('__builtin_xnu_', 'host/include', 'G36_MEMORY_HOST_TEST')),
                'Host shim/emulated allocator in full build: ' + unit)
        profiling = [a for a in args if 'NATIVE_ADRENO_RING_DISABLE_PROFILING' in a]
        require(profiling == (['-DNATIVE_ADRENO_RING_DISABLE_PROFILING=1'] if unit == 'NativeAdrenoRing.cpp' else []),
                'Profiling define must apply only to real ring object: ' + unit)
        found[unit].append(dict(source=sources[0], object=output, implicitCOutput=implicit, command=args))
    for unit, rows in found.items():
        require(len(rows) == 1, 'Expected exactly one actual compile invocation for %s; got %d' % (unit, len(rows)))
    return {unit: rows[0] for unit, rows in found.items()}

def code(raw, parsed, name):
    entries = parsed['symbols'].get(name, [])
    ids = {(e['address'], e['section']) for e in entries}
    require(len(ids) == 1, 'Missing/ambiguous executable symbol: ' + name)
    address, index = ids.pop()
    section = parsed['sections'][index]
    following = [a for a in parsed['addresses'][index] if a > address]
    end = min(following) if following else section['address']+section['bytes']
    off = section['offset']+address-section['address']
    data = raw[off:off+end-address]
    require(len(data) >= 4 and any(data), 'Empty linked code: ' + name)
    return address, data

def object_layout(log, units):
    expected = {Path(unit).stem+('.cpo' if unit.endswith('.cpp') else '.o') for unit in units}
    matches = []
    pattern = r'for\s+obj\s+in\s+([^;]+);\s*do\s*\\?\s*echo\s+(\S+)/\$\{obj\}'
    for match in re.finditer(pattern, log):
        names = shlex.split(match[1])
        if not expected.issubset(names):
            continue
        absolute = match[2]
        anchor = '/xnu.obj/'
        require(absolute.count(anchor) == 1, 'Real object filelist must bind xnu.obj root')
        relative = absolute.split(anchor,1)[1]
        require(re.fullmatch(r'DEVELOPMENT_ARM64_SWEET/iokit/DEVELOPMENT', relative) is not None,
                'Object filelist is not the selected real SWEET IOKit configuration: '+relative)
        require(all(names.count(name) == 1 for name in expected), 'Ambiguous duplicate G36 names in real linker filelist')
        matches.append(dict(actualDirectory=absolute, relativeDirectory=relative,
                            filelistStanzaSHA256=sha(match[0].encode()), objectNames=sorted(expected)))
    require(len(matches) == 1, 'Expected one actual iokit.filelist stanza containing all eight runtime objects')
    return matches[0]

def resolve_object(root, invocation, layout):
    name = Path(invocation['object']).name
    require(name in layout['objectNames'], 'Object not in actual selected linker filelist: '+name)
    path = root/layout['relativeDirectory']/name
    require(path.is_file() and not path.is_symlink() and path.resolve().is_relative_to(root.resolve()),
            'Missing/outside selected SWEET filelist object: '+str(path))
    return path

def symbol(parsed, fragment):
    names = [name for name in parsed['symbols'] if fragment == name or
             (not fragment.startswith('_') and fragment in name)]
    require(len(names) == 1, 'Expected one symbol for %s: %r' % (fragment, names))
    return names[0]

def calls(raw, parsed, caller, callee):
    pc, data = code(raw, parsed, caller)
    target, _ = code(raw, parsed, callee)
    sites = []
    for at in range(0, len(data)-3, 4):
        word = struct.unpack_from('<I', data, at)[0]
        immediate = word & 0x3ffffff
        if word & 0xfc000000 in (0x94000000, 0x14000000) and pc+at+4*((immediate^0x2000000)-0x2000000) == target:
            sites.append(pc+at)
    return sites

def linked_checks(raw, parsed):
    rows = []
    for unit, fragment in WITNESSES.items():
        name = symbol(parsed, fragment)
        address, data = code(raw, parsed, name)
        rows.append(dict(unit=unit, symbol=name, address=address, bytes=len(data), codeSHA256=sha(data)))
    for name in ['_ziyi_gpu_runtime_allow_service_open', '_ziyi_gpu_runtime_allow_client_open',
                 '_ziyi_gpu_runtime_publish_with_bundle', '_ziyi_gpu_runtime_reserve',
                 '_ziyi_gpu_runtime_ready', '_zrb_bo_alloc', '_zrb_bo_map', '_zrb_wait',
                 '_g36_boot_handoff', '_g36_join_observer', '_g36_runtime_boot_state', '_g31_sqe_store']:
        code(raw, parsed, name)
    edges = []
    for caller, callee in [('_ziyi_gpu_cp_continue', '_g34n_run'),
                           ('_ziyi_gpu_cp_continue', '_g36_join_observer'),
                           ('_ziyi_gpu_cp_continue', '_g36_boot_handoff'),
                           ('_g36_boot_handoff', '_ziyi_gpu_runtime_handoff'),
                           ('_ziyi_gpu_runtime_handoff', '_zrb_activate'),
                           ('_ziyi_gpu_runtime_handoff', '_zrb_set_ring_ready'),
                           ('_ziyi_gpu_runtime_wait_for_boot', '_g36_runtime_boot_state')]:
        sites = calls(raw, parsed, caller, callee)
        require(sites, 'No actual direct linked call: %s -> %s' % (caller, callee))
        edges.append(dict(caller=caller, callee=callee, sites=sites))
    require(max(edges[0]['sites']) < min(edges[2]['sites']), 'Linked G34 must precede G36 handoff')
    _, sqe = code(raw, parsed, '_g31_sqe_store')
    # Exact inline assembly from the qualified G33/G34 helper, including STR and DSB SY.
    # Register allocation varies: require the invariant progress instructions and the DSB,
    # with exactly one non-progress STR W between progress 1 and progress 2.
    words = list(struct.unpack('<'+'I'*(len(sqe)//4), sqe[:len(sqe)//4*4]))
    valid = []
    for i in range(len(words)-7):
        if words[i] == 0x52800029 and words[i+3] == 0x52800049 and words[i+5] == 0xd5033f9f and words[i+6] == 0x52800069:
            stores = [words[i+j] for j in (1,2,4,7)]
            if all(w & 0xffc00000 == 0xb9000000 for w in stores) and all(w & 31 == 9 for w in (stores[0],stores[2],stores[3])):
                require(stores[0] == stores[2] == stores[3], 'Progress pointer changed inside SQE sequence')
                valid.append(i*4)
    require(len(valid) == 1, 'Original SQE STR/progress/DSB sequence missing or ambiguous')
    incoming = {}
    for target in ['_AdrenoPM4Type7', '_ziyi_gpu_runtime_allow_service_open', '_ziyi_gpu_runtime_allow_client_open']:
        sites = []
        # Scan each executable section once: symbol aliases must not double count.
        destination, _ = code(raw, parsed, target)
        for section in parsed['sections'].values():
            data = raw[section['offset']:section['offset']+section['bytes']]
            for at in range(0, len(data)-3, 4):
                word = struct.unpack_from('<I', data, at)[0]; immediate = word & 0x3ffffff
                if word & 0xfc000000 in (0x94000000, 0x14000000) and section['address']+at+4*((immediate^0x2000000)-0x2000000) == destination:
                    sites.append(section['address']+at)
        require(sites, 'No actual linked caller of ' + target)
        incoming[target] = sites
    return rows, edges, valid, incoming

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--xnu', type=Path, required=True)
    ap.add_argument('--kernel', type=Path, required=True)
    ap.add_argument('--build-log', type=Path, required=True)
    ap.add_argument('--objects-root', type=Path, required=True)
    ap.add_argument('--macho-tools', type=Path, help='Compatibility only; bundled executable-section parser is authoritative')
    ap.add_argument('--out', type=Path, required=True)
    a = ap.parse_args()
    pin = json.loads((P/'pins.json').read_text())
    rows = source_checks(a.xnu, pin)
    log = a.build_log.read_text(errors='replace')
    commands = compile_commands(log, pin['translationUnits'])
    layout = object_layout(log, pin['translationUnits'])
    spec = importlib.util.spec_from_file_location('g36_macho_exec', P/'macho_exec.py')
    macho = importlib.util.module_from_spec(spec); spec.loader.exec_module(macho)
    objects = []
    for unit, invocation in commands.items():
        name = Path(invocation['object']).name
        path = resolve_object(a.objects_root, invocation, layout)
        obj = path.read_bytes()
        require(obj[:8] == bytes.fromhex('cffaedfe0c000001'), 'Not ARM64 Mach-O object: ' + name)
        op = macho.text_symbols(obj); witness = symbol(op, WITNESSES[unit]); code(obj, op, witness)
        if unit == 'NativeAdrenoRing.cpp':
            require(b'NativeAdrenoGpuProfile' not in obj, 'Ring object still references GPU profiling')
        objects.append(dict(unit=unit, path=str(path), sha256=sha(obj), compile=invocation, witness=witness))
    raw = a.kernel.read_bytes(); parsed = macho.text_symbols(raw)
    linked, edges, sqe, incoming = linked_checks(raw, parsed)
    a.out.mkdir(parents=True, exist_ok=False)
    result = dict(result='G36_V5_BACKEND_FULL_KERNEL_PASS', auditorGeneration=3, commit=os.environ.get('GITHUB_SHA'),
                  pinsSHA256=sha((P/'pins.json').read_bytes()), kernelSHA256=sha(raw),
                  buildLogSHA256=sha(a.build_log.read_bytes()), objectLayout=layout, files=rows, objects=objects,
                  linkedWitnesses=linked, actualCalls=edges, sqeSequenceOffsets=sqe, incomingCalls=incoming,
                  ringProfilingDisabled=True, realPM4Linked=True, originalSqeStrDsbRetained=True,
                  nativeExecution=False, hardwareQualified=False, MetalPublished=False,
                  acceleratedUI=False, phoneOperated=False)
    (a.out/'audit.json').write_text(json.dumps(result, indent=2)+'\n')
    print(result['result'])

if __name__ == '__main__':
    main()
