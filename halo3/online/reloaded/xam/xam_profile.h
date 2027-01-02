// Only what the files of ../online use of Halo 3 Reloaded's own header. Implemented in halo3/online/host.c.
#pragma once
#define PORT_PROFILE_OFFLINE_XUID 0xE000000000000001ull
#define PORT_PROFILE_USERS 4u
#define PORT_PROFILE_GAMERTAG_MAX 15u
enum { PORT_SIGNIN_NONE, PORT_SIGNIN_PROFILE, PORT_SIGNIN_GUEST };
typedef struct port_profile_user_info {
    unsigned long long xuid;
    int kind;
    unsigned int profile, sponsor, guest_number, serial;
    char name[PORT_PROFILE_GAMERTAG_MAX + 1];
    unsigned int reserved;
} port_profile_user_info;
int port_profile_user(unsigned long user_index, port_profile_user_info *info);
void port_profile_guest_name(const char *sponsor, unsigned long guest_number, char name[PORT_PROFILE_GAMERTAG_MAX + 1]);
