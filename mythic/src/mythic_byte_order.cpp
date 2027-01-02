// mythic - Mythic's packets in the PC version's byte order (halo3_byte_order.h).

#include "generated/default/halo3_pch.h"  // REX_RAW_ADDR

#include "halo3_byte_order.h"

using namespace halo3::online::byte_order;

// By address, as Halo 3's.
inline constexpr Site kGameSites[] = {
    {0x82256088, 32, Kind::k32}, {0x822560A8, 32, Kind::k32}, {0x82256140, 16, Kind::k16},
    {0x822561CC, 32, Kind::kTail16}, {0x822565E8, 32, Kind::k32}, {0x82256634, 32, Kind::k32},
    {0x82256724, 32, Kind::kTail16}, {0x82258118, 16, Kind::k16}, {0x823C5034, 288, Kind::k32},
    {0x823C523C, 288, Kind::k32}, {0x823DDD10, 288, Kind::kAddress}, {0x823DE4F0, 288, Kind::kAddress},
    {0x823DECA8, 64, Kind::k64}, {0x823DEEC8, 64, Kind::k64}, {0x82405F64, 288, Kind::kAddress},
    {0x82405F7C, 64, Kind::k64}, {0x82406048, 288, Kind::kAddress}, {0x8240606C, 64, Kind::k64},
    {0x82407C8C, 64, Kind::k64}, {0x82407CDC, 64, Kind::k64}, {0x82407D5C, 64, Kind::k64},
    {0x82407DB4, 64, Kind::k64}, {0x824084C4, 64, Kind::k64}, {0x824084D0, 64, Kind::k64},
    {0x824084FC, 288, Kind::kAddress}, {0x824085A4, 64, Kind::k64}, {0x82408764, 64, Kind::k64},
    {0x82408774, 64, Kind::k64}, {0x824087A8, 288, Kind::kAddress}, {0x82408854, 64, Kind::k64},
    {0x82408A38, 64, Kind::k64}, {0x82408A9C, 64, Kind::k64}, {0x82408B24, 64, Kind::k64},
    {0x82408B70, 64, Kind::k64}, {0x82408E9C, 288, Kind::kAddress}, {0x82408F34, 288, Kind::kAddress},
    {0x82408F80, 288, Kind::kAddress}, {0x82408FF8, 288, Kind::kAddress}, {0x824090CC, 288, Kind::kAddress},
    {0x82409158, 288, Kind::kAddress}, {0x824091E8, 288, Kind::kAddress}, {0x82409224, 288, Kind::kAddress},
    {0x82409280, 288, Kind::kAddress}, {0x824092E0, 288, Kind::kAddress}, {0x824093AC, 288, Kind::kAddress},
    {0x82409424, 288, Kind::kAddress}, {0x82409C9C, 288, Kind::kAddress}, {0x82409CA8, 64, Kind::k64},
    {0x82409CB4, 64, Kind::k64}, {0x82409F00, 64, Kind::k64}, {0x82409F40, 32, Kind::k32},
    {0x82409F4C, 32, Kind::k32}, {0x8240A3A8, 288, Kind::kAddress}, {0x8240A3B8, 64, Kind::k64},
    {0x8240A3C8, 64, Kind::k64}, {0x8240A568, 64, Kind::k64}, {0x8240A5C0, 32, Kind::k32},
    {0x8240A5F4, 32, Kind::k32}, {0x8240AC38, 288, Kind::kAddress}, {0x8240ADEC, 64, Kind::k64},
    {0x8240ADF8, 32, Kind::k32}, {0x8240AE04, 32, Kind::k32}, {0x8240AEE0, 288, Kind::kAddress},
    {0x8240AFA8, 64, Kind::k64}, {0x8240AFB8, 32, Kind::k32}, {0x8240AFEC, 32, Kind::k32},
    {0x8240B26C, 288, Kind::kAddress}, {0x8240B2B8, 288, Kind::kAddress}, {0x8240B348, 288, Kind::kAddress},
    {0x8240B3AC, 288, Kind::kAddress}, {0x8240BC2C, 64, Kind::k64}, {0x8240BC3C, 64, Kind::k64},
    {0x8240BCF0, 64, Kind::k64}, {0x8240CC78, 32, Kind::k32}, {0x8240CC84, 32, Kind::k32},
    {0x8240CCC0, 32, Kind::k32}, {0x8240CCF4, 32, Kind::k32}, {0x8240F444, 64, Kind::k64},
    {0x8240F458, 64, Kind::k64}, {0x8240F580, 64, Kind::k64}, {0x82428D48, 64, Kind::k64},
    {0x82428D6C, 64, Kind::k64}, {0x8242ABE0, 32, Kind::k32}, {0x8242ABEC, 32, Kind::k32},
    {0x8242AC18, 32, Kind::k32}, {0x8242AD48, 32, Kind::k32}, {0x8242AD7C, 32, Kind::k32},
    {0x8242ADE4, 32, Kind::k32}, {0x8242BBEC, 480, Kind::kDescription}, {0x8242BC98, 480, Kind::kDescription},
    {0x8243A868, 32, Kind::k32}, {0x8243A9E8, 32, Kind::k32}, {0x82441158, 96, Kind::k32},
    {0x82441620, 96, Kind::k32}, {0x82443A0C, 32, Kind::kTail16}, {0x82443A84, 32, Kind::kTail16},
    {0x82443C50, 16, Kind::k16}, {0x82443C84, 16, Kind::k16}, {0x82443D68, 32, Kind::k32},
    {0x82443DD0, 32, Kind::k32}, {0x82446A08, 32, Kind::k32}, {0x82446A9C, 32, Kind::k32},
    {0x8244A290, 16, Kind::k16}, {0x8244A30C, 16, Kind::k16}, {0x8244B9B4, 32, Kind::k32},
    {0x8244C5B0, 32, Kind::k32}, {0x8244D78C, 32, Kind::kTail16}, {0x8244D848, 32, Kind::kTail16},
};
static_assert(std::ranges::adjacent_find(kGameSites, std::ranges::greater_equal{}, &Site::address) == std::end(kGameSites));

