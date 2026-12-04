// SPDX-License-Identifier: MIT
#pragma once

// The board build selects the kernel ABI include directory and overrides these
// defaults when its GPU or display interface differs from the A740 stack.
#ifndef NATIVE_ADRENO_SCANOUT_COPY
#define NATIVE_ADRENO_SCANOUT_COPY 0
#endif

#ifndef NATIVE_ADRENO_QUARTZCORE_DISPLAY_STATE
#define NATIVE_ADRENO_QUARTZCORE_DISPLAY_STATE 0
#endif

#ifndef NATIVE_ADRENO_A740_REPLAY
#define NATIVE_ADRENO_A740_REPLAY 0
#endif

#ifndef NATIVE_ADRENO_TURNIP_DEBUG
#define NATIVE_ADRENO_TURNIP_DEBUG "sysmem,nocb"
#endif

#ifndef NATIVE_ADRENO_TURNIP_SMOKE_DEBUG
#define NATIVE_ADRENO_TURNIP_SMOKE_DEBUG "nocb"
#endif

// This board has no qualified A740 replay, scanout client or private QC offsets.
#if NATIVE_ADRENO_SCANOUT_COPY || NATIVE_ADRENO_QUARTZCORE_DISPLAY_STATE || NATIVE_ADRENO_A740_REPLAY
#error "Ziyi iOS16 build forbids unqualified A740/display paths"
#endif

// Explicit IOSurface copying is a board extension, never a global no-copy fallback.
#ifndef ZIYI_IOSURFACE_SHADOW
#define ZIYI_IOSURFACE_SHADOW 0
#endif
