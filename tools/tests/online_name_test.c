// The account of a name (online_test.sh): signs in with a name that is known late, and prints the account it got.
// usage: online_name_test <server> <roots.pem> <folder> <name>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "host.h"
#include "reloaded/online/live.h"

int SetEvent(void *event) { return event != 0; }
static void log_line(const char *text) { fprintf(stderr, "name| %s\n", text); }

int main(int argc, char **argv)
{
    static char roots[65536], name[16];
    FILE *f = argc == 5 ? fopen(argv[2], "rb") : 0;
    if (!f)
        return 2;
    const size_t size = fread(roots, 1, sizeof(roots) - 1, f);
    fclose(f);
    mkdir(argv[3], 0700);
    halo3_online_config config = { .server = argv[1], .data = argv[3], .name = name, .version = "0.0.0", .roots = roots,
        .roots_size = (unsigned int)size + 1, .port = 13124, .log = log_line };
    halo3_online_configure(&config);
    if (!port_live_enabled() || port_live_signed_in())
        return 1;
    snprintf(name, sizeof(name), "%s", argv[4]);
    if (port_live_startup() != 0)
        return 1;
    printf("%016llX %s\n", port_live_xuid(), port_live_gamertag());
    port_live_cleanup();
    return 0;
}
