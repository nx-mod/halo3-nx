// halo3 - the services that reloaded/ (Halo 3 Reloaded's network client) needs from this port.
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef struct halo3_online_config {
    const char *server;    // "https://..."
    const char *data;      // a folder that exists: the account and this console's identity are kept there
    const char *name;      // the gamertag to ask for: may be filled in later, before port_live_startup
    const char *version;   // of this port
    const char *roots;     // PEM certificates the server's has to come from
    unsigned int roots_size;
    unsigned short port;   // this console's UDP port, 0: 3074
    void (*log)(const char *text);
    void (*notice)(const char *title, const char *text);  // for the player
    void (*thread_start)(const char *name);               // on each new thread, may be 0
} halo3_online_config;

// Before anything else of reloaded/. The strings have to outlive the program.
void halo3_online_configure(const halo3_online_config *config);

#ifdef __cplusplus
}
#endif