// The game's: c_bitstream's copies of memory, and the functions around them.
REX_EXTERN(__imp__sub_82231D70);
REX_EXTERN(__imp__sub_82231E28);
REX_EXTERN(__imp__sub_822320A8);
REX_EXTERN(__imp__sub_822323D0);
REX_EXTERN(__imp__sub_82428D48);
REX_EXTERN(__imp__sub_82443C50);
REX_EXTERN(__imp__sub_823C4730);
REX_EXTERN(__imp__sub_823C4818);

REX_HOOK_RAW(sub_82231D70) { WriteBits(ctx, base, __imp__sub_82231D70, kGameSites); }
REX_HOOK_RAW(sub_82231E28) { ReadBits(ctx, base, __imp__sub_82231E28, kGameSites); }
REX_HOOK_RAW(sub_822320A8) { WriteValue(ctx, base, __imp__sub_822320A8, kGameSites); }
REX_HOOK_RAW(sub_822323D0) { ReadValue(ctx, base, __imp__sub_822323D0, kGameSites); }

REX_HOOK_RAW(sub_82428D48) { EndsInCopy(ctx, base, __imp__sub_82428D48, 0x82428D48); }  // the match's number
REX_HOOK_RAW(sub_82443C50) { EndsInCopy(ctx, base, __imp__sub_82443C50, 0x82443C50); }  // a group of broken glass
REX_HOOK_RAW(sub_823C4730) { Film(ctx, base, __imp__sub_823C4730); }  // simulation_player_update_encode
REX_HOOK_RAW(sub_823C4818) { Film(ctx, base, __imp__sub_823C4818); }  // and decode
