G36 v5 backend audit, generation 2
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
object basename uniquely. Genuine XNU C_RULE commands omit `-o`: only a single
flat `iokit/Kernel/*.c` input may infer its basename `.o` output. That object must
be found uniquely under a directory named `iokit`. C++ commands still require
their actual explicit output. This handles the three real C commands observed
in full build 47312502450 without changing their invocation evidence.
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

`qualify_existing.py --ci <downloaded-original-CI> --out <new-evidence>` also
checks the original genuine full log and actual `b1222899...` kernel. All eight
compile invocations, eight TU code witnesses, six linked handoff edges, PM4 and
admission callers and original SQE STR/DSB pass. It retains generation 1's
actual missing-`-o` refusal and the original failed CI conclusion. The original
run did not upload the eight objects, so this independent receipt explicitly
does not qualify object hashes or claim full kernel qualification. The next
source CI must capture all eight genuine objects before post-link audits.
