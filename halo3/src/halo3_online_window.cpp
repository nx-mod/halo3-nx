// halo3 - the window of online play (halo3_online_window.h).
//
// What asks the server runs on the client's own thread (port_live_post), never here: the window draws the last answer.
#include "halo3_online_window.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <imgui.h>

#include <rex/input_keys.h>
#include <rex/logging/log_category.h>
#include <rex/platform.h>
#include <rex/utility.h>

#include "../online/invites.h"
#include "../online/sessions.h"
#include "halo3_online.h"
#if REX_PLATFORM_SWITCH
#include "xam/switch_keyboard.h"
#endif
extern "C" {
#include "../online/reloaded/online/live.h"
}

namespace halo3::online::window {
namespace {

using Clock = std::chrono::steady_clock;
constexpr char kName[] = "online";
constexpr auto kRefresh = std::chrono::seconds(8), kNotice = std::chrono::seconds(8);

struct OpenGame {
  port_invite invite;  // as an invite to it
  unsigned players, room;
};

struct State {
  std::mutex mutex;
  std::vector<port_live_friend> friends;
  std::vector<port_live_friend_presence> online;  // of those friends, what each is doing
  unsigned long long player = 0;                   // the one the game asked about (ShowPlayer)
  std::vector<OpenGame> games;
  std::string status;  // how the last thing the player asked for went
  bool asking = false, typing = false;
  Clock::time_point asked{};
} g_state;

rex::ui::IUISystem* g_ui = nullptr;

void Say(std::string text) {
  std::scoped_lock lock(g_state.mutex);
  g_state.status = std::move(text);
}

// Runs it on the client's thread, where it may wait for the server.
void Ask(std::function<void()> work) {
  auto* const posted = new std::function<void()>(std::move(work));
  port_live_post(
      [](const void* data) {
        const std::unique_ptr<std::function<void()>> run(*static_cast<std::function<void()>* const*>(data));
        (*run)();
      },
      &posted, sizeof(posted));
}

std::string NameOf(unsigned characters) {
  std::string name;
  for (int shift = 24; shift >= 0; shift -= 8) {
    const char c = char(characters >> shift);
    if (c >= '0' && c <= 'z') name += c;
  }
  return name.empty() ? "A player" : name;
}

void Refresh() {
  std::array<port_live_friend, 64> friends{};
  unsigned count = 0;
  const bool have_friends = port_live_friends(friends.data(), friends.size(), &count) == 0;
  std::array<port_live_friend_presence, 64> online{};
  const unsigned online_count = port_live_friends_online(online.data(), online.size(), nullptr);
  std::array<port_live_search_result, 16> found{};
  std::array<unsigned, 16> names{};
  unsigned games = 0;
  const bool have_games = port_live_open_lobbies(found.data(), names.data(), found.size(), &games) == 0;

  std::scoped_lock lock(g_state.mutex);
  if (have_friends) {
    g_state.friends.assign(friends.begin(), friends.begin() + count);
    g_state.online.assign(online.begin(), online.begin() + online_count);
  }
  if (have_games) {
    g_state.games.clear();
    for (unsigned i = 0; i < games; ++i) {
      OpenGame game{};
      std::memcpy(game.invite.session, found[i].xnkid, 8);
      std::memcpy(game.invite.session + 8, found[i].xnaddr, 36);
      std::memcpy(game.invite.session + 44, found[i].xnkey, 16);
      game.invite.session_class = PORT_INVITE_CLASS_LIVE;
      game.invite.title_id = PORT_INVITE_TITLE_ID;
      std::snprintf(game.invite.inviter, sizeof(game.invite.inviter), "%s", NameOf(names[i]).c_str());
      game.players = found[i].filled_public + found[i].filled_private;
      game.room = found[i].open_public;
      g_state.games.push_back(game);
    }
  }
  g_state.asking = false;
  g_state.asked = Clock::now();
}

void RefreshSoon() {
  {
    std::scoped_lock lock(g_state.mutex);
    if (g_state.asking || Clock::now() - g_state.asked < kRefresh) return;
    g_state.asking = true;
  }
  Ask(Refresh);
}

void RefreshNow() {
  {
    std::scoped_lock lock(g_state.mutex);
    g_state.asked = {};
  }
  RefreshSoon();
}

void FriendAction(int action, unsigned long long xuid, std::string tag) {
  Ask([=] {
    port_live_friend who{};
    char why[160] = "";
    const int result = port_live_friend_action(action, xuid, tag.c_str(), &who, why, sizeof(why));
    const std::string name = who.gamertag[0] ? who.gamertag : tag;
    if (result == PORT_LIVE_REFUSED) {
      Say(why[0] ? why : "The server refused it.");
    } else if (result) {
      Say("The server did not answer.");
    } else if (who.kind == PORT_LIVE_FRIEND) {
      Say("You and " + name + " are friends now.");
    } else if (who.kind == PORT_LIVE_FRIEND_SENT) {
      Say("Friend request sent to " + name + ".");
    } else {
      Say(name + " is off the list.");
    }
    Refresh();
  });
}

// The console's keyboard waits for the player, so it has a thread of its own.
void TypeFriend() {
#if REX_PLATFORM_SWITCH
  {
    std::scoped_lock lock(g_state.mutex);
    if (std::exchange(g_state.typing, true)) return;
  }
  // Joined, never detached: the console's library has no pthread_detach, and std::thread ends the program when it fails.
  // The one before is over, or `typing` would be set.
  static std::jthread keyboard;
  keyboard = std::jthread([] {
    const auto tag = rex::xam::ShowSwitchKeyboard("Add a friend", "Their service tag in the game, such as A12", "", 15);
    if (tag && !tag->empty()) FriendAction(PORT_LIVE_FRIEND_ADD, 0, *tag);
    std::scoped_lock lock(g_state.mutex);
    g_state.typing = false;
  });
#endif
}

// The last message, on the UI thread alone.
class NoticeDialog final : public rex::ui::DialogBase {
 public:
  void Say(std::string title, std::string text) {
    text_ = std::move(title) + ": " + std::move(text);
    since_ = Clock::now();
    if (!shown_) shown_.emplace(g_ui->AddDialog(*this));
  }
  bool Draw(ImGuiIO& io) override {
    if (Clock::now() - since_ > kNotice) return false;
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, 24.0f), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.8f);
    if (ImGui::Begin("##online_notice", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                         ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing |
                         ImGuiWindowFlags_NoSavedSettings)) {
      ImGui::TextUnformatted(text_.c_str());
      ImGui::TextDisabled("L + R + Minus opens the online window");
    }
    ImGui::End();
    return true;
  }
  void OnClose() override { shown_.reset(); }

