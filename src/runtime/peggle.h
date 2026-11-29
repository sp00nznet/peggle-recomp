/* peggle.h - what the host's files share: host.c (the process, the frames,
 * scripted input) and launcher.c (the DRM launcher's part). */
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>

#include "native32.h"

/* A shim's arguments: the guest's stack, past the return address. */
#define ARG(n) MEM32(g_esp + 4 + 4 * (n))

/* host.c */
extern volatile LONG g_frames;   /* frames presented */
HWND peggle_window(void);        /* the game's window (class MainWindow), or NULL */

/* launcher.c */
int launcher_start(void);        /* 1 once its window is up */
