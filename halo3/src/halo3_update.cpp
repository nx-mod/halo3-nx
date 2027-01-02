// halo3 - the updater (halo3_update.h). HTTPS goes through the console's own TLS service, so the program carries no TLS
// library. The requests follow haloce-nx's host_https.c and host_update.c (CC0).

#include "halo3_update.h"

#include <array>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <system_error>

#include <rex/platform.h>

#if REX_PLATFORM_SWITCH
#include <netdb.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <switch.h>

#include <rex/platform/switch_console.h>

#include "halo3_update_roots.h"
#endif

namespace halo3::update {

namespace {

bool Parse(std::string_view text, std::array<int, 3>& out) {
  if (text.starts_with('v')) text.remove_prefix(1);
  for (size_t i = 0; i < out.size(); ++i) {
    size_t n = 0;
    out[i] = 0;
    while (n < text.size() && n < 6 && std::isdigit(static_cast<unsigned char>(text[n]))) out[i] = out[i] * 10 + (text[n++] - '0');
    if (!n) return false;
    text.remove_prefix(n);
    if (i + 1 < out.size()) {
      if (!text.starts_with('.')) return false;
      text.remove_prefix(1);
    }
  }
  return text.empty();
}

}  // namespace

int Compare(std::string_view a, std::string_view b) {
  std::array<int, 3> x, y;
  if (!Parse(a, x) || !Parse(b, y)) return 0;
  for (size_t i = 0; i < x.size(); ++i) {
    if (x[i] != y[i]) return x[i] > y[i] ? 1 : -1;
  }
  return 0;
}

std::string TagOf(std::string_view address) {
  constexpr std::string_view kBefore = "/releases/tag/";
  const size_t at = address.find(kBefore);
  return at == std::string_view::npos ? std::string() : std::string(address.substr(at + kBefore.size()));
}

std::string NewestTag(std::string_view list, std::string_view prefix) {
  const std::string before = "refs/tags/" + std::string(prefix);
  std::string_view newest;
  for (size_t at = 0; (at = list.find(before, at)) != std::string_view::npos;) {
    at += before.size();
    const std::string_view version = list.substr(at, list.find('\n', at) - at);
    // Against a version lower than any: what is not one is equal to it.
    if (Compare(version, newest.empty() ? "0.0.0" : newest) > 0) newest = version;
  }
  return newest.empty() ? std::string() : std::string(prefix) + std::string(newest);
}

std::string SumOf(std::string_view list, std::string_view file) {
  while (!list.empty()) {
    const size_t end = list.find('\n');
    std::string_view line = list.substr(0, end);
    list.remove_prefix(end == std::string_view::npos ? list.size() : end + 1);
    if (line.ends_with('\r')) line.remove_suffix(1);
    // "<64 digits>  <name>", or " *<name>" for a file read as binary
    if (line.size() != 66 + file.size() || line.substr(66) != file || line[64] != ' ') continue;
    std::string sum(line.substr(0, 64));
    for (char& c : sum) {
      if (!std::isxdigit(static_cast<unsigned char>(c))) return {};
      c = char(std::tolower(static_cast<unsigned char>(c)));
    }
    return sum;
  }
  return {};
}

std::vector<std::string> NewLines(std::string_view text, size_t width, size_t most) {
  std::vector<std::string> lines;
  while (!text.empty() && lines.size() < most) {
    const size_t end = text.find('\n');
    std::string line;
    for (const char c : text.substr(0, end)) {
      if (c >= ' ' && c < 127 && line.size() < width) line += c;
    }
    if (!line.empty()) lines.push_back(line);
    text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
  }
  return lines;
}

// The settings are read after this runs, so the one line is looked for here.
bool Wanted(std::string_view settings) {
  while (!settings.empty()) {
    const size_t end = settings.find('\n');
    std::string line;
    for (const char c : settings.substr(0, end)) {
      if (c == '#') break;
      if (!std::isspace(static_cast<unsigned char>(c))) line += c;
    }
    if (line == "auto_update=false" || line == "halo3.auto_update=false") return false;
    settings.remove_prefix(end == std::string_view::npos ? settings.size() : end + 1);
  }
  return true;
}

#if REX_PLATFORM_SWITCH

namespace {

constexpr char kLatest[] = "https://github.com/nx-mod/halo3-nx/releases/latest";
constexpr char kTags[] = "https://github.com/nx-mod/halo3-nx/info/refs?service=git-upload-pack";
constexpr char kDownload[] = "https://github.com/nx-mod/halo3-nx/releases/download/";
constexpr int kTimeoutSeconds = 8;
constexpr size_t kPiece = 64 * 1024;

struct Answer {
  int status = -1;  // -1: no answer, or one that stopped half way
  std::string location;
};
// Gets the body of a 200 in pieces, with its whole size (-1 if the server does not say). False stops the download.
using Body = std::function<bool(const char*, size_t, long long)>;

int Connect(const std::string& host) {
  addrinfo hints{}, *list = nullptr;
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  if (getaddrinfo(host.c_str(), "443", &hints, &list) != 0) return -1;
  int fd = -1;
  for (addrinfo* a = list; a && fd < 0; a = a->ai_next) {
    fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
    if (fd < 0) continue;
    const timeval limit{kTimeoutSeconds, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof(limit));
    if (connect(fd, a->ai_addr, a->ai_addrlen) != 0) {
      close(fd);
      fd = -1;
    }
  }
  freeaddrinfo(list);
  return fd;
}

std::string HeaderValue(std::string_view headers, std::string_view name) {
  size_t at = 0;
  while ((at = headers.find("\r\n", at)) != std::string_view::npos) {
    at += 2;
    std::string_view line = headers.substr(at, headers.find("\r\n", at) - at);
    if (line.size() <= name.size() || line[name.size()] != ':' || strncasecmp(line.data(), name.data(), name.size())) continue;
    line.remove_prefix(name.size() + 1);
    while (line.starts_with(' ')) line.remove_prefix(1);
    return std::string(line);
  }
  return {};
}

// One GET, HTTP/1.0 so that no answer comes in chunks.
Answer Ask(const std::string& url, const Body& body) {
  Answer answer;
  constexpr std::string_view kScheme = "https://";
  const size_t slash = url.find('/', kScheme.size());
  if (!url.starts_with(kScheme) || slash == std::string::npos) return answer;
  const std::string host = url.substr(kScheme.size(), slash - kScheme.size());
  const int fd = Connect(host);
  if (fd < 0) return answer;

  SslContext context;
  SslConnection connection;
  if (R_SUCCEEDED(sslCreateContext(&context, SslVersion_Auto))) {
    // Not fatal if it fails: the console's own roots may be enough.
    sslContextImportServerPki(&context, kRoots, sizeof(kRoots), SslCertificateFormat_Pem, nullptr);
    if (R_SUCCEEDED(sslContextCreateConnection(&context, &connection))) {
      sslConnectionSetOption(&connection, SslOptionType_DoNotCloseSocket, true);
      const std::string request = "GET " + url.substr(slash) + " HTTP/1.0\r\nHost: " + host +
                                  "\r\nUser-Agent: halo3-nx\r\nAccept: */*\r\nConnection: close\r\n\r\n";
      bool good = (socketSslConnectionSetSocketDescriptor(&connection, fd) >= 0 || errno == ENOENT) &&
                  R_SUCCEEDED(sslConnectionSetHostName(&connection, host.c_str(), u32(host.size()))) &&
                  R_SUCCEEDED(sslConnectionDoHandshake(&connection, nullptr, nullptr, nullptr, 0));
      for (size_t sent = 0; good && sent < request.size();) {
        u32 n = 0;
        good = R_SUCCEEDED(sslConnectionWrite(&connection, request.data() + sent, u32(request.size() - sent), &n)) && n;
        sent += n;
      }
      std::string piece(kPiece, '\0'), headers;
      const auto read = [&]() -> size_t {
        u32 n = 0;
        return R_SUCCEEDED(sslConnectionRead(&connection, piece.data(), u32(piece.size()), &n)) ? n : 0;
      };
      size_t end = std::string::npos;
      while (good && end == std::string::npos && headers.size() < kPiece) {
        const size_t n = read();
        if (!n) break;
        headers.append(piece, 0, n);
        end = headers.find("\r\n\r\n");
      }
      if (end != std::string::npos && headers.starts_with("HTTP/1.")) {
        const std::string rest = headers.substr(end + 4);
        headers.resize(end + 2);
        answer.status = std::atoi(headers.c_str() + 9);
        answer.location = HeaderValue(headers, "Location");
        if (answer.status == 200 && body) {
          const std::string size = HeaderValue(headers, "Content-Length");
          const long long total = size.empty() ? -1 : std::strtoll(size.c_str(), nullptr, 10);
          long long got = (long long)(rest.size());
          good = rest.empty() || body(rest.data(), rest.size(), total);
          while (good && (total < 0 || got < total)) {
            const size_t n = read();
            if (!n) break;
            got += (long long)(n);
            good = body(piece.data(), n, total);
          }
          if (!good || (total >= 0 && got != total)) answer.status = -1;
        }
      }
      sslConnectionClose(&connection);
    }
    sslContextClose(&context);
  }
  close(fd);
  return answer;
}

// A GET that follows GitHub's redirects to where the file is.
bool Fetch(std::string url, const Body& body) {
  for (int hop = 0; hop < 6; ++hop) {
    const Answer answer = Ask(url, body);
    if (answer.status == 200) return true;
    if (answer.status < 300 || answer.status >= 400 || answer.location.empty()) return false;
    url = answer.location.starts_with('/') ? url.substr(0, url.find('/', 8)) + answer.location : answer.location;
  }
  return false;
}

// The repository's latest release is always Halo 3's. The other games' are found by their tags.
std::string LatestTag(const Game& game) {
  if (std::string_view(game.tag) != "v") {
    std::string list;
    const bool read = Fetch(kTags, [&](const char* data, size_t n, long long) {
      list.append(data, n);
      return list.size() < 16 * kPiece;
    });
    return read ? NewestTag(list, game.tag) : std::string();
  }
  std::string url = kLatest;
  for (int hop = 0; hop < 3; ++hop) {  // more than one if the repository is renamed
    const Answer answer = Ask(url, {});
    if (answer.status < 300 || answer.status >= 400) return {};
    if (std::string tag = TagOf(answer.location); !tag.empty()) return tag;
    url = answer.location.starts_with('/') ? "https://github.com" + answer.location : answer.location;
  }
  return {};
}

// libnx's text console, before the game has the screen.
class Screen {
 public:
  Screen() {
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad_);
    appletSetAutoSleepDisabled(true);
  }
  ~Screen() {
    appletSetAutoSleepDisabled(false);
  }
  void Print(const std::string& text) {
    std::fputs(text.c_str(), stdout);
    std::fflush(stdout);
    consoleUpdate(nullptr);
  }
  bool Down(u64 buttons) {
    padUpdate(&pad_);
    return (padGetButtonsDown(&pad_) & buttons) != 0;
  }
  // True for A, false for B.
  bool Accepted() {
    while (appletMainLoop()) {
      padUpdate(&pad_);
      const u64 down = padGetButtonsDown(&pad_);
      if (down & HidNpadButton_A) return true;
      if (down & HidNpadButton_B) return false;
      svcSleepThread(16'666'667);
    }
    return false;
  }

