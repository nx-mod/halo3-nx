// mythic - what online play needs to know of Mythic (halo3_online.h).

#include "generated/default/halo3_pch.h"

#include <rex/ppc/hook.h>

#include "halo3_title_online.h"

namespace halo3::online {
// The tag: of the first player's profile, as sub_8209A590 finds it. Connected: read by sub_8209A960, set by sub_823C8B98.
const Game kGame{.service_tag = 0x8319CB88 + 8 + 492, .connected = 0x82829706, .network_started = 0x8282B921};
}  // namespace halo3::online

REX_EXTERN(__imp__sub_82494940);
REX_HOOK_RAW(sub_82494940) {  // makes a service tag up, to r3
  const auto to = ctx.r3.u32;
  __imp__sub_82494940(ctx, base);
  halo3::online::TagMadeUp(to);
}
