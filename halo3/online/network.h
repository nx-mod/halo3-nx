// halo3 - the title's network calls (XNet* and sockets) over reloaded/online/lan.h and live.h: every console has one UDP
// port, and the title's sockets and secure addresses are only known to the client. The rules are those of Halo 3
// Reloaded's winsock_offline.cpp and xnet.c. Addresses are in the title's memory; the "caller" argument that the Xbox
// 360's functions begin with is left out.
#pragma once

#include <cstdint>

namespace halo3::online {

struct Memory {
  void* (*at)(uint32_t address);
  uint32_t (*allocate)(uint32_t size);  // in the title's memory, 0 if there is none
  void (*free)(uint32_t address);
  void (*set_event)(uint32_t handle);
  void (*set_error)(uint32_t error);  // the calling thread's last error
};
void SetMemory(const Memory& memory);

uint32_t Startup(uint32_t params);
uint32_t Cleanup();
uint32_t GetTitleAddress(uint32_t xnaddr);
uint32_t GetLinkStatus();  // once a frame by the title: also brings its quality results up to date
uint32_t CreateKey(uint32_t id, uint32_t key);
uint32_t RegisterKey(uint32_t id, uint32_t key);
uint32_t UnregisterKey(uint32_t id);
uint32_t AddressToSecure(uint32_t xnaddr, uint32_t id, uint32_t secure);
uint32_t SecureToAddress(uint32_t secure, uint32_t xnaddr, uint32_t id);
uint32_t ServerToSecure(uint32_t server, uint32_t service, uint32_t secure);
uint32_t UnregisterSecure(uint32_t secure);
uint32_t AddressToMachine(uint32_t xnaddr, uint32_t machine);
uint32_t ConnectPeer(uint32_t secure);
uint32_t GetConnectStatus(uint32_t secure);
uint32_t QosListen(uint32_t id, uint32_t data, uint32_t size, uint32_t bits_per_second, uint32_t flags);
uint32_t QosLookup(uint32_t count, uint32_t xnaddrs, uint32_t ids, uint32_t keys, uint32_t gateways, uint32_t probes,
                   uint32_t bits_per_second, uint32_t event, uint32_t out);
uint32_t QosServiceLookup(uint32_t event, uint32_t out);
uint32_t QosRelease(uint32_t qos);
uint32_t QosListenStats(uint32_t id, uint32_t stats);

// As Winsock's: 0xFFFFFFFF and the thread's last error when they fail.
uint32_t Socket(uint32_t family, uint32_t type, uint32_t protocol);
uint32_t CloseSocket(uint32_t socket);
uint32_t Shutdown(uint32_t socket, uint32_t how);
uint32_t SetOption(uint32_t socket, uint32_t level, uint32_t name, uint32_t value, uint32_t size);
uint32_t Control(uint32_t socket, uint32_t command, uint32_t value);
uint32_t Bind(uint32_t socket, uint32_t name, uint32_t size);
uint32_t Connect(uint32_t socket, uint32_t name, uint32_t size);
uint32_t Select(uint32_t read, uint32_t write, uint32_t except, uint32_t timeout);
uint32_t Receive(uint32_t socket, uint32_t buffer, uint32_t size, uint32_t flags, uint32_t from, uint32_t from_size);
uint32_t Send(uint32_t socket, uint32_t buffer, uint32_t size, uint32_t flags, uint32_t to, uint32_t to_size);

}  // namespace halo3::online