 private:
  rex::platform::SwitchConsole console_;
  PadState pad_{};
};

// What the release brings, from the bottom of the screen up. Releases before 1.0.2 have no NEW.txt: nothing is shown.
void PrintNew(const std::string& tag, Screen& screen) {
  constexpr size_t kColumns = 80, kLastRow = 44, kMost = 20;  // libnx's console is 80x45
  std::string text;
  if (!Fetch(kDownload + tag + "/NEW.txt", [&](const char* data, size_t n, long long) {
        text.append(data, n);
        return text.size() < kPiece;
      })) {
    return;
  }
  const std::vector<std::string> lines = NewLines(text, kColumns - 4, kMost);
  if (lines.empty()) return;
  const auto at = [](size_t row) { return "\x1b[" + std::to_string(row) + ";1H  "; };
  size_t row = kLastRow - lines.size() + 1;
  std::string out = at(row - 2) + "New in this release";
  for (const std::string& line : lines) out += at(row++) + line;
  screen.Print(out + "\x1b[1;1H");
}

// The checksum of a file of the release; empty if the release does not have it, or cannot be read.
std::string SumInRelease(const std::string& tag, const char* file) {
  std::string list;
  const bool read = Fetch(kDownload + tag + "/SHA256SUMS.txt", [&](const char* data, size_t n, long long) {
    list.append(data, n);
    return list.size() < kPiece;
  });
  return read ? SumOf(list, file) : std::string();
}

// Downloads the release's program to `target`. Empty if it arrived whole, otherwise what went wrong.
std::string Download(const std::string& url, const std::string& wanted, const std::filesystem::path& target, Screen& screen) {
  std::FILE* file = std::fopen(target.string().c_str(), "wb");
  if (!file) return "The SD card cannot be written.";
  std::setvbuf(file, nullptr, _IOFBF, 512 * 1024);
  Sha256Context sha;
  sha256ContextCreate(&sha);
  long long got = 0, shown = -1;
  bool stopped = false, full = false;
  const bool arrived = Fetch(url, [&](const char* data, size_t n, long long total) {
    if (std::fwrite(data, 1, n, file) != n) {
      full = true;
      return false;
    }
    sha256ContextUpdate(&sha, data, n);
    got += (long long)(n);
    if (got / 1'000'000 != shown) {
      shown = got / 1'000'000;
      screen.Print("\r  " + std::to_string(shown) + (total > 0 ? " of " + std::to_string(total / 1'000'000) : "") +
                   " MB   (B stops)   ");
      stopped = screen.Down(HidNpadButton_B);
    }
    return !stopped;
  });
  const bool closed = std::fclose(file) == 0;
  if (stopped) return "Stopped.";
  if (full || !closed) return "The SD card is full or cannot be written.";
  if (!arrived) return "The download was cut off.";
  std::array<u8, SHA256_HASH_SIZE> hash;
  sha256ContextGetHash(&sha, hash.data());
  std::string sum;
  for (const u8 b : hash) {
    constexpr char kDigits[] = "0123456789abcdef";
    sum += kDigits[b >> 4];
    sum += kDigits[b & 15];
  }
  return sum == wanted ? std::string() : "The file did not arrive intact.";
}

// The old program is set aside until the new one is in place, so a failure never leaves the folder without one.
bool Install(const std::filesystem::path& fresh, const std::filesystem::path& program) {
  const std::string now = program.string(), old = now + ".old";
  std::remove(old.c_str());
  if (std::rename(now.c_str(), old.c_str()) != 0) return false;
  if (std::rename(fresh.string().c_str(), now.c_str()) != 0) {
    std::rename(old.c_str(), now.c_str());
    return false;
  }
  std::remove(old.c_str());
  return true;
}

bool Online() {
  if (R_FAILED(nifmInitialize(NifmServiceType_User))) return false;
  NifmInternetConnectionType type;
  NifmInternetConnectionStatus status;
  u32 strength;
  const bool online = R_SUCCEEDED(nifmGetInternetConnectionStatus(&type, &strength, &status)) &&
                      status == NifmInternetConnectionStatus_Connected;
  nifmExit();
  return online;
}

// A forwarder is a program of its own, which the console can start again. Under another game (R held while it starts) that
// would start the other game.
bool IsForwarder() {
  u64 id = 0;
  return R_SUCCEEDED(svcGetInfo(&id, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0)) && id >> 56 != 0x01 &&
         appletGetAppletType() == AppletType_Application;
}

// True if the new version is in place and the program should start again.
bool AskAndInstall(const Game& game, const std::filesystem::path& program) {
  const std::string tag = LatestTag(game);
  if (!tag.starts_with(game.tag)) return false;
  const std::string version = tag.substr(std::strlen(game.tag));
  if (Compare(version, HALO3_VERSION) <= 0) return false;
  const std::string sum = SumInRelease(tag, game.file);
  if (sum.empty()) return false;  // a tag whose release is not out yet
  Screen screen;
  PrintNew(tag, screen);
  screen.Print("\n  " + std::string(game.name) + ": version " + version + " is out. You have v" HALO3_VERSION ".\n\n  A: update now\n  B: not now\n\n");
  if (!screen.Accepted()) return false;
  const std::filesystem::path fresh = program.string() + ".new";
  std::string wrong = Download(kDownload + tag + "/" + game.file, sum, fresh, screen);
  if (wrong.empty() && !Install(fresh, program)) wrong = "The new version could not be put in place.";
  if (wrong.empty() && IsForwarder()) {
    screen.Print("\n\n  Updated. Starting the new version...\n");
    svcSleepThread(1'500'000'000);
    return true;
  }
  if (wrong.empty()) {
    screen.Print("\n\n  Updated. The new version runs the next time you start the game.\n\n  A: go on\n");
  } else {
    std::remove(fresh.string().c_str());
    screen.Print("\n\n  " + wrong + " Nothing was changed.\n\n  A: go on\n");
  }
  screen.Accepted();
  return false;
}

}  // namespace

void Offer(const Game& game, const std::filesystem::path& program, const std::filesystem::path& settings) {
  if (program.extension() != ".nro") return;
  {
    std::ifstream file(settings.string());
    if (!Wanted(std::string(std::istreambuf_iterator<char>(file), {}))) return;
  }
  if (!Online() || R_FAILED(socketInitializeDefault())) return;
  bool restart = false;
  if (R_SUCCEEDED(sslInitialize(1))) {
    restart = AskAndInstall(game, program);
    sslExit();
  }
  socketExit();
  // The console closes this program a moment after the call. If it refuses, the game goes on in the old version.
  if (restart && R_SUCCEEDED(appletRestartProgram(nullptr, 0))) svcSleepThread(10'000'000'000);
}

#else

void Offer(const Game&, const std::filesystem::path&, const std::filesystem::path&) {}

#endif

}  // namespace halo3::update
