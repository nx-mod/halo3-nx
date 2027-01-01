// halo3 - keeps the player's halo3.toml up to date (halo3_config.h).

#include "halo3_config.h"

#include <set>
#include <vector>

namespace halo3::config {
namespace {

struct Line {
  enum Kind { kOther, kBlank, kComment, kSection, kSetting } kind = kOther;
  std::string name;  // of the section, or of the setting with its section: "gpu.deko.perfil_gpu_s"
};

std::string_view Trim(std::string_view s) {
  const size_t a = s.find_first_not_of(" \t\r");
  return a == std::string_view::npos ? std::string_view() : s.substr(a, s.find_last_not_of(" \t\r") - a + 1);
}

// Without the spaces and quotes TOML allows: `gpu . "deko"` is gpu.deko.
std::string Name(std::string_view s) {
  std::string out;
  for (const char c : s) {
    if (c != ' ' && c != '\t' && c != '"' && c != '\'') out += c;
  }
  return out;
}

std::vector<std::string_view> Split(std::string_view text) {
  std::vector<std::string_view> out;
  while (!text.empty()) {
    const size_t end = text.find('\n');
    out.push_back(text.substr(0, end));
    text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
  }
  return out;
}

Line Read(std::string_view raw, std::string& section) {
  const std::string_view s = Trim(raw);
  if (s.empty()) return {Line::kBlank, {}};
  if (s.front() == '#') return {Line::kComment, {}};
  if (s.front() == '[') {
    const size_t end = s.find(']');
    if (end == std::string_view::npos || s.starts_with("[[")) return {};
    section = Name(s.substr(1, end - 1));
    return {Line::kSection, section};
  }
  const size_t equals = s.find('=');
  if (equals == std::string_view::npos) return {};
  const std::string key = Name(s.substr(0, equals));
  return {Line::kSetting, section.empty() ? key : section + "." + key};
}

}  // namespace

std::string AddMissing(std::string_view player, std::string_view shipped, const Rename& rename) {
  if (player.find("\"\"\"") != std::string_view::npos || player.find("'''") != std::string_view::npos) return {};
  const std::string eol = player.find("\r\n") != std::string_view::npos ? "\r\n" : "\n";

  // What the player has, and the line after which each of their sections ends.
  const auto lines = Split(player);
  std::set<std::string> has;
  std::vector<std::pair<std::string, size_t>> ends;
  std::string section;
  for (size_t i = 0; i < lines.size(); ++i) {
    const Line line = Read(lines[i], section);
    if (line.kind == Line::kSection) ends.emplace_back(line.name, i);
    if (line.kind == Line::kSetting) has.insert(rename ? rename(line.name) : line.name);
    if (line.kind != Line::kBlank && line.kind != Line::kComment && !ends.empty()) ends.back().second = i;
  }

  // What is missing, by section, with the comment right above each.
  std::vector<std::pair<std::string, std::string>> missing;
  std::string comment;
  section.clear();
  for (const std::string_view raw : Split(shipped)) {
    const Line line = Read(raw, section);
    if (line.kind == Line::kComment) {
      comment += std::string(Trim(raw)) + eol;
      continue;
    }
    if (line.kind == Line::kSetting && !has.contains(line.name)) {
      if (missing.empty() || missing.back().first != section) missing.emplace_back(section, std::string());
      missing.back().second += eol + comment + std::string(Trim(raw)) + eol;
    }
    comment.clear();
  }
  if (missing.empty()) return {};

  std::string out, tail;
  std::vector<std::string> after(lines.size());
  for (const auto& [name, text] : missing) {
    std::string* place = nullptr;
    for (const auto& [own, end] : ends) {
      if (own == name) place = &after[end];
    }
    if (place) {
      *place += text;
    } else {
      tail += eol + "[" + name + "]" + eol + text.substr(eol.size());
    }
  }
  for (size_t i = 0; i < lines.size(); ++i) {
    out += lines[i];
    if (i + 1 < lines.size() || player.ends_with('\n') || !after[i].empty() || !tail.empty()) {
      out += lines[i].ends_with('\r') || eol == "\n" ? "\n" : eol;
    }
    out += after[i];
  }
  return out + tail;
}

}  // namespace halo3::config
