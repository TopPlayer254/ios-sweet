# GPU Buddy v2 source, 2026-12-11

The app starts with a passive kernel status screen. It does not request a Metal
device until the user presses **Run Metal triangle**. Missing IOKit APIs/property,
invalid records, stale snapshots, boot/publication/facts failures and available
but idle GPU states remain visible without a working GPU. A recent compositor
completion is a limited observation, not proof that every UI frame/effect uses
the GPU. The original real Metal shader draw/readback/4096-pixel and guard oracle
is retained; no CPU triangle is linked into the app. The screen scrolls and status
reads/file writes execute away from the UI thread.

`GPUStatus.h` is a staged exact copy of the root-owned shared contract. Property
reads use dynamically resolved IOKit APIs rather than unavailable iOS IOKit SDK
headers. Status is CFData128; app path is CFString; SHA256 pins are raw CFData32
(lowercase CFString hex64 is also accepted). Snapshot freshness uses the same
mach_absolute_time nanoseconds domain as the kernel, with a 3-second stale limit.

The one-shot registrar takes no arguments. It requires root, the exact pinned
`/Applications/GPUBuddy-g36-<8 lowercase hex>.app`, executable `GPUBuddy`, bundle
identifier `org.ziyi.GPUBuddy`, version `2`, root ownership and nonwritable,
nonsymlink app contents. Its descriptor walk permits only the measured existing
`/Applications` directory (uid501/gid501/mode0755/CNID23) as a nonroot ancestor;
each component must belong to the same physical root filesystem. This matches
the kernel's pinned parent exception. The versioned app and every descendant
still require uid0 and no group/other writes. Other paths retain the original
strict policy; the parent is never chowned/chmodded. It validates executable/Info hashes before and after backup.
No GPU-ready bit is required. Parent delivery must publish pins after the complete
app is verified, independently of GPU initialization outcome.

Before the only registration call, it waits at most 30 two-second availability
polls for LaunchServices and introspects the exact private selector signature.
It makes an exclusive versioned backup below
`/private/var/db/ziyi-gpu-buddy-registration-20261211/run-*`. Scope includes
`/private/var/db/lsd`, the discovered LaunchServices systemgroup (identified by
MCMMetadataIdentifier), FrontBoard and mobile LaunchServices/installation/icon
caches. Every existing selected regular file receives source SHA256, byte copy,
backup SHA256 readback, source recheck and a create-only manifest. It rejects
symlinks, hardlinks, inaccessible paths, unstable source/tree membership, special
files and exceeded bounds (4096 files, 1024 directories, 64MiB/file, 256MiB total).
Descriptor walks use openat/O_NOFOLLOW for source reads. An empty initial cache
set is recorded as empty; no empty-current-phone assumption is made.

This is a verified **nontransactional file backup of the recorded scope**, not a
consistent snapshot of all live LaunchServices databases. Other daemons may
write concurrently. Refusals leave the original caches unmodified by this helper;
partial backup directories remain for inspection. There is no automatic restore
over an active database, no global database rebuild, no unregister/delete and no
respring. `registerApplication:` is attempted once. Success additionally requires
a bundleURL postquery matching the pinned app. An API return/path match does not
prove the icon appears or that the app launches. Private iOS16 registration and
these minimal entitlements remain unqualified until native evidence exists.

Console and create-only JSON receipts report exact refusals. The entire helper
has a 90-second watchdog. A timeout after private IPC begins leaves registration
outcome unknown and is explicitly recorded; launchd has no KeepAlive retry. An
unsafe/unavailable receipt store is refused and reported on console, without
writing an alternate unsafe destination. The plist uses the shared fixed paths
and RunAtLoad, so the launchd plist contains no app hash/path cycle.

Build on macOS with a real Apple iPhoneOS SDK:

```
python3 build-macos.py --out /new/empty/build-directory
```

The script checks the frozen source manifest, compiles actual iOS16 arm64 app and
registrar, compiles the actual Metal library/icons, signs/verifies both artifacts,
checks arm64 architecture and records Mach-O/signature logs and final pins. Output
includes Payload/GPUBuddy.app, GPUBuddy.ipa, standalone GPUBuddyRegistrar,
launchd.plist and build.json. Default signing is ad-hoc; this makes no Apple signer
identity claim and does not establish target trust/entitlement acceptance.
The parent capsule must install registrar/plist at the GPD_* fixed paths and app
at the finalized versioned path; this source work installs nothing.

This SDK/parent-fix v2 variant preserves the original frozen source, v1 SDK fix
and both failed CIs.
Intel run 48857266501 used actual iPhoneOS SDK18.5 and compiled the app, then
refused registrar compilation because that SDK omits servers/bootstrap.h.
The narrow fix imports dlfcn.h explicitly and dynamically resolves the existing
bootstrap_look_up/bootstrap_port symbols using Mach types already declared by
mach/mach.h. Missing symbols safely fail bounded LaunchServices availability.
No GPU code, app code, registration scope or signing policy is expanded.
The separate exact Applications parent exception fixes a source-proven refusal
against the actual original HFS metadata; portable tests exercise the actual
linked predicate for valid root/stock parents and uid/gid/mode/inode/type/path/
filesystem refusals. Two byte-verified original v1 Registrar/manifest/build/
validation/freezing-script backups are retained under backups.
Signing was not reached in that failed run; the fixed registrar
requires a new actual SDK compile before qualification.

PC validation `validation-v1/result.json` passed the unchanged synthetic Metal
readback checker (4096 pixels, 3656 bit refusals), status ABI/freshness/failure
fixtures, plist bounds and Python syntax. Actual UIKit/registrar SDK compile,
codesigning, LaunchServices registration, icon visibility, app launch and native
Metal remain pending. Windows host checks do not substitute for those results.

Target image discovery used only `scripts/ziyi-hfs-readonly.py --local` against
`D:/ios-ziyi/20261023-ui-root-pc-v3-sparse/ziyi-ui-root.cdr`, never mounted/written.
Reports copied into `target-cache-discovery` and `target-container-discovery`
record zero write attempts; original exact cached read blocks remain in the
preserved sibling `gpu-buddy-20261211` evidence directories. The original image has empty lsd,
mobile Caches and Shared/SystemGroup directories; that is not current device
evidence. Its lsd launch plist identifies mobile and the required Mach services.
Additional local path-stat evidence is retained at
`Artifacts/ziyi/ios-sweet/20261211-gpubuddy-registrar-path-stat-v1/result.json`.
It confirms uid0/gid0/mode0755 for `/`, `/private`, `/private/var`, and
`/private/var/db`, so the strict backup-store parent gate has no corresponding
known mismatch. Mobile cache paths intentionally use the separate nonroot cache
policy. All metadata reads used the local file with a denied-write bridge.

Private selector/entitlement research reference:
[Procursus uicache.m](https://raw.githubusercontent.com/ProcursusTeam/uikittools-ng/main/uicache.m)
and [uicache.plist](https://raw.githubusercontent.com/ProcursusTeam/uikittools-ng/main/uicache.plist).
This helper is original minimal code; it does not reproduce uicache's broad
registration dictionary, database rebuild or signer identity fields.

Original app/shaders/checker/assets came from the preserved `gpu-buddy-20261203`
directory. No phone, USB, camera, profile, CI dispatch/publish, sealed artifact or
root STATUS/TODO/AGENTS operation was performed by this work.