 private:
  std::string text_;
  Clock::time_point since_;
  std::optional<rex::ScopeGuard> shown_;
} g_notice;

class Window final : public rex::ui::DialogBase {
 public:
  // The buttons are the window's while it is open, not the game's.
  bool WantsExclusiveInput() const override { return true; }

  void OnShow() override { RefreshNow(); }

  bool Draw(ImGuiIO& io) override {
    if (IsSignedIn()) RefreshSoon();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, 40.0f), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(720.0f, 600.0f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Online##overlay", nullptr, ImGuiWindowFlags_NoCollapse)) Contents();
    ImGui::End();
    if (!join_) return true;
    join_ = false;
    g_ui->ShowOverlay(kName, false);
    return true;
  }

 private:
  void Contents() {
    if (!IsSignedIn()) {
      const std::string name = PlayerName();
      ImGui::TextWrapped("Not signed in yet. %s", name.empty() ? "The name online is your service tag: choose it in the game."
                                                               : "Trying the server again every 15 seconds.");
      return;
    }
    std::vector<port_live_friend> friends;
    std::vector<port_live_friend_presence> online;
    std::vector<OpenGame> games;
    std::string status;
    unsigned long long player;
    {
      std::scoped_lock lock(g_state.mutex);
      friends = g_state.friends;
      online = g_state.online;
      player = g_state.player;
      games = g_state.games;
      status = g_state.status;
    }
    Lobby lobby;
    const bool in_lobby = CurrentLobby(&lobby);

    ImGui::Text("You are %s", PlayerName().c_str());
    if (!status.empty()) ImGui::TextWrapped("%s", status.c_str());

    if (player && player != port_live_xuid()) {
      const auto known = std::ranges::find(friends, player, &port_live_friend::xuid);
      ImGui::SeparatorText("The player you chose");
      if (known != friends.end()) {
        ImGui::Text("%s is in your list below.", known->gamertag);
      } else if (ImGui::Button("Ask them to be your friend")) {
        FriendAction(PORT_LIVE_FRIEND_ADD, player, "");
      }
      ImGui::Separator();
    }

    bool open = IsLobbyOpen();
    if (ImGui::Checkbox("Let anyone join my lobby", &open)) {
      Ask([open] { OpenLobby(open, PlayerName().c_str()); });
    }
    ImGui::TextDisabled(in_lobby ? "You are in a lobby others can join." : "Make an Xbox Live lobby in the game to invite others.");

    ImGui::SeparatorText("Invites");
    const auto invites = Invites();
    if (invites.empty()) ImGui::TextDisabled("None.");
    for (const port_invite& invite : invites) {
      ImGui::PushID(invite.id);
      ImGui::Text("%s", invite.inviter);
      ImGui::SameLine(260.0f);
      if (ImGui::Button("Join")) {
        Join(invite);
        Ask([invite] { Answered(invite, true); });
      }
      ImGui::SameLine();
      if (ImGui::Button("No")) Ask([invite] { Answered(invite, false); });
      ImGui::PopID();
    }

    ImGui::SeparatorText("Open games");
    if (games.empty()) ImGui::TextDisabled("None now.");
    for (size_t i = 0; i < games.size(); ++i) {
      ImGui::PushID(int(i));
      ImGui::Text("%s", games[i].invite.inviter);
      ImGui::SameLine(160.0f);
      ImGui::TextDisabled("%u in it, room for %u", games[i].players, games[i].room);
      ImGui::SameLine(420.0f);
      if (ImGui::Button("Join")) Join(games[i].invite);
      ImGui::PopID();
    }

    ImGui::SeparatorText("Friends");
    if (ImGui::Button("Add a friend")) TypeFriend();
    for (const port_live_friend& f : friends) {
      ImGui::PushID(int(f.xuid));
      ImGui::Text("%s", f.gamertag);
      ImGui::SameLine(160.0f);
      if (f.kind == PORT_LIVE_FRIEND_REQUEST) {
        ImGui::TextDisabled("wants to be your friend");
        ImGui::SameLine(420.0f);
        if (ImGui::Button("Yes")) FriendAction(PORT_LIVE_FRIEND_ACCEPT, f.xuid, f.gamertag);
        ImGui::SameLine();
        if (ImGui::Button("No")) FriendAction(PORT_LIVE_FRIEND_DECLINE, f.xuid, f.gamertag);
      } else if (f.kind == PORT_LIVE_FRIEND_SENT) {
        ImGui::TextDisabled("asked, no answer yet");
      } else {
        ImGui::TextDisabled(f.online == PORT_LIVE_IN_MATCH ? "in a match" : f.online ? "online" : "offline");
        ImGui::SameLine(420.0f);
        ImGui::BeginDisabled(!in_lobby || !f.online);
        if (ImGui::Button("Invite")) port_live_friend_invite(f.xuid, f.gamertag);
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Remove")) FriendAction(PORT_LIVE_FRIEND_REMOVE, f.xuid, f.gamertag);
        const auto doing = std::ranges::find(online, f.xuid, &port_live_friend_presence::xuid);
        if (f.online && doing != online.end() && doing->activity[0]) ImGui::TextDisabled("    %s", doing->activity);
      }
      ImGui::PopID();
    }
  }

  void Join(const port_invite& invite) {
    join_ = JoinInvite(invite);
    if (!join_) Say("That is the lobby you are in.");
  }

  bool join_ = false;  // the window closes, so that the game has the buttons
};

}  // namespace

void Add(rex::ui::IUISystem& ui) {
  static constexpr rex::ui::OverlayConfig kOverlay[] = {
      {kName, {rex::VirtualKey::kF8}, [](rex::ui::IUISystem&) -> std::unique_ptr<rex::ui::IDialog> {
         return std::make_unique<Window>();
       }}};
  if (const auto added = ui.AddOverlays(kOverlay); !added) {
    REXLOG_WARN("[online] no window: {}", added.error().message);
    return;
  }
  g_ui = &ui;
}

void Show() { ShowPlayer(0); }

void ShowPlayer(unsigned long long xuid) {
  {
    std::scoped_lock lock(g_state.mutex);
    g_state.player = xuid;
  }
  if (g_ui) g_ui->PostTask([] { g_ui->ShowOverlay(kName, true); });
}

void Notice(const char* title, const char* text) {
  if (!g_ui) return;
  g_ui->PostTask([title = std::string(title), text = std::string(text)] { g_notice.Say(title, text); });
}

}  // namespace halo3::online::window
