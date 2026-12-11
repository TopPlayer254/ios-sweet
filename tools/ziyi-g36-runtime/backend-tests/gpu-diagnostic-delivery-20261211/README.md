This packer creates a new diagnostic capsule with flags 3. It preserves G36
versioned Metal/app roots, relative content identities, full SHA-256 checks, and
the final commit marker. It adds exactly two ordinary files:

- `/usr/libexec/ziyi-gpu-buddy-register-20261211`, mode 0755, identity `R/Registrar`.
- `/System/Library/LaunchDaemons/org.ziyi.gpu-buddy-register-20261211.plist`, mode 0644, identity `D/LaunchDaemon`.

Those parents must already exist. All capsule directory entries belong inside
the two versioned app/Metal roots. The launchd job has a fixed registrar argument
and contains no versioned app path or app hash, avoiding a content/path cycle.

```
python pack.py --metal Metal.bundle --buddy GPUBuddy.app --registrar Registrar --launchd launchd.plist --out NEW_DIRECTORY
python test-host.py --source-root XNU_FILES --out NEW_TEST_DIRECTORY --cc cc
```

The packer checks the registrar's thin ARM64 MH_EXECUTE header and the fixed
launchd dictionary. Header inspection does not validate signatures or qualify an
Apple artifact. Independent binary, receiver, target ABI, and native execution
qualification remain required. Creating a capsule does not install it.

The portable host test freezes and compiles the actual staged `assets.c` with
the existing pinned SHA-256 implementation under ASAN/UBSAN. It reuses the
existing in-memory VFS model, adding only the two preexisting parent directories
and flags-3 acceptance in that model. Fixtures are synthetic Mach-O headers.
Old packer/source/evidence files are unchanged.
