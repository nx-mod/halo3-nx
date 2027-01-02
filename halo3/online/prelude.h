// halo3 - included before each file of reloaded/: what those files take from the compiler and the command line of the
// port they come from. The client names itself, so that the server knows it is another port.
#pragma once

#define PORT_LIVE_PROTOCOL_VERSION 1
#define PORT_LIVE_CLIENT_PORT "halo3-nx"
#define PORT_LIVE_NET_VERSION 1  // what the consoles send each other in a match: the first, as the Xbox 360's

#if defined(__aarch64__)
#define __builtin_ia32_pause() __asm__ volatile("yield")
#endif
