# G36 iOS16 Metal userspace producer

This source package builds real ARM64 iOS16 binaries: the Mesa Turnip Darwin
backend, the patched metal2vulkan Rust bridge, and NativeAdrenoMetal.bundle.
It does not install files on a phone or create the publication marker.

The exact source inventory is in `source-manifest.json`. The compiler fetches
the pinned Mesa and translator commits; every recorded patch is inversely
checked against the original source. The upstream translator has no Cargo.lock.
The first CI preserves its generated lock and compiles with that lock in
`--locked --offline` mode. Pass a retained lock through `--cargo-lock` to
reproduce that dependency resolution; do not silently regenerate a supplied
lock. SDK/tool versions and binary signatures are recorded in the evidence.

The ordinary policy permits backboardd only. This controlled G36 build opts in
the exact GPUBuddy executable as a second client; it permits no wildcard or
clients file. A740 command replay, donor scanout integration and private
QuartzCore address writes are compile-time disabled. Unsupported capabilities
are not forced on. The driver ABI is pinned to the matching kernel interface.

CPU backing pages are 16KiB; GPU translations and logical BO sizes remain 4KiB.
Controlled CPU mappings must return the exact complete owned backing. Imports
must be whole owned CPU pages and cannot expand into neighboring allocations.
The initial backend can withhold HostImport and coherent-WB capabilities.
Such an import refusal is not interpreted as GPU success.

Build success proves compilation, linking, target platform, exports and signing.
It does not prove target iOS16 runtime compatibility, an IOKit connection,
GPU fences, IOSurface behavior, CoreAnimation or accelerated SpringBoard.
Those require actual-phone evidence and remain separately gated.
