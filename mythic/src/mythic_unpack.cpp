// mythic - the loop that unpacks the map files (halo3_unpack_block.h).

#include "generated/default/halo3_pch.h"  // REX_RAW_ADDR

#include "halo3_unpack_block.h"

REX_EXTERN(__imp__sub_8232B9A8);
REX_HOOK_RAW(sub_8232B9A8) { halo3::unpack::Block(ctx, base, __imp__sub_8232B9A8); }
