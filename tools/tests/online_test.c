// Two consoles through a local copy of the game server (online_test.sh): each signs in, one hosts a session, the other
// finds it by its id, and datagrams go both ways between their game sockets.
// usage: online_test host|join <server> <roots.pem> <folder> <udp port> <file the host leaves the session id in>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "host.h"
#include "reloaded/online/lan.h"
#include "reloaded/online/live.h"

int SetEvent(void *event) { return event != 0; }

static const char *g_who;
static void log_line(const char *text) { fprintf(stderr, "%s| %s\n", g_who, text); }
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s| FAILED line %d: %s\n", g_who, __LINE__, #x); return 1; } } while (0)

enum { GAME_PORT = 1000, ROUNDS = 50, SIZE = 1200 };

static int receive_within(unsigned int s, unsigned char *data, port_lan_address *from, int *size, unsigned int ms)
{
    const unsigned int end = port_lan_milliseconds() + ms;
    for (;;) {
        const unsigned int activity = port_lan_activity();
        if (port_lan_receive(s, data, 1264, 0, from, size) == 0)
            return 1;
        const int left = (int)(end - port_lan_milliseconds());
        if (left <= 0)
            return 0;
        port_lan_wait(activity, left < 50 ? (unsigned int)left : 50);
    }
}

int main(int argc, char **argv)
{
    if (argc != 7)
        return 2;
    g_who = argv[1];
    const int host = !strcmp(argv[1], "host");
    static char roots[65536];
    FILE *f = fopen(argv[3], "rb");
    CHECK(f);
    const size_t roots_size = fread(roots, 1, sizeof(roots) - 1, f);
    fclose(f);
    mkdir(argv[4], 0700);
    halo3_online_config config = { 0 };
    config.server = argv[2];
    config.data = argv[4];
    config.name = host ? "Test Host" : "Test Joiner";
    config.version = "0.0.0";
    config.roots = roots;
    config.roots_size = (unsigned int)roots_size + 1;
    config.port = (unsigned short)atoi(argv[5]);
    config.log = log_line;
    halo3_online_configure(&config);

    CHECK(port_live_enabled());
    CHECK(port_live_startup() == 0);
    CHECK(port_live_signed_in());
    CHECK(port_lan_startup(0) == 0 && port_lan_active());
    unsigned char me[36];
    unsigned int low = 0, middle = 0;
    for (int i = 0; i < 100 && !port_lan_relay_rtt(&low, &middle); i++)
        usleep(100000);
    CHECK(port_lan_relay_rtt(&low, &middle));
    CHECK((port_lan_title_xnaddr(me) & ~1u) != 0);
    fprintf(stderr, "%s| signed in as %s %016llX, relay %u ms\n", g_who, port_live_gamertag(), port_live_xuid(), middle);

    unsigned int s = 0;
    CHECK(port_lan_socket(1, &s) == 0);
    const port_lan_address local = { 0, GAME_PORT };
    CHECK(port_lan_bind(s, &local) == 0);
    CHECK(port_lan_set_option(s, PORT_LAN_OPTION_NONBLOCKING, 1) == 0);
    unsigned char data[1264], id[8], key[16];
    port_lan_address peer = { 0, 0 };
    int size = 0;
    const unsigned long long xuid = port_live_xuid();
    const int slot = 0;

    if (host) {
        f = fopen("/dev/urandom", "rb");
        CHECK(f && fread(id, 1, 8, f) == 8 && fread(key, 1, 16, f) == 16);
        fclose(f);
        id[0] = (unsigned char)((id[0] & 0x0f) | 0x80);  // a session of Live
        CHECK(port_lan_register_key(id, key) == 0);
        CHECK(port_live_session_create(id, 0x1f, 0, xuid, me, key, 8, 0) == 0);
        CHECK(port_live_session_join(id, &xuid, &slot, 1) == 0);
        char aside[512];
        snprintf(aside, sizeof(aside), "%s.tmp", argv[6]);
        f = fopen(aside, "wb");
        CHECK(f && fwrite(id, 1, 8, f) == 8);
        fclose(f);
        CHECK(rename(aside, argv[6]) == 0);
        int answered = 0;
        while (answered < ROUNDS && receive_within(s, data, &peer, &size, answered ? 5000 : 40000)) {
            for (int i = 2; i < size; i++)  // the first two: the length of the part that is not voice
                data[i] ^= 0xff;
            int sent = 0;
            CHECK(port_lan_send(s, data, size, &peer, &sent) == 0);
            answered++;
        }
        CHECK(answered == ROUNDS);
        sleep(1);
        CHECK(port_live_session_delete(id) == 0);
    } else {
        f = 0;
        for (int i = 0; i < 300 && !(f = fopen(argv[6], "rb")); i++)
            usleep(100000);
        CHECK(f && fread(id, 1, 8, f) == 8);
        fclose(f);
        port_live_search_result found;
        int any = 0;
        CHECK(port_live_session_search_by_id(id, &found, &any) == 0 && any);
        CHECK(!memcmp(found.xnkid, id, 8));
        CHECK(port_lan_register_key(found.xnkid, found.xnkey) == 0);
        CHECK(port_lan_xnaddr_to_inaddr(found.xnaddr, found.xnkid, &peer.address) == 0);
        peer.port = GAME_PORT;
        CHECK(port_live_session_join(id, &xuid, &slot, 1) == 0);
        CHECK(port_lan_connect_peer(peer.address) == 0);
        for (int i = 0; i < 100 && port_lan_connect_status(peer.address) != 2; i++)
            usleep(100000);
        CHECK(port_lan_connect_status(peer.address) == 2);
        const unsigned int begin = port_lan_milliseconds();
        for (int n = 0; n < ROUNDS; n++) {
            port_lan_address from;
            int sent = 0;
            memset(data, n, SIZE);
            data[0] = (unsigned char)(SIZE - 2);
            data[1] = (unsigned char)((SIZE - 2) >> 8);
            CHECK(port_lan_send(s, data, SIZE, &peer, &sent) == 0 && sent == SIZE);
            CHECK(receive_within(s, data, &from, &size, 5000));
            CHECK(size == SIZE && from.address == peer.address && from.port == GAME_PORT);
            for (int i = 2; i < SIZE; i++)
                CHECK(data[i] == (unsigned char)~n);
        }
        fprintf(stderr, "join| %d round trips of %d bytes in %u ms\n", ROUNDS, SIZE, port_lan_milliseconds() - begin);
        CHECK(port_live_session_leave(id, &xuid, 1) == 0);
    }
    port_lan_cleanup();
    port_live_cleanup();
    fprintf(stderr, "%s| passed\n", g_who);
    return 0;
}
