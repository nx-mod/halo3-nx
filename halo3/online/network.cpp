// halo3 - the title's network calls (network.h). After winsock_offline.cpp, xnet.c and xlive_offline.cpp of Halo 3
// Reloaded by Jordan (@madebyjordan), https://github.com/madebyjordan/halo-3-reloaded; see reloaded/LICENSE.
#include "network.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <vector>

#include "guest.h"
#include "reloaded/online/lan.h"
#include "reloaded/online/live.h"
extern "C" int port_host_random(void* buffer, unsigned long size);

namespace halo3::online {
namespace {

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;

constexpr u32 kError = 0xFFFFFFFF;
enum : u32 { kInternet = 2, kStream = 1, kDatagram = 2, kUdp = 17, kVdp = 254, kPeek = 2, kSocketLevel = 0xFFFF };
enum : u32 { kNonBlocking = 0x8004667E, kPendingBytes = 0x4004667F };
constexpr u32 kSetSize = 64;

struct SocketAddress {
  Be<u16> family, port;
  Be<u32> address;
  u8 zero[8];
};
static_assert(sizeof(SocketAddress) == 16);
struct SocketSet {
  Be<u32> count, sockets[kSetSize];
};
struct QosInfo {
  u8 flags, reserved;
  Be<u16> sent, received, data_size;
  Be<u32> data;
  Be<u16> rtt_minimum, rtt_median;
  Be<u32> up, down;
};
static_assert(sizeof(QosInfo) == 24);
struct Qos {
  Be<u32> count, pending;
  QosInfo info[1];
};

// What the client fills in (lan.c, lan_xnqos).
#pragma pack(push, 1)
struct ClientQosInfo {
  u8 flags, reserved;
  u16 sent, received, data_size;
  const u8* data;
  u16 rtt_minimum, rtt_median;
  u32 up, down;
};
struct ClientQos {
  u32 count, pending;
  ClientQosInfo info[1];
};
#pragma pack(pop)
static_assert(sizeof(ClientQosInfo) == 28);

Memory g_memory;

template <typename T>
T* At(u32 address) {
  return address ? static_cast<T*>(g_memory.at(address)) : nullptr;
}
u32 Fail(int error) {
  g_memory.set_error(u32(error));
  return kError;
}
u32 Result(int error) { return error ? Fail(error) : 0; }

int Read(u32 name, u32 size, port_lan_address* out) {
  const auto* const from = At<SocketAddress>(name);
  if (!from || size < sizeof(SocketAddress)) return PORT_LAN_WSAEFAULT;
  if (from->family != kInternet) return PORT_LAN_WSAEAFNOSUPPORT;
  *out = {from->address, from->port};
  return 0;
}

// The open sockets of the voice and data protocol.
std::atomic<u32> g_vdp[16];
bool IsVdp(u32 socket) {
  return std::ranges::any_of(g_vdp, [&](const auto& s) { return s.load(std::memory_order_relaxed) == socket; });
}
void ReplaceVdp(u32 from, u32 to) {
  for (auto& slot : g_vdp) {
    u32 expected = from;
    if (slot.compare_exchange_strong(expected, to)) return;
  }
}

// ---- quality lookups: the title reads the results where it was told to, while they arrive ----

struct Lookup {
  ClientQos* client;  // null: of a service, complete from the start
  u32 address, data, end;
  bool is_done;
};
std::mutex g_lookups_mutex;  // never held while calling the client, which calls SetEvent with its own lock held
std::vector<Lookup> g_lookups;
std::atomic<u32> g_waiting;

constexpr u32 kQosData = 0x400;  // of each console

void Refresh(Lookup& lookup) {
  if (lookup.is_done) return;
  const ClientQos& from = *lookup.client;
  Qos& to = *At<Qos>(lookup.address);
  const u32 pending = __atomic_load_n(&from.pending, __ATOMIC_ACQUIRE);
  for (u32 i = 0; i < from.count; i++) {
    const ClientQosInfo& a = from.info[i];
    QosInfo& b = to.info[i];
    const u8 flags = __atomic_load_n(&a.flags, __ATOMIC_ACQUIRE);
    const u16 size = a.data && lookup.data + i * kQosData < lookup.end ? std::min<u16>(a.data_size, kQosData) : 0;
    if (size) {
      memcpy(At<u8>(lookup.data + i * kQosData), a.data, size);
      b.data = lookup.data + i * kQosData;
    }
    b.data_size = size;
    b.sent = a.sent;
    b.received = a.received;
    b.rtt_minimum = a.rtt_minimum;
    b.rtt_median = a.rtt_median;
    b.up = a.up;
    b.down = a.down;
    __atomic_store_n(&b.flags, flags, __ATOMIC_RELEASE);
  }
  __atomic_store_n(&to.pending.raw, std::byteswap(pending), __ATOMIC_RELEASE);
  if (!pending) {
    lookup.is_done = true;
    g_waiting--;
  }
}
void RefreshAll() {
  if (!g_waiting) return;
  std::scoped_lock lock(g_lookups_mutex);
  for (Lookup& lookup : g_lookups) Refresh(lookup);
}

}  // namespace

// The client's: a lookup is complete. The event is the title's handle.
extern "C" int SetEvent(void* event) {
  RefreshAll();
  g_memory.set_event(u32(reinterpret_cast<uintptr_t>(event)));
  return 1;
}

void SetMemory(const Memory& memory) { g_memory = memory; }

// ---- XNet ----

u32 Startup(u32 params) { return u32(port_lan_startup(At<u8>(params))); }
u32 Cleanup() {
  port_lan_cleanup();
  return 0;
}
u32 GetTitleAddress(u32 xnaddr) { return port_lan_title_xnaddr(At<u8>(xnaddr)); }
u32 GetLinkStatus() {
  RefreshAll();
  return port_lan_ethernet_link_status();
}

u32 CreateKey(u32 id, u32 key) {
  if (u8* const to = At<u8>(id)) {
    port_host_random(to, 8);
    to[0] &= 0x0F;  // of a local network
  }
  if (u8* const to = At<u8>(key)) port_host_random(to, 16);
  return 0;
}
u32 RegisterKey(u32 id, u32 key) { return port_lan_active() ? u32(port_lan_register_key(At<u8>(id), At<u8>(key))) : 0; }
u32 UnregisterKey(u32 id) { return port_lan_active() ? u32(port_lan_unregister_key(At<u8>(id))) : 0; }

u32 AddressToSecure(u32 xnaddr, u32 id, u32 secure) {
  if (!port_lan_active()) return PORT_LAN_WSAENETDOWN;
  unsigned int address = 0;
  const int error = port_lan_xnaddr_to_inaddr(At<u8>(xnaddr), At<u8>(id), &address);
  if (auto* const to = At<Be<u32>>(secure); to && !error) *to = address;
  return u32(error);
}
u32 SecureToAddress(u32 secure, u32 xnaddr, u32 id) {
  return port_lan_active() ? u32(port_lan_inaddr_to_xnaddr(secure, At<u8>(xnaddr), At<u8>(id))) : u32(PORT_LAN_WSAENETDOWN);
}
u32 ServerToSecure(u32 server, u32 service, u32 secure) {
  auto* const to = At<Be<u32>>(secure);
  if (!to) return PORT_LAN_WSAEINVAL;
  unsigned int address = 0;
  const int error = port_live_enabled() ? port_live_server_to_inaddr(server, service, &address) : int(PORT_LAN_WSAENETDOWN);
  *to = error ? 0 : address;
  return u32(error);
}
u32 UnregisterSecure(u32 secure) { return port_lan_active() ? u32(port_lan_unregister_inaddr(secure)) : 0; }
u32 AddressToMachine(u32 xnaddr, u32 machine) {
  unsigned long long id = 0;
  const int error = port_lan_active() ? port_lan_machine_id(At<u8>(xnaddr), &id) : int(PORT_LAN_WSAENETDOWN);
  if (auto* const to = At<Be<u64>>(machine); to && !error) *to = id;
  return u32(error);
}
u32 ConnectPeer(u32 secure) { return port_lan_active() ? u32(port_lan_connect_peer(secure)) : 0; }
u32 GetConnectStatus(u32 secure) { return port_lan_active() ? port_lan_connect_status(secure) : 0; }

u32 QosListen(u32 id, u32 data, u32 size, u32 bits_per_second, u32 flags) {
  if (!port_lan_active()) return 0;
  const u8* const session = At<u8>(id);
  const int error = port_lan_qos_listen(session, At<u8>(data), size, bits_per_second, flags);
  if (!error && session && port_live_enabled() && flags & 3) port_live_qos_listen_changed(session, flags & 1);
  return u32(error);
}

u32 QosLookup(u32 count, u32 xnaddrs, u32 ids, u32 keys, u32 gateways, u32 probes, u32 bits_per_second, u32 event, u32 out) {
  auto* const result = At<Be<u32>>(out);
  if (!result) return PORT_LAN_WSAEINVAL;
  *result = 0;
  if (!port_lan_active()) return PORT_LAN_WSAENETDOWN;
  const u32 lists[] = {xnaddrs, ids, keys};
  std::vector<const void*> pointers[3];
  for (int k = 0; k < 3; k++) {
    const auto* const list = At<Be<u32>>(lists[k]);
    if (count && !list) return PORT_LAN_WSAEINVAL;
    for (u32 i = 0; i < count; i++) pointers[k].push_back(At<u8>(list[i]));
  }
  // The gateways have a place in the results too, after the consoles.
  const u32 total = count + gateways;
  if (count > 64 || gateways > 64) return PORT_LAN_WSAEINVAL;
  const u32 head = u32(sizeof(Qos) + total * sizeof(QosInfo));
  const u32 address = g_memory.allocate(head + count * kQosData);
  if (!address) return PORT_LAN_WSAENOBUFS;
  memset(At<u8>(address), 0, head);
  At<Qos>(address)->count = total;
  At<Qos>(address)->pending = count;
  *result = address;

  void* client = nullptr;
  const int error = port_lan_qos_lookup(count, pointers[0].data(), pointers[1].data(), pointers[2].data(), gateways, probes,
                                        bits_per_second, reinterpret_cast<void*>(uintptr_t(event)), &client);
  if (error || !client) {
    *result = 0;
    g_memory.free(address);
    return error ? u32(error) : u32(PORT_LAN_WSAENOBUFS);
  }
  std::scoped_lock lock(g_lookups_mutex);
  g_waiting++;
  g_lookups.push_back({static_cast<ClientQos*>(client), address, address + head, address + head + count * kQosData, false});
  Refresh(g_lookups.back());
  return 0;
}

// How far the server is: what the relay measured.
u32 QosServiceLookup(u32 event, u32 out) {
  auto* const result = At<Be<u32>>(out);
  if (!result) return PORT_LAN_WSAEINVAL;
  *result = 0;
  if (!port_live_enabled()) return PORT_LAN_WSAENETDOWN;
  const u32 address = g_memory.allocate(sizeof(Qos));
  if (!address) return PORT_LAN_WSAENOBUFS;
  Qos& qos = *At<Qos>(address);
  memset(&qos, 0, sizeof(qos));
  unsigned int minimum = 50, median = 50;
  port_lan_relay_rtt(&minimum, &median);
  qos.count = 1;
  qos.info[0].flags = 0x03;  // complete, contacted
  qos.info[0].sent = 4;
  qos.info[0].received = 4;
  qos.info[0].rtt_minimum = u16(std::min(minimum, 0xFFFFu));
  qos.info[0].rtt_median = u16(std::min(median, 0xFFFFu));
  qos.info[0].up = 2000000;
  qos.info[0].down = 2000000;
  {
    std::scoped_lock lock(g_lookups_mutex);
    g_lookups.push_back({nullptr, address, 0, 0, true});
  }
  *result = address;
  if (event) g_memory.set_event(event);
  return 0;
}

u32 QosRelease(u32 qos) {
  Lookup lookup{};
  {
    std::scoped_lock lock(g_lookups_mutex);
    const auto found = std::ranges::find(g_lookups, qos, &Lookup::address);
    if (found == g_lookups.end()) return PORT_LAN_WSAEINVAL;
    lookup = *found;
    g_lookups.erase(found);
    if (!lookup.is_done) g_waiting--;
  }
  const int error = lookup.client ? port_lan_qos_release(lookup.client) : 0;
  g_memory.free(qos);
  return port_lan_active() ? u32(error) : 0;
}

u32 QosListenStats(u32 id, u32 stats) {
  auto* const to = At<Be<u32>>(stats);
  if (!to) return PORT_LAN_WSAEINVAL;
  u32 values[PORT_LAN_LISTEN_STATS_SIZE / 4] = {*to};  // begins with its size
  const int error = port_lan_qos_listen_stats(At<u8>(id), values);
  if (!error) std::ranges::copy(values, to);
  return u32(error);
}

// ---- sockets ----

u32 Socket(u32 family, u32 type, u32 protocol) {
  unsigned int handle = 0;
  int error = PORT_LAN_WSAENETDOWN;
  if (family != kInternet) {
    error = PORT_LAN_WSAEAFNOSUPPORT;
  } else if (type == kStream) {
    if (port_live_enabled()) error = port_live_tcp_socket(&handle);
  } else if (type != kDatagram || (protocol && protocol != kUdp && protocol != kVdp)) {
    error = PORT_LAN_WSAEPROTONOSUPPORT;
  } else if (port_lan_active()) {
    error = port_lan_socket(protocol == kVdp, &handle);
    if (!error && protocol == kVdp) ReplaceVdp(0, handle);
  }
  return error ? Fail(error) : handle;
}
u32 CloseSocket(u32 socket) {
  if (socket) ReplaceVdp(socket, 0);
  return Result(port_live_is_tcp_handle(socket) ? port_live_tcp_close(socket) : port_lan_close(socket));
}
u32 Shutdown(u32 socket, u32 how) {
  return Result(port_live_is_tcp_handle(socket) ? port_live_tcp_shutdown(socket, int(how)) : port_lan_shutdown(socket));
}

u32 SetOption(u32 socket, u32 level, u32 name, u32 value, u32 size) {
  if (port_live_is_tcp_handle(socket)) return 0;
  if (!port_lan_active()) return Fail(PORT_LAN_WSAENETDOWN);
  if (port_lan_socket_valid(socket)) return Fail(PORT_LAN_WSAENOTSOCK);
  if (!value || !size) return Fail(PORT_LAN_WSAEFAULT);
  const u32 number = size >= 4 ? u32(*At<Be<u32>>(value)) : *At<u8>(value);
  if (level != kSocketLevel) return Fail(PORT_LAN_WSAENOPROTOOPT);
  switch (name) {
    case 0x0020: return Result(port_lan_set_option(socket, PORT_LAN_OPTION_BROADCAST, number));
    case 0x1002: return Result(port_lan_set_option(socket, PORT_LAN_OPTION_RECEIVE_BUFFER, number));
    // Nothing to change: to use the address again or alone, the buffer and the times to send and receive, to linger.
    case 0x0004: case 0xFFFFFFFB: case 0x1001: case 0x1005: case 0x1006: case 0x0080: case 0xFFFFFF7F: return 0;
    case 0x5801: case 0x5802: return 0;  // the Xbox 360's own: without encryption, which the client does not know
    default: return Fail(PORT_LAN_WSAENOPROTOOPT);
  }
}

u32 Control(u32 socket, u32 command, u32 value) {
  auto* const number = At<Be<u32>>(value);
  if (!number) return Fail(PORT_LAN_WSAEFAULT);
  const bool stream = port_live_is_tcp_handle(socket);
  if (!stream && !port_lan_active()) return Fail(PORT_LAN_WSAENETDOWN);
  if (command == kNonBlocking) {
    return Result(stream ? port_live_tcp_set_nonblocking(socket, *number != 0)
                         : port_lan_set_option(socket, PORT_LAN_OPTION_NONBLOCKING, *number != 0));
  }
  if (command != kPendingBytes) return Fail(PORT_LAN_WSAEINVAL);
  unsigned int bytes = 0;
  const int error = stream ? port_live_tcp_pending(socket, &bytes) : port_lan_pending(socket, &bytes);
  if (!error) *number = bytes;
  return Result(error);
}

u32 Bind(u32 socket, u32 name, u32 size) {
  if (port_live_is_tcp_handle(socket)) return 0;  // these only connect, from any port
  if (!port_lan_active()) return Fail(PORT_LAN_WSAENETDOWN);
  port_lan_address local;
  const int error = Read(name, size, &local);
  return Result(error ? error : port_lan_bind(socket, &local));
}
u32 Connect(u32 socket, u32 name, u32 size) {
  port_lan_address remote;
  if (const int error = Read(name, size, &remote)) return Fail(error);
  if (port_live_is_tcp_handle(socket)) return Result(port_live_tcp_connect(socket, remote.address, remote.port));
  return Result(port_lan_active() ? port_lan_connect(socket, &remote) : int(PORT_LAN_WSAENETDOWN));
}

u32 Select(u32 read, u32 write, u32 except, u32 timeout) {
  SocketSet* const sets[] = {At<SocketSet>(read), At<SocketSet>(write), At<SocketSet>(except)};
  if (std::ranges::none_of(sets, [](const SocketSet* s) { return s && s->count; })) return Fail(PORT_LAN_WSAEINVAL);
  u32 wait = 0xFFFFFFFF;
  if (const auto* const t = At<Be<u32>>(timeout)) {
    const u64 ms = u64(t[0]) * 1000 + (u64(t[1]) + 999) / 1000;
    wait = u32(std::min<u64>(ms, 0xFFFFFFFE));
  }
  const u32 start = port_lan_milliseconds();
  while (true) {
    const u32 activity = port_lan_activity();
    bool stream = false, ready[3][kSetSize] = {};
    u32 count = 0;
    for (int k = 0; k < 3; k++) {
      for (u32 i = 0; sets[k] && i < std::min<u32>(sets[k]->count, kSetSize); i++) {
        const u32 socket = sets[k]->sockets[i];
        int state[3] = {};
        const bool is_stream = port_live_is_tcp_handle(socket);
        if (is_stream ? port_live_tcp_poll(socket, &state[0], &state[1], &state[2]) : port_lan_poll(socket, &state[0], &state[1])) {
          return Fail(PORT_LAN_WSAENOTSOCK);
        }
        stream |= is_stream;
        count += ready[k][i] = state[k] != 0;
      }
    }
    const u32 elapsed = port_lan_milliseconds() - start;
    if (count || elapsed >= wait) {
      for (int k = 0; k < 3; k++) {
        if (!sets[k]) continue;
        u32 kept = 0;
        for (u32 i = 0; i < std::min<u32>(sets[k]->count, kSetSize); i++) {
          if (ready[k][i]) sets[k]->sockets[kept++] = u32(sets[k]->sockets[i]);
        }
        sets[k]->count = kept;
      }
      return count;
    }
    const u32 left = wait == 0xFFFFFFFF ? wait : wait - elapsed;
    port_lan_wait(activity, stream ? std::min(left, 5u) : left);  // a stream is not among the client's activity
  }
}

// A datagram of the voice and data protocol begins with the size of its data, in the order of the console that wrote it.
// The others' is a PC's.
u32 Receive(u32 socket, u32 buffer, u32 size, u32 flags, u32 from, u32 from_size) {
  u8* const data = At<u8>(buffer);
  if ((!data && size) || int(size) < 0) return Fail(PORT_LAN_WSAEFAULT);
  int received = 0;
  if (port_live_is_tcp_handle(socket)) {
    const int error = port_live_tcp_recv(socket, data, int(size), &received);
    return error ? Fail(error) : u32(received);
  }
  if (!port_lan_active()) return Fail(PORT_LAN_WSAENETDOWN);
  if (flags & ~kPeek) return Fail(PORT_LAN_WSAEOPNOTSUPP);
  auto* const name = At<SocketAddress>(from);
  auto* const name_size = At<Be<u32>>(from_size);
  if (name && (!name_size || *name_size < sizeof(SocketAddress))) return Fail(PORT_LAN_WSAEFAULT);
  port_lan_address source;
  const int error = port_lan_receive(socket, data, int(size), (flags & kPeek) != 0, &source, &received);
  if (error && error != PORT_LAN_WSAEMSGSIZE) return Fail(error);
  if (received >= 2 && IsVdp(socket)) std::swap(data[0], data[1]);
  if (name) {
    *name = {};
    name->family = kInternet;
    name->port = source.port;
    name->address = source.address;
    *name_size = sizeof(SocketAddress);
  }
  return error ? Fail(error) : u32(received);
}

u32 Send(u32 socket, u32 buffer, u32 size, u32 flags, u32 to, u32 to_size) {
  const u8* const data = At<u8>(buffer);
  if ((!data && size) || int(size) < 0) return Fail(PORT_LAN_WSAEFAULT);
  int sent = 0;
  if (port_live_is_tcp_handle(socket)) {
    const int error = port_live_tcp_send(socket, data, int(size), &sent);
    return error ? Fail(error) : u32(sent);
  }
  if (!port_lan_active()) return Fail(PORT_LAN_WSAENETDOWN);
  if (flags) return Fail(PORT_LAN_WSAEOPNOTSUPP);
  if (size > PORT_LAN_MAX_DATAGRAM) return Fail(PORT_LAN_WSAEMSGSIZE);
  port_lan_address remote;
  if (to) {
    if (const int error = Read(to, to_size, &remote)) return Fail(error);
  }
  u8 copy[PORT_LAN_MAX_DATAGRAM];
  memcpy(copy, data, size);
  if (size >= 2 && IsVdp(socket)) std::swap(copy[0], copy[1]);
  const int error = port_lan_send(socket, copy, int(size), to ? &remote : nullptr, &sent);
  return error ? Fail(error) : u32(sent);
}

}  // namespace halo3::online
