// Only what the files of ../online use of Halo 3 Reloaded's own header. Implemented in halo3/online/host.c.
#pragma once
#define GUIDE_LABEL 64
enum { GUIDE_TOAST_FRIEND, GUIDE_TOAST_NOTICE };
int guide_toast_post(int kind, const char *title, const char *text, const char *detail, const char *hint);
