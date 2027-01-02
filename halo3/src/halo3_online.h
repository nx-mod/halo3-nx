// halo3 - online play: with [halo3] online = true, the title's network, session and sign-in calls go to the client in
// ../online instead of the SDK's, which answers as a console with no network.
#pragma once

namespace halo3::online {

void Start();  // once the title is loaded, before its first call
void Stop();
bool Running();

}  // namespace halo3::online
