// mythic - the sound mixer's two functions (halo3_mixer.h).

#include "generated/default/halo3_pch.h"  // REX_RAW_ADDR

#include "halo3_mixer.h"

REX_HOOK_RAW(sub_826DC4D0) { halo3::mixer::Wait(ctx, base); }

#if defined(__aarch64__)
REX_HOOK_RAW(sub_826DB2D0) { halo3::mixer::Mix(ctx, base); }
#endif
