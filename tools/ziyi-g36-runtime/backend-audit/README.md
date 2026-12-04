G36 v5 backend audit, generation 3
=================================

This is a new audit for the changed G36 scope. Historical G19–G35 source
manifests remain unchanged. `pins.json` binds the 56-file staged source graph,
the two boot integration files, and the exact scoped IOUserClient admission
patch. The full overlay's inverse and unaffected historical scopes are checked
by the overlay workflow separately.

Run after the genuine full XNU build, from its checkout:

```sh
python tools/ziyi-g36-runtime/full-ci-audit/audit_ci.py \
  --xnu dxb/xnu \
  --kernel dxb/fakeroot/System/Library/Kernels/kernel.development.sweet \
  --build-log u1-evidence/full-build.log \
  --objects-root dxb/BUILD/obj \
  --out u1-evidence/g36-backend
```

The verbose log must contain the genuine compile command for each of the eight
translation units exactly once. `--objects-root` must resolve each command's
object path from the real `iokit.filelist` stanza. The stanza must list all eight
G36 objects exactly once and emit the selected
`DEVELOPMENT_ARM64_SWEET/iokit/DEVELOPMENT/${obj}` directory under `xnu.obj`.
Genuine XNU C_RULE commands omit `-o`: only a single flat `iokit/Kernel/*.c`
input may infer its basename `.o` output. C++ commands retain their explicit
`.cpo` output. No parent-directory name is guessed. The second real build
proved that object parents are `DEVELOPMENT`, while source parents are `Kernel`.
The ring object alone requires
`-DNATIVE_ADRENO_RING_DISABLE_PROFILING=1`; XNU's C++ rule uses the per-object
`NativeAdrenoRing.cpo_CFLAGS_ADD` variable.

The audit checks executable ARM64 symbols in each real object and the resulting
kernel; actual direct calls for boot handoff, PM4 and scoped service admission;
the exact original SQE store/progress/DSB sequence; the G34 proof gates and
separate boot modes; and the service's process/PID/object ownership gates.
AppleClang's constructor resides in `__StaticInit`, so the bundled Mach-O parser
accepts that executable instruction section as well as `__text`. Its observed
symbol is `__GLOBAL__sub_I_ZiyiRuntimeService.cpp`, with two leading underscores.

`python test_audit.py` exercises exact source acceptance and mutation refusal,
compile-command refusal cases, implicit-C scope and object uniqueness, and
synthetic linked-code/DSB refusal cases.
These checker tests do not qualify a compiled backend or native hardware.
Even a later `G36_V5_BACKEND_FULL_KERNEL_PASS` does not prove native GPU execution,
Metal publication, or accelerated iOS UI; those result fields remain false.

`capture_objects.py` uses the same genuine-log layout and resolver as the
post-link auditor. Capture all eight objects before any post-link audit:

```sh
python tools/ziyi-g36-runtime/backend-audit/capture_objects.py \
  --objects-root dxb/build/xnu.obj \
  --build-log u1-evidence/g36-full-build.log \
  --out u1-evidence/g36-objects
```

The captured root preserves the actual configuration-relative hierarchy. The
post-link auditor can use either the original xnu.obj root or the captured
root. Capture records hashes and readback only; code qualification follows.

`qualify_batch2.py --ci <downloaded-second-CI> --out <new-evidence>` checks the
second real log and actual kernel. Eight compile invocations, eight TU code
witnesses, six linked handoff edges, PM4/admission callers and original SQE
STR/DSB pass. A clearly labelled synthetic fixture populates the exact object
paths proven by that genuine log, then tests all eight captures/readbacks and
shared resolution. It reproduces the previous failed parent-name predicate.
Both original failed CI conclusions remain unchanged. Their absent object
artifacts cannot be qualified retrospectively; no full kernel qualification is
claimed by these local checks. The next source CI must capture actual objects.
