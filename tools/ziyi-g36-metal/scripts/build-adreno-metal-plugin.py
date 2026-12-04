#!/usr/bin/env python3
"""Build the owner-signed Adreno userspace pieces for ARM64/iOS 16: the Metal plugin bundle (drivers/AdrenoMetal/NativeAdrenoMetalPlugin.mm)
and the launchd probe daemon with its job plist (NativeAdrenoProbeDaemon.cpp).

Output (ignored, never committed): build/adreno-metal-plugin/NativeAdrenoMetal.bundle with a 4 KiB-page ad-hoc signature, and
trust.json with its CDHash. The bundle is staged into the Data seed by add-gpu-plugin-data.py and trusted through an extra
owner trust module (make-owner-trust-bundle.py); neither changes the original trust modules, AMFI or any Apple signature."""
import argparse
import json
import plistlib
import re
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--gpu-abi-dir', type=Path, default=Path('drivers/AdrenoZiyi'),
                    help='directory containing the selected kernel GPU NativeAdrenoABI.h, relative to the build tree')
parser.add_argument('--scanout-copy', choices=['on', 'off'], default='off',
                    help='copy display frames into the inherited framebuffer with the GPU')
parser.add_argument('--quartzcore-display-state', choices=['on', 'off'], default='off',
                    help='read and modify display state at the addresses selected for the A740 OS image')
parser.add_argument('--turnip-replay', choices=['a740', 'off'], default='off',
                    help='include the recorded A740 command stream in the unpublished diagnostic path')
parser.add_argument('--turnip-debug', default='sysmem,noubwc,nobin,nolrz',
                    help='default TU_DEBUG for published Metal devices; an empty value leaves it unset')
parser.add_argument('--turnip-smoke-debug', default='sysmem,noubwc,nobin,nolrz',
                    help='default TU_DEBUG for the unpublished Vulkan diagnostic; an empty value leaves it unset')
parser.add_argument('--shader-compiler', type=Path,
                    help='glslc or glslangValidator executable used to compile the bundled Vulkan shaders')
parser.add_argument('--skip-shader-validation', action='store_true',
                    help='compile the bundled Vulkan shaders without invoking spirv-val')
parser.add_argument('--gpu-buddy-test', action='store_true', help='allow exact GPUBuddy executable for the controlled G36 test only')
parser.add_argument('--iosurface-shadow', action='store_true', help='explicit IOSurface-only owned-copy bridge; no host import or capability override')
args = parser.parse_args()
gpu_abi_dir = (ROOT / args.gpu_abi_dir).resolve()
if not (gpu_abi_dir / 'NativeAdrenoABI.h').is_file():
    raise SystemExit('The selected GPU ABI directory must contain NativeAdrenoABI.h')
if args.turnip_replay == 'a740' and gpu_abi_dir != (ROOT / 'drivers/Adreno740').resolve():
    raise SystemExit('The recorded command stream requires the A740 ABI; select --turnip-replay off for another GPU')
board_options = [
    '-DZIYI_IOSURFACE_SHADOW=' + str(int(args.iosurface_shadow)),
    '-DZIYI_GPU_BUDDY_TEST=' + str(int(args.gpu_buddy_test)),
    '-DNATIVE_ADRENO_SCANOUT_COPY=' + str(int(args.scanout_copy == 'on')),
    '-DNATIVE_ADRENO_QUARTZCORE_DISPLAY_STATE=' + str(int(args.quartzcore_display_state == 'on')),
    '-DNATIVE_ADRENO_A740_REPLAY=' + str(int(args.turnip_replay == 'a740')),
    '-DNATIVE_ADRENO_TURNIP_DEBUG=' + json.dumps(args.turnip_debug),
    '-DNATIVE_ADRENO_TURNIP_SMOKE_DEBUG=' + json.dumps(args.turnip_smoke_debug),
]
OUT = ROOT / 'build/adreno-metal-plugin'
bundle = OUT / 'NativeAdrenoMetal.bundle'
if OUT.exists():
    raise SystemExit('Output exists; preserve it and select a fresh staging tree')
bundle.mkdir(parents=True)
sdk = subprocess.check_output(['xcrun', '--sdk', 'iphoneos', '--show-sdk-path'], text=True).strip()
base = ['xcrun', 'clang', '-target', 'arm64-apple-ios16.0', '-isysroot', sdk, '-O2', '-g', '-Wall', '-Wextra', '-Werror',
        '-fstack-protector-strong']
VULKAN_INCLUDE = ROOT / '.cache/mesa-work/include'
TURNIP = ROOT / 'build/mesa-tu-ios/src/freedreno/vulkan/libvulkan_freedreno.dylib'
if not TURNIP.is_file():
    raise SystemExit('Build Turnip first: python3 scripts/build-turnip-darwin.py --target ios')
shader_command = ['python3', ROOT / 'scripts/gen-turnip-smoke-shaders.py']
if args.shader_compiler:
    shader_command.extend(['--compiler', str((ROOT / args.shader_compiler).resolve())])
if args.skip_shader_validation:
    shader_command.append('--skip-validation')
subprocess.run(shader_command, check=True)
# The command stream recorded by the host simulator targets A740.
if args.turnip_replay == 'a740':
    subprocess.run(['python3', ROOT / 'scripts/gen-turnip-replay.py'], check=True)
