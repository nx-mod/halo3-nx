// halo3 - the window of online play: friends, invites and open games. L + R + Minus opens it, and so does the game's own
// list of friends.
#pragma once

#include <rex/ui/ui_system.h>

namespace halo3::online::window {

/** Gives the window to the UI. Once, on the UI thread, when online play is on. */
void Add(rex::ui::IUISystem& ui);

/** Opens it, from any thread. */
void Show();

/** Opens it for a player the game names (their gamer card on an Xbox 360), to ask them to be a friend. */
void ShowPlayer(unsigned long long xuid);

/** A message for the player, from any thread: it stays on the screen a few seconds. */
void Notice(const char* title, const char* text);

}  // namespace halo3::online::window
