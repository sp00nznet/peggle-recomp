/*
 * The remaster: Peggle's window is pcrecomp's shared presenter (runtime/present,
 * pcrecomp's docs/PRESENT.md); --classic leaves all of it out.
 *
 * SexyApp draws each frame into its 800x600 back buffer and blits that to the
 * window's primary surface. native32 hands the host that blit
 * (native32_on_present_take): the back buffer goes to present_show instead,
 * which takes the game's window over the first time and scales the frame into
 * it with Direct3D 11:
 *
 *   window        resizable, its place remembered, letterboxed at 4:3
 *   F11, Alt+Enter  borderless fullscreen on the window's monitor, and back
 *   F12           scaling: sharp (sharp-bilinear), smooth, crt, nearest, integer
 *   F9            color: natural, vivid
 *   F10           the settings menu (a right-click on the bars too)
 *   peggle.ini    those settings, beside the program
 *
 * The presenter maps the window's mouse messages to frame pixels; SexyApp also
 * asks where the cursor is (GetCursorPos, then ScreenToClient), so that is
 * mapped the same way. Its own moves and sizes of the window are ignored once
 * the presenter has it, and F9-F12 and Alt+Enter come out of its message loop.
 *
 * The pad (an Xbox controller): the left stick aims, from the launcher at the
 * top of the board toward where it points; A shoots (a click where the aim
 * is); the right stick moves the pointer for the menus; Start is Esc (the
 * game's menu). The bumpers nudge the aim, as the mouse wheel does.
 */
#define COBJMACROS
#include "peggle.h"
#include <ddraw.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "present/present.h"
#include "present/present_int.h"   /* present_fit: where the picture is in the window */

int g_remaster = 1;
static present_frame g_frame;   /* the last one shown */

present_hooks present_title = {
    .name = "Peggle Deluxe (recompiled)",
    .section = "display",
    .scale = PRESENT_SHARP,
    .shape_w = 4, .shape_h = 3,
};

/* ---- the frame ----------------------------------------------------------- */

static void pad_frame(void);

/* What the window would show: SexyApp blits only the rectangles that changed,
 * and the rest of its back buffer can hold anything (the loading screen's
 * leftovers), so each blit's rectangle is copied into a mirror of the window
 * and the mirror is what is shown. */
static uint8_t* g_mirror;
static int g_mw, g_mh, g_mbpp;

static int take(void* surface, int version, const void* src_rect) {
    HWND w = peggle_window();
    IDirectDrawSurface7* s7 = NULL;
    if (!w) return 0;
    if (version == 7) IDirectDrawSurface7_AddRef(s7 = (IDirectDrawSurface7*)surface);
    else IUnknown_QueryInterface((IUnknown*)surface, &IID_IDirectDrawSurface7, (void**)&s7);
    if (!s7) return 0;
    DDSURFACEDESC2 d;
    memset(&d, 0, sizeof d);
    d.dwSize = sizeof d;
    int shown = 0;
    if (SUCCEEDED(IDirectDrawSurface7_Lock(s7, NULL, &d, DDLOCK_WAIT | DDLOCK_READONLY, NULL))) {
        int bpp = d.ddpfPixelFormat.dwRGBBitCount;
        if (bpp == 16 || bpp == 32) {
            int mw = (int)d.dwWidth, mh = (int)d.dwHeight, bytes = bpp / 8;
            RECT r = { 0, 0, mw, mh };
            if (!g_mirror || mw != g_mw || mh != g_mh || bpp != g_mbpp) {   /* new: all of it */
                free(g_mirror);
                g_mirror = (uint8_t*)malloc((size_t)mw * mh * bytes);
                g_mw = mw, g_mh = mh, g_mbpp = bpp;
            } else if (src_rect) {
                IntersectRect(&r, &r, (const RECT*)src_rect);
            }
            for (int y = r.top; g_mirror && y < r.bottom; y++)
                memcpy(g_mirror + ((size_t)y * mw + r.left) * bytes,
                       (const uint8_t*)d.lpSurface + (size_t)y * d.lPitch + (size_t)r.left * bytes,
                       (size_t)(r.right - r.left) * bytes);
            if (g_mirror) {
                present_frame f = { g_mirror, mw, mh, bpp, mw * bytes, NULL, 4, 3 };
                g_frame = f;
                peggle_frame(g_mirror, mw, mh, bpp);   /* --shot, --record (host.c) */
                if (g_remaster) shown = present_show(w, &f);
            }
        }
        IDirectDrawSurface7_Unlock(s7, NULL);
    }
    IDirectDrawSurface7_Release(s7);
    if (shown) pad_frame();
    return shown;
}

/* A client point of the game's window in frame pixels, held to the picture. */
static POINT to_frame(HWND w, POINT p) {
    int cw, ch;
    present_rect r;
    if (!g_present_owns_window || w != peggle_window() || g_frame.w <= 0) return p;
    present_client(&cw, &ch);
    present_fit(cw, ch, &g_frame, g_present.scale, &r);
    int dw = r.right - r.left, dh = r.bottom - r.top;
    if (dw <= 0 || dh <= 0) return p;
    p.x = (LONG)((long long)(p.x - r.left) * g_frame.w / dw);
    p.y = (LONG)((long long)(p.y - r.top) * g_frame.h / dh);
    p.x = p.x < 0 ? 0 : p.x >= g_frame.w ? g_frame.w - 1 : p.x;
    p.y = p.y < 0 ? 0 : p.y >= g_frame.h ? g_frame.h - 1 : p.y;
    return p;
}