subprocess.run(['python3', ROOT / 'scripts/build-adreno-metal-bridge.py', '--target', 'ios'], check=True)
BRIDGE = ROOT / 'build/adreno-metal-bridge/ios/libadreno_metal_bridge.a'
pm4 = OUT / 'AdrenoPM4.o'
subprocess.run([*base, '-std=c11', '-c', ROOT / 'kits/AdrenoPM4/AdrenoPM4.c', '-o', pm4], check=True)
exe = bundle / 'NativeAdrenoMetal'
# The OS image's .metallib paths (build/prime-list.txt, one per line), carried in the executable's __DATA,__primelist section as well: the
# render server's sandbox may refuse to read the list file beside the bundle, and the plugin then primes from this copy (PrimeShaders.h).
PRIME_LIST = ROOT / 'build/prime-list.txt'
prime_section = [f'-Wl,-sectcreate,__DATA,__primelist,{PRIME_LIST}'] if PRIME_LIST.is_file() else []
subprocess.run([*(['xcrun', 'clang++'] + base[2:]), '-std=c++17', '-fobjc-arc', '-Wno-deprecated-declarations', '-bundle',
                *board_options, '-I', gpu_abi_dir, '-I', ROOT / 'kits/AdrenoPM4', '-I', VULKAN_INCLUDE, '-I', ROOT / 'build/turnip-smoke',
                '-x', 'objective-c++', ROOT / 'drivers/AdrenoMetal/NativeAdrenoMetalPlugin.mm',
                ROOT / 'drivers/AdrenoMetal/NativeBridgeMetalFrontend.mm', '-x', 'none', pm4, BRIDGE,
                '-Wl,-dead_strip', *prime_section, '-lobjc', '-framework', 'Foundation', '-framework', 'Metal', '-framework', 'IOSurface', '-o', exe],
               check=True)
subprocess.run(['strip', '-x', exe], check=True)
# The linker writes the debug symbols of the Rust bridge next to the executable; keep them beside the bundle, not in the image.
symbols = OUT / 'NativeAdrenoMetal.dSYM'
shutil.rmtree(symbols, ignore_errors=True)
if (bundle / 'NativeAdrenoMetal.dSYM').exists():
    shutil.move(bundle / 'NativeAdrenoMetal.dSYM', symbols)
# Turnip (the real Mesa Vulkan driver with the native Darwin kernel backend) travels inside the plugin bundle, signed on its own with 4 KiB pages so its
# CDHash can be trusted like the plugin's. It is signed before the bundle so the bundle's resource seal covers the final bytes.
turnip_lib = bundle / 'libvulkan_freedreno.dylib'
shutil.copyfile(TURNIP, turnip_lib)
subprocess.run(['strip', '-x', turnip_lib], check=True)
subprocess.run(['codesign', '--force', '--sign', '-', '--pagesize', '4096', '--identifier', 'org.blu-sharky.turnip', turnip_lib], check=True)
turnip_detail = subprocess.run(['codesign', '--display', '--verbose=4', turnip_lib], capture_output=True, text=True, check=True).stderr
turnip_cdhash = re.search(r'^CDHash=([a-f0-9]{40})$', turnip_detail, re.M)[1]
assert re.search(r'^Page size=4096$', turnip_detail, re.M)
(bundle / 'Info.plist').write_bytes(plistlib.dumps(dict(
    CFBundleIdentifier='org.blu-sharky.NativeAdrenoMetal', CFBundleExecutable='NativeAdrenoMetal', CFBundlePackageType='BNDL',
    CFBundleVersion='1', CFBundleShortVersionString='1', NSPrincipalClass='NativeAdrenoMetalDevice',
    MinimumOSVersion='16.0'), fmt=plistlib.FMT_XML))
subprocess.run(['codesign', '--force', '--sign', '-', '--pagesize', '4096', '--identifier', 'org.blu-sharky.NativeAdrenoMetal',
                bundle], check=True)
subprocess.run(['codesign', '--verify', '--strict', bundle], check=True)
detail = subprocess.run(['codesign', '--display', '--verbose=4', bundle], capture_output=True, text=True, check=True).stderr
cdhash = re.search(r'^CDHash=([a-f0-9]{40})$', detail, re.M)[1]
assert re.search(r'^Page size=4096$', detail, re.M), 'the signature must use 4 KiB pages'
header = exe.read_bytes()[:16]
magic, cputype, subtype = int.from_bytes(header[0:4], 'little'), int.from_bytes(header[4:8], 'little'), int.from_bytes(header[8:12], 'little')
assert (magic, cputype, subtype & 0xffffff) == (0xfeedfacf, 0x100000c, 0), 'expected an ordinary ARM64 (subtype 0) Mach-O'
# Ziyi builds the plugin only: no donor launchd/Bluetooth/FDR replacement jobs.
(OUT / 'trust.json').write_text(json.dumps(dict(cdhash=cdhash, turnip_cdhash=turnip_cdhash,
    bundle='NativeAdrenoMetal.bundle', executable_bytes=exe.stat().st_size,
    publication_marker_created=False, installed_on_phone=False, gpu_buddy_test=args.gpu_buddy_test, iosurface_shadow=args.iosurface_shadow,
    purpose='owner-built iOS16 plugin; trust/installation and native qualification are separate'), indent=2)+'\n')
print('PASS: iOS16 compositor-only Metal bundle built and signed; not installed or published')
