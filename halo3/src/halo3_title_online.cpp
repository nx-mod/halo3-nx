// halo3 - what online play needs to know of Halo 3 (halo3_online.h).

#include "generated/default/halo3_pch.h"

#include <rex/ppc/hook.h>

#include "halo3_title_online.h"

namespace halo3::online {
// The tag: of the first player's profile (sub_8247D3C0). Connected: read by sub_8208A9D8, set by sub_823B2788.
const Game kGame{.service_tag = 0x831401E8 + 8 + 240, .connected = 0x828086B6, .network_started = 0x82809DF1};
}  // namespace halo3::online

REX_EXTERN(__imp__sub_8247D988);
REX_HOOK_RAW(sub_8247D988) {  // makes a service tag up, to r3
  const auto to = ctx.r3.u32;
  __imp__sub_8247D988(ctx, base);
  halo3::online::TagMadeUp(to);
}
