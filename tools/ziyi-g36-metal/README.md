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

## Explicit IOSurface copy path

The controlled v3 build selects a separate IOSurface-only bridge API. It never
attempts to import these WB pages. The pinned runtime allocates its own GPU
buffer, copies CPU changes before submission, and merges GPU changes into the
retained exact IOSurface allocation after the batch completion and before
handlers/waiters. The existing ordinary no-copy Metal API is unchanged.

This reuses the runtime's actual CopiedBuffers implementation, including byte
conflict handling and retained lifetimes. It adds an explicit constructor
which does not require VK_EXT_external_memory_host, and enables the same Mach
read-overwrite validation on iOS that the runtime used on macOS. Allocation,
device, submission and fence failures remain errors; an IOSurface copy is not
a GPU success receipt. This initial copy path has an O(live surface bytes)
cost per commit and completion and is not a 60/120fps performance claim.

This board's own ICD initialization uses sysmem,noubwc,nobin,nolrz. The previous
process TU_DEBUG environment is restored when that initialization scope exits.
Actual iOS16 compile, runtime shader support, IOSurface output and UI speed
remain subject to real CI and phone evidence.

Copying covers exactly IOSurfaceGetAllocSize bytes, including allocations smaller
than 16KiB; it does not round into adjacent pages. True page imports keep the
separate strict whole-16KiB allocation rule.

Publication stays disabled until an adjacent marker is explicitly installed.
The marker path derives from the plugin's own dladdr image: the original
NativeAdrenoMetal.bundle uses NativeAdrenoMetal.publish; the controlled
NativeAdrenoMetal-g36-<eight lowercase hex digits>.bundle uses the corresponding
versioned .publish name. Other names, traversal and truncated paths are refused.
