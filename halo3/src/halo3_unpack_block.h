// halo3 - the loop that unpacks the map files, with halo3_unpack.h: half of the loading thread's work. The code is the same in
// Halo 3, ODST and Mythic, at other addresses: each game hooks its own to this, after including its own halo3_pch.h.
#pragma once

#include <rex/ppc/hook.h>

#include "halo3_unpack.h"

namespace halo3::unpack {

// (stream r3): unpacks a block whose codes are ready, to its end. It may have to wait for more data, in the
// middle, by leaving this fiber: only the game's loop does that. The stream's fields were named by halo-3-recomp.
inline void Block(PPCContext& __restrict ctx, uint8_t* base, PPCFunc* game) {
  constexpr uint32_t kCodes = 356, kDistances = 1380, kCodesTree = 3428, kDistancesTree = 5732;
  constexpr uint32_t kBits = 0, kCount = 8, kNext = 6148, kLeft = 6152, kBegin = 6156, kTo = 6160, kRoom = 6164;
  const uint32_t stream = ctx.r3.u32;
  const uint8_t* const at = REX_RAW_ADDR(stream);
  const uint32_t next = REX_LOAD_U32(stream + kNext), to = REX_LOAD_U32(stream + kTo), count = REX_LOAD_U32(stream + kCount);
  const int32_t left = int32_t(REX_LOAD_U32(stream + kLeft)), room = int32_t(REX_LOAD_U32(stream + kRoom));
  if (count < 32 && left > 0 && room > 0) {
    Place p{REX_LOAD_U64(stream + kBits), count + 32, REX_RAW_ADDR(next), size_t(left), REX_RAW_ADDR(to), size_t(room)};
    const bool end = Unpack({at + kCodes, at + kCodesTree}, {at + kDistances, at + kDistancesTree},
                            REX_RAW_ADDR(REX_LOAD_U32(stream + kBegin)), p);
    REX_STORE_U64(stream + kBits, p.bits);
    REX_STORE_U32(stream + kCount, p.count - 32);
    REX_STORE_U32(stream + kNext, next + (uint32_t(left) - uint32_t(p.left)));
    REX_STORE_U32(stream + kLeft, uint32_t(p.left));
    REX_STORE_U32(stream + kTo, to + (uint32_t(room) - uint32_t(p.room)));
    REX_STORE_U32(stream + kRoom, uint32_t(p.room));
    if (end) return;
  }
  game(ctx, base);
}

}  // namespace halo3::unpack
