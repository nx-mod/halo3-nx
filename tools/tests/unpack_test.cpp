// halo3_unpack.h against a plain loop that works as the game's, on data packed by zlib: the same bytes, nothing written
// beyond them, and the same place at the end of each block and wherever ours stops.
//
//   g++ -std=c++23 -O2 -Ihalo3/src tools/tests/unpack_test.cpp -lz -o /tmp/unpack && /tmp/unpack [file to pack]

#include <zlib.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <random>
#include <vector>

#include "halo3_unpack.h"

using namespace halo3::unpack;
using Bytes = std::vector<uint8_t>;

static void Check(bool good, const char* what) {
  if (!good) std::printf("DIFFERENT: %s\n", what), std::exit(1);
}

struct Table {
  Bytes table = Bytes(1024), tree = Bytes(4096);
  Codes codes() const { return {table.data(), tree.data()}; }
};
static int32_t Load(const Bytes& b, uint32_t i) { return detail::Entry(b.data(), i); }
static void Store(Bytes& b, uint32_t i, int32_t value) {
  const uint32_t big = std::byteswap(uint32_t(value));
  std::memcpy(&b.at(4 * size_t(i) + 3) - 3, &big, 4);
}

// As the game makes them: short codes at every place they begin, a tree with numbers from -1 down for the others.
static Table Make(const std::vector<int>& lengths) {
  Table t;
  uint32_t of_length[17] = {}, code[17] = {}, c = 0;
  for (int l : lengths) ++of_length[l];
  of_length[0] = 0;
  for (int l = 1; l <= 15; ++l) code[l] = c = (c + of_length[l - 1]) << 1;
  int32_t node = -1;
  const auto follow = [&](Bytes& b, uint32_t i) {
    if (!Load(b, i)) Store(b, i, node), node -= 2;
    return Load(b, i);
  };
  for (uint32_t i = 0; i < lengths.size(); ++i) {
    const int l = lengths[i];
    if (!l) continue;
    uint32_t turned = 0;
    for (uint32_t own = code[l]++, k = 0; k < uint32_t(l); ++k, own >>= 1) turned = turned << 1 | (own & 1);
    const int32_t entry = l << 16 | int32_t(i);
    if (l <= 8) {
      for (uint32_t at = turned; at < 256; at += 1u << l) Store(t.table, at, entry);
      continue;
    }
    int32_t n = follow(t.table, turned & 255);
    uint32_t rest = turned >> 8;
    for (int k = 9; k < l; ++k, rest >>= 1) n = follow(t.tree, (rest & 1) - uint32_t(n) - 1);
    Store(t.tree, (rest & 1) - uint32_t(n) - 1, entry);
  }
  return t;
}

static void Skip(Place& p, uint32_t n) {
  p.bits >>= n, p.count -= n;
  if (p.count >= 32) return;
  uint64_t word = 0;  // zeros after the end
  for (int i = 0; i < 4; ++i) {
    if (p.left) word |= uint64_t(*p.next++) << (8 * i), --p.left;
  }
  p.bits |= word << p.count, p.count += 32;
}
static uint32_t Take(Place& p, uint32_t n) {
  const uint32_t value = uint32_t(p.bits & ((1u << n) - 1));
  Skip(p, n);
  return value;
}
static uint32_t Symbol(Place& p, const Table& t) {
  int32_t entry = Load(t.table, p.bits & 255);
  for (uint64_t later = p.bits >> 8; entry < 0; later >>= 1) entry = Load(t.tree, uint32_t(later & 1) - uint32_t(entry) - 1);
  Check(entry != 0, "no such code");
  Skip(p, uint32_t(entry) >> 16);
  return entry & 0xFFFF;
}
static void Plain(Place& p, const Table& symbols, const Table& distances) {
  for (uint32_t s; (s = Symbol(p, symbols)) != 256;) {
    if (s < 256) {
      *p.to++ = uint8_t(s), --p.room;
      continue;
    }
    const uint32_t n = detail::kLengths[s - 257] + Take(p, detail::kLengthBits[s - 257]), d = Symbol(p, distances);
    const uint32_t distance = detail::kDistances[d] + Take(p, detail::kDistanceBits[d]);
    for (uint32_t i = 0; i < n; ++i, ++p.to) *p.to = p.to[-int64_t(distance)];
    p.room -= n;
  }
}
static bool Same(const Place& a, const Place& b, const uint8_t* a_out, const uint8_t* b_out) {
  return a.bits == b.bits && a.count == b.count && a.next == b.next && a.left == b.left && a.room == b.room && a.to - a_out == b.to - b_out;
}

static size_t g_blocks, g_ended;
static double g_plain, g_ours;

