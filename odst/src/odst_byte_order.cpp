// odst - ODST's packets in the PC version's byte order (halo3_byte_order.h).

#include "generated/default/halo3_pch.h"  // REX_RAW_ADDR

#include "halo3_byte_order.h"

using namespace halo3::online::byte_order;

// By address, as Halo 3's: each of its copies has the same one here, in the same order of its function. Left out, as ODST sends
// less there: the place of a broken glass and of a projectile that stuck.
inline constexpr Site kGameSites[] = {
    {0x821CFF70, 288, Kind::kAddress}, {0x821D0778, 288, Kind::kAddress}, {0x821D1200, 64, Kind::k64},
    {0x821D145C, 64, Kind::k64}, {0x821DB888, 32, Kind::k32}, {0x821DB9EC, 32, Kind::k32},
    {0x821F28A4, 64, Kind::k64}, {0x821F28B8, 64, Kind::k64}, {0x821F29E0, 64, Kind::k64},
    {0x821FFB68, 64, Kind::k64}, {0x8220555C, 288, Kind::kAddress}, {0x82205574, 64, Kind::k64},
    {0x8220562C, 288, Kind::kAddress}, {0x8220564C, 64, Kind::k64}, {0x82206C5C, 64, Kind::k64},
    {0x82207704, 32, Kind::k32}, {0x8220772C, 32, Kind::k32}, {0x82207774, 32, Kind::k32},
    {0x82207890, 32, Kind::k32}, {0x822078BC, 32, Kind::k32}, {0x82207910, 32, Kind::k32},
    {0x82208620, 480, Kind::kDescription}, {0x822086B8, 480, Kind::kDescription}, {0x8220C914, 64, Kind::k64},
    {0x8220C968, 64, Kind::k64}, {0x8220C9F4, 64, Kind::k64}, {0x8220CA54, 64, Kind::k64},
    {0x8220D120, 64, Kind::k64}, {0x8220D12C, 64, Kind::k64}, {0x8220D158, 288, Kind::kAddress},
    {0x8220D1F8, 64, Kind::k64}, {0x8220D3D0, 64, Kind::k64}, {0x8220D3E0, 64, Kind::k64},
    {0x8220D414, 288, Kind::kAddress}, {0x8220D4BC, 64, Kind::k64}, {0x8220D690, 64, Kind::k64},
    {0x8220D6F0, 64, Kind::k64}, {0x8220D77C, 64, Kind::k64}, {0x8220D7D0, 64, Kind::k64},
    {0x8220DA3C, 288, Kind::kAddress}, {0x8220DAA0, 288, Kind::kAddress}, {0x8220DB38, 288, Kind::kAddress},
    {0x8220DBB0, 288, Kind::kAddress}, {0x8220DC84, 288, Kind::kAddress}, {0x8220DD0C, 288, Kind::kAddress},
    {0x8220DDF8, 288, Kind::kAddress}, {0x8220DE34, 288, Kind::kAddress}, {0x8220DE90, 288, Kind::kAddress},
    {0x8220DEF0, 288, Kind::kAddress}, {0x8220DFBC, 288, Kind::kAddress}, {0x8220E030, 288, Kind::kAddress},
    {0x8220E7F4, 288, Kind::kAddress}, {0x8220E800, 64, Kind::k64}, {0x8220E80C, 64, Kind::k64},
    {0x8220EA60, 64, Kind::k64}, {0x8220EABC, 32, Kind::k32}, {0x8220EAE4, 32, Kind::k32},
    {0x8220EF24, 288, Kind::kAddress}, {0x8220EF34, 64, Kind::k64}, {0x8220EF44, 64, Kind::k64},
    {0x8220F0C8, 64, Kind::k64}, {0x8220F120, 32, Kind::k32}, {0x8220F14C, 32, Kind::k32},
    {0x8220F740, 288, Kind::kAddress}, {0x8220F8FC, 64, Kind::k64}, {0x8220F924, 32, Kind::k32},
    {0x8220F94C, 32, Kind::k32}, {0x8220FA28, 288, Kind::kAddress}, {0x8220FAC4, 64, Kind::k64},
    {0x8220FAD4, 32, Kind::k32}, {0x8220FB00, 32, Kind::k32}, {0x8220FD4C, 288, Kind::kAddress},
    {0x8220FDA0, 288, Kind::kAddress}, {0x8220FE38, 288, Kind::kAddress}, {0x8220FE98, 288, Kind::kAddress},
    {0x822106CC, 64, Kind::k64}, {0x822106DC, 64, Kind::k64}, {0x82210790, 64, Kind::k64},
    {0x82211694, 32, Kind::k32}, {0x822116BC, 32, Kind::k32}, {0x822116F8, 32, Kind::k32},
    {0x82211724, 32, Kind::k32}, {0x8223ED74, 288, Kind::k32}, {0x8223EF60, 288, Kind::k32},
    {0x82252050, 96, Kind::k32}, {0x822524DC, 96, Kind::k32}, {0x822549AC, 16, Kind::k16},
    {0x82254AE4, 32, Kind::k32}, {0x82254B44, 32, Kind::k32}, {0x82257564, 32, Kind::k32},
    {0x822575F0, 32, Kind::k32}, {0x8225AC38, 16, Kind::k16}, {0x8225ACA8, 16, Kind::k16},
    {0x8225C26C, 32, Kind::k32}, {0x8225C2BC, 32, Kind::k32}, {0x8238E5A4, 32, Kind::k32},
    {0x8238E5E0, 32, Kind::k32}, {0x8238E694, 16, Kind::k16}, {0x8238E714, 32, Kind::kTail16},
    {0x8238EB28, 32, Kind::k32}, {0x8238EB6C, 32, Kind::k32}, {0x8238EC40, 16, Kind::k16},
    {0x8238ECD0, 32, Kind::kTail16},
};
static_assert(std::ranges::adjacent_find(kGameSites, std::ranges::greater_equal{}, &Site::address) == std::end(kGameSites));

// The game's: c_bitstream's copies of memory, and the functions around them.
REX_EXTERN(__imp__sub_82367270);
REX_EXTERN(__imp__sub_82367320);
REX_EXTERN(__imp__sub_823675A8);
REX_EXTERN(__imp__sub_823678D8);
REX_EXTERN(__imp__sub_821FFB68);
REX_EXTERN(__imp__sub_82254958);
REX_EXTERN(__imp__sub_8223E460);
REX_EXTERN(__imp__sub_8223E568);

REX_HOOK_RAW(sub_82367270) { WriteBits(ctx, base, __imp__sub_82367270, kGameSites); }
REX_HOOK_RAW(sub_82367320) { ReadBits(ctx, base, __imp__sub_82367320, kGameSites); }
REX_HOOK_RAW(sub_823675A8) { WriteValue(ctx, base, __imp__sub_823675A8, kGameSites); }
REX_HOOK_RAW(sub_823678D8) { ReadValue(ctx, base, __imp__sub_823678D8, kGameSites); }

REX_HOOK_RAW(sub_821FFB68) { EndsInCopy(ctx, base, __imp__sub_821FFB68, 0x821FFB68); }  // the match's number
REX_HOOK_RAW(sub_82254958) { EndsInCopy(ctx, base, __imp__sub_82254958, 0x82254958); }  // a group of broken glass
REX_HOOK_RAW(sub_8223E460) { Film(ctx, base, __imp__sub_8223E460); }  // simulation_player_update_encode
REX_HOOK_RAW(sub_8223E568) { Film(ctx, base, __imp__sub_8223E568); }  // and decode
