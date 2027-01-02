// odst - what online play needs to know of ODST (halo3_online.h).

#include "generated/default/halo3_pch.h"

#include <rex/ppc/hook.h>

#include "halo3_title_online.h"

namespace halo3::online {
// The tag: of the first player's profile, as sub_8209A940 reads it. Connected: read by sub_8209AB48, set by sub_821E0350.
const Game kGame{.service_tag = 0x831A8480 + 8 + 730, .connected = 0x828D631E, .network_started = 0x828D64B1};
}  // namespace halo3::online

REX_EXTERN(__imp__sub_8253C830);
REX_HOOK_RAW(sub_8253C830) {  // makes a service tag up, to r3
  const auto to = ctx.r3.u32;
  __imp__sub_8253C830(ctx, base);
  halo3::online::TagMadeUp(to);
}