/* ---- the game's window calls, once the presenter has the window ---------- */

#define OWNED(h) (g_present_owns_window && (HWND)(uintptr_t)(h) == peggle_window())

static void shim_ScreenToClient(void) {
    HWND w = (HWND)(uintptr_t)ARG(0);
    POINT* p = (POINT*)(uintptr_t)ARG(1);
    g_eax = ScreenToClient(w, p);
    if (g_eax && p && OWNED(w)) *p = to_frame(w, *p);
    g_esp += 4 + 2 * 4;
}

static void shim_MoveWindow(void) {
    if (OWNED(ARG(0))) g_eax = TRUE;
    else g_eax = MoveWindow((HWND)(uintptr_t)ARG(0), ARG(1), ARG(2), ARG(3), ARG(4), ARG(5));
    g_esp += 4 + 6 * 4;
}

static void shim_SetWindowPos(void) {
    if (OWNED(ARG(0))) g_eax = TRUE;
    else g_eax = SetWindowPos((HWND)(uintptr_t)ARG(0), (HWND)(uintptr_t)ARG(1), ARG(2), ARG(3), ARG(4), ARG(5), ARG(6));
    g_esp += 4 + 7 * 4;
}

/* F9-F12, Alt+Enter and the menu's right-click are the presenter's alone. */
static void shim_PeekMessageA(void) {
    MSG* m = (MSG*)(uintptr_t)ARG(0);
    for (;;) {
        g_eax = PeekMessageA(m, (HWND)(uintptr_t)ARG(1), ARG(2), ARG(3), ARG(4));
        if (!g_eax || !(ARG(4) & PM_REMOVE) || !present_takes_message(m)) break;
        TranslateMessage(m);
        DispatchMessageA(m);
    }
    g_esp += 4 + 5 * 4;
}

native32_shim_t g_remaster_shims[] = {
    { "ScreenToClient", shim_ScreenToClient },
    { "MoveWindow", shim_MoveWindow },
    { "SetWindowPos", shim_SetWindowPos },
    { "PeekMessageA", shim_PeekMessageA },
};
int g_remaster_nshims = sizeof g_remaster_shims / sizeof g_remaster_shims[0];

/* ---- the pad ------------------------------------------------------------- */

int g_pad_on = 1;
static double g_px = 400, g_py = 300;   /* the pad's pointer, in frame pixels */
static unsigned g_held;

static void pad_post(UINT msg, WPARAM wp) {
    HWND w = peggle_window();
    if (!w) return;
    /* The window's procedure is the presenter's, which maps client points to
     * frame pixels: hand it the client point of the frame point. */
    int cw, ch;
    present_rect r;
    present_client(&cw, &ch);
    present_fit(cw, ch, &g_frame, g_present.scale, &r);
    int x = r.left + (int)(g_px * (r.right - r.left) / g_frame.w);
    int y = r.top + (int)(g_py * (r.bottom - r.top) / g_frame.h);
    PostMessageA(w, msg, wp, MAKELPARAM(x, y));
}

/* Once a frame, on the game's thread. */
static void pad_frame(void) {
    present_pad p;
    if (!g_pad_on || !present_pad_read(&p)) return;
    const double dz = 0.25;
    int moved = 0;
    double m = sqrt(p.lx * p.lx + p.ly * p.ly);
    if (m > dz) {   /* aim: from the launcher (400, 45) toward the stick */
        double a = atan2(p.ly, p.lx);
        g_px = 400 + cos(a) * 320, g_py = 45 + sin(a) * 320;
        moved = 1;
    }
    if (fabs(p.rx) > dz || fabs(p.ry) > dz) {   /* the pointer, for the menus */
        g_px += p.rx * 12, g_py += p.ry * 12;
        moved = 1;
    }
    unsigned b = p.buttons, down = b & ~g_held, up = g_held & ~b;
    if (b & (PRESENT_PAD_LB | PRESENT_PAD_RB)) {   /* a nudge of the aim, about the launcher */
        double a = atan2(g_py - 45, g_px - 400) + (b & PRESENT_PAD_LB ? -0.004 : 0.004);
        double r = hypot(g_px - 400, g_py - 45);
        g_px = 400 + cos(a) * r, g_py = 45 + sin(a) * r;
        moved = 1;
    }
    g_px = g_px < 0 ? 0 : g_px > g_frame.w - 1 ? g_frame.w - 1 : g_px;
    g_py = g_py < 0 ? 0 : g_py > g_frame.h - 1 ? g_frame.h - 1 : g_py;
    if (moved) pad_post(WM_MOUSEMOVE, b & PRESENT_PAD_A ? MK_LBUTTON : 0);
    if (down & PRESENT_PAD_A) pad_post(WM_LBUTTONDOWN, MK_LBUTTON);
    if (up & PRESENT_PAD_A) pad_post(WM_LBUTTONUP, 0);
    if (down & PRESENT_PAD_START) PostMessageA(peggle_window(), WM_KEYDOWN, VK_ESCAPE, 1 | (1 << 16));
    if (up & PRESENT_PAD_START) PostMessageA(peggle_window(), WM_KEYUP, VK_ESCAPE, 1 | (1 << 16) | 0xC0000000);
    g_held = b;
}

/* ---- start --------------------------------------------------------------- */

void remaster_start(void) {
    native32_on_present_take(take);   /* the mirror, in --classic too (for --shot) */
    if (!g_remaster) return;
    g_pad_on = present_ini_int("display", "pad", 1) != 0;
    present_dpi_aware();   /* the window's real pixels: the picture is drawn at them */
}