static void Unpacks(const Bytes& data, int level, int strategy) {
  z_stream z{};
  deflateInit2(&z, level, Z_DEFLATED, -15, 9, strategy);
  Bytes packed(deflateBound(&z, data.size()) + 64);
  z.next_in = const_cast<uint8_t*>(data.data()), z.avail_in = uInt(data.size()), z.next_out = packed.data(), z.avail_out = uInt(packed.size());
  Check(deflate(&z, Z_FINISH) == Z_STREAM_END, "zlib");
  const size_t size = z.total_out;
  deflateEnd(&z);

  Bytes plain(data.size() + 300, 0xAA), ours = plain;
  Place p{0, 0, packed.data(), size, plain.data(), data.size()};
  for (; p.count < 64 - 8; p.count += 8) p.bits |= uint64_t(*p.next++) << p.count, --p.left;
  for (bool last = false; !last;) {
    last = Take(p, 1);
    const uint32_t kind = Take(p, 2);
    Table symbols, distances;
    if (kind == 0) {  // stored
      Skip(p, p.count & 7);
      const uint32_t n = Take(p, 16);
      Take(p, 16);
      for (uint32_t i = 0; i < n; ++i, --p.room) *p.to++ = uint8_t(Take(p, 8));
      std::memcpy(ours.data(), plain.data(), size_t(p.to - plain.data()));
      continue;
    }
    std::vector<int> lengths;
    uint32_t count = 288;
    if (kind == 1) {
      for (int i = 0; i < 288; ++i) lengths.push_back(i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8);
      lengths.resize(288 + 32, 5);
    } else {
      count = Take(p, 5) + 257;
      const uint32_t all = count + Take(p, 5) + 1, n = Take(p, 4) + 4;
      std::vector<int> first(19);
      constexpr int kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
      for (uint32_t i = 0; i < n; ++i) first[kOrder[i]] = int(Take(p, 3));
      const Table t = Make(first);
      while (lengths.size() < all) {
        const uint32_t s = Symbol(p, t);
        if (s < 16) lengths.push_back(int(s));
        else if (s == 16) lengths.resize(lengths.size() + 3 + Take(p, 2), lengths.back());
        else lengths.resize(lengths.size() + (s == 17 ? 3 + Take(p, 3) : 11 + Take(p, 7)), 0);
      }
    }
    symbols = Make({lengths.begin(), lengths.begin() + count}), distances = Make({lengths.begin() + count, lengths.end()});
    Place q = p;
    q.to = ours.data() + (p.to - plain.data());
    const auto now = [] { return std::chrono::steady_clock::now(); };
    const auto a = now();
    Plain(p, symbols, distances);
    const auto b = now();
    const bool end = Unpack(symbols.codes(), distances.codes(), ours.data(), q);
    const auto c = now();
    if (end) g_plain += std::chrono::duration<double>(b - a).count(), g_ours += std::chrono::duration<double>(c - b).count();
    Check(!end || Same(p, q, plain.data(), ours.data()), "the place at the end of a block");
    for (const uint8_t* i = q.to; i < ours.data() + ours.size(); ++i) Check(*i == 0xAA, "a byte beyond the output");
    if (!end) Plain(q, symbols, distances);
    Check(Same(p, q, plain.data(), ours.data()), "the place after the game's loop went on");
    ++g_blocks, g_ended += end;
  }
  Check(plain == ours && std::memcmp(ours.data(), data.data(), data.size()) == 0, "the bytes");
}

int main(int argc, char** argv) {
  std::mt19937 random(5);
  std::vector<Bytes> all;
  if (argc > 1) {
    std::ifstream f(argv[1], std::ios::binary);
    all.emplace_back(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  } else {
    for (int round = 0; round < 60; ++round) {
      Bytes b(round < 20 ? random() % 3000 : random() % 300000);
      const uint32_t letters = 1u << random() % 9, again = random() % 100;
      for (size_t i = 0; i < b.size(); ++i) {
        if (i > 300 && random() % 100 < again) {  // some of what came before, from near or far
          const size_t n = std::min<size_t>(3 + random() % (random() % 8 ? 12 : 300), b.size() - i);
          const size_t d = 1 + random() % std::min<size_t>(i, random() % 3 ? 20 : 32768);
          for (size_t k = 0; k < n; ++k, ++i) b[i] = b[i - d];
          --i;
        } else {
          b[i] = uint8_t(std::min(random() % letters, random() % 256));
        }
      }
      all.push_back(b);
    }
  }
  for (const Bytes& b : all) {
    for (int level : {1, 6, 9}) Unpacks(b, level, Z_DEFAULT_STRATEGY);
    Unpacks(b, 6, Z_HUFFMAN_ONLY), Unpacks(b, 6, Z_FIXED), Unpacks(b, 6, Z_RLE);
  }
  std::printf("the same: %zu blocks, %zu of them to their end; plain %.3f s, ours %.3f s here\n", g_blocks, g_ended, g_plain, g_ours);
}
