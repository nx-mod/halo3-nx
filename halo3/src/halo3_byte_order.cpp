// halo3 - Halo 3's packets in the PC version's byte order (halo3_byte_order.h; the table is in ../online/byte_order.h).

#include "generated/default/halo3_pch.h"  // REX_RAW_ADDR

#include "halo3_byte_order.h"

using namespace halo3::online::byte_order;

// The game's: c_bitstream's copies of memory, and the functions around them.
REX_EXTERN(__imp__sub_82221228);
REX_EXTERN(__imp__sub_822212E0);
REX_EXTERN(__imp__sub_82221560);
REX_EXTERN(__imp__sub_82221888);
REX_EXTERN(__imp__sub_82413678);
REX_EXTERN(__imp__sub_8242CEF8);
REX_EXTERN(__imp__sub_823AE320);
REX_EXTERN(__imp__sub_823AE408);

REX_HOOK_RAW(sub_82221228) { WriteBits(ctx, base, __imp__sub_82221228, kSites); }
REX_HOOK_RAW(sub_822212E0) { ReadBits(ctx, base, __imp__sub_822212E0, kSites); }
REX_HOOK_RAW(sub_82221560) { WriteValue(ctx, base, __imp__sub_82221560, kSites); }
REX_HOOK_RAW(sub_82221888) { ReadValue(ctx, base, __imp__sub_82221888, kSites); }

REX_HOOK_RAW(sub_82413678) { EndsInCopy(ctx, base, __imp__sub_82413678, 0x82413678); }  // the match's number
REX_HOOK_RAW(sub_8242CEF8) { EndsInCopy(ctx, base, __imp__sub_8242CEF8, 0x8242CEF8); }  // a group of broken glass
REX_HOOK_RAW(sub_823AE320) { Film(ctx, base, __imp__sub_823AE320); }  // simulation_player_update_encode
REX_HOOK_RAW(sub_823AE408) { Film(ctx, base, __imp__sub_823AE408); }  // and decode
