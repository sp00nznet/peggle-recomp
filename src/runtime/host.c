/*
 * Peggle Deluxe (PopCap, 2007; the Steam release) - static recompilation host.
 *
 * A 32-bit host on pcrecomp's runtime/native32. The game is one executable,
 * work/Peggle.exe (the game out of its PopCap DRM wrapper, tools/drm/popcapdrm.py),
 * mapped at its own base 0x00400000 and lifted whole. Every import goes to the
 * real Windows DLL; DirectDraw 7 and Direct3D 7 come in through GetProcAddress
 * (SexyApp loads ddraw.dll itself) and get native32's DirectDraw as an import
 * would. bass.dll and j2k-codec.dll, the game's own DLLs, load natively from
 * the game folder. What is here is only what is specific to this game:
 *
 *  - the launcher's part: the game asks the DRM launcher it was wrapped in
 *    whether it is registered (launcher.c); the Steam launcher says yes for
 *    an owned copy, and so does the host;
 *  - the registry: its settings go to a sandbox of its own, never the real
 *    HKCU\Software\Steam\Peggle, and the first run starts windowed;
 *  - --shot and --record from the frames it presents, scripted input, the
 *    watchdog and the fault report.
 *
 * Linked at /BASE:0x60000000 (CMakeLists.txt) so the guest's
 * 0x00400000..0x006F2000 is free when the image is mapped.
 */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <ddraw.h>
#include <psapi.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "native32.h"
#include "recomp_trace.h"
#include "peggle.h"
#include "present/present.h"

#define EXE_BASE 0x00400000u

static native32_module_t g_mods[] = { { "Peggle.exe", EXE_BASE } };
static char g_game_dir[MAX_PATH], g_work_dir[MAX_PATH];
static DWORD g_watchdog_s;
static void record_close(void);

static void shim_MessageBoxA(void) {
    const char* text = ARG(1) ? (const char*)(uintptr_t)ARG(1) : "";
    const char* cap = ARG(2) ? (const char*)(uintptr_t)ARG(2) : "";
    fprintf(stderr, "[messagebox] %s: %s\n", cap, text);
    uint32_t b = ARG(3) & MB_TYPEMASK;
    g_eax = (b == MB_YESNO || b == MB_YESNOCANCEL) ? IDNO
          : (b == MB_RETRYCANCEL || b == MB_OKCANCEL) ? IDCANCEL
          : b == MB_ABORTRETRYIGNORE ? IDABORT : IDOK;
    g_esp += 4 + 4 * 4;
}

static void shim_OutputDebugStringA(void) {
    if (ARG(0)) fprintf(stderr, "[dbg] %s", (const char*)(uintptr_t)ARG(0));
    g_esp += 4 + 4;
}

/* The game ends itself with ExitProcess, which would skip the recording's end. */
static void shim_ExitProcess(void) {
    printf("[host] ExitProcess(%u) from sub_%08X\n", ARG(0), g_cur_func);
    record_close();
    recomp_trace_flush();
    ExitProcess(ARG(0));
}

/* Where the profiles go: a folder that cannot be made is said, not silent. */
static void shim_CreateDirectoryA(void) {
    const char* p = (const char*)(uintptr_t)ARG(0);
    g_eax = CreateDirectoryA(p, (LPSECURITY_ATTRIBUTES)(uintptr_t)ARG(1));
    DWORD e = GetLastError();
    if (!g_eax && e != ERROR_ALREADY_EXISTS) fprintf(stderr, "[host] CreateDirectoryA(\"%s\") failed: %lu\n", p ? p : "", e);
    SetLastError(e);
    g_esp += 4 + 2 * 4;
}

/* The profiles and high scores: SexyApp keeps them under the common AppData
 * folder, <it>\Steam\Peggle\userdata (the RegistryKey). The host answers that
 * folder with saves\ beside the program, so the recompiled game's profiles
 * are its own, as its settings are (registry_first), and the original's in
 * C:\ProgramData\Steam\Peggle are never touched. (Asked of the real shell32
 * inside native32's registry sandbox, it fails with 0x80070002 and the game
 * builds its paths from an unfilled buffer.) */
static char g_saves[MAX_PATH];
static void shim_SHGetFolderPathA(void) {
    typedef HRESULT (WINAPI *f_t)(HWND, int, HANDLE, DWORD, LPSTR);
    static f_t real;
    char* out = (char*)(uintptr_t)ARG(4);
    if ((ARG(1) & 0xFF) == 0x23 && out) {   /* CSIDL_COMMON_APPDATA */
        CreateDirectoryA(g_saves, NULL);
        lstrcpynA(out, g_saves, MAX_PATH);
        g_eax = S_OK;
    } else {
        if (!real) real = (f_t)GetProcAddress(LoadLibraryA("shell32.dll"), "SHGetFolderPathA");
        g_eax = (uint32_t)real((HWND)(uintptr_t)ARG(0), (int)ARG(1), (HANDLE)(uintptr_t)ARG(2), ARG(3), out);
    }
    g_esp += 4 + 5 * 4;
}

static native32_shim_t g_shims[] = {
    { "SHGetFolderPathA", shim_SHGetFolderPathA },
    { "CreateDirectoryA", shim_CreateDirectoryA },
    { "MessageBoxA", shim_MessageBoxA },
    { "OutputDebugStringA", shim_OutputDebugStringA },
    { "ExitProcess", shim_ExitProcess },
};

/* ---- diagnostics ---------------------------------------------------------- */

void recomp_not_lifted(uint32_t va) {
    fprintf(stderr, "\n[not-lifted] sub_%08X  (called from 0x%08X)\n", va, g_cur_func);
    recomp_dump_trace("not-lifted");
    native32_dump_icalls(8);
    fflush(stderr);
    TerminateProcess(GetCurrentProcess(), 2);
}

recomp_func_t recomp_lookup_manual(uint32_t va) { (void)va; return NULL; }

static LONG CALLBACK crash(EXCEPTION_POINTERS* ep) {
    static volatile LONG once;
    EXCEPTION_RECORD* r = ep->ExceptionRecord;
    HMODULE hm;
    if ((r->ExceptionCode & 0xF0000000u) != 0xC0000000u) return EXCEPTION_CONTINUE_SEARCH;
    /* A fault inside a DLL is its own business first (ddraw and bass probe
     * with __try); only the host (lifted code) and code outside any module. */
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)r->ExceptionAddress, &hm) && hm != GetModuleHandleA(NULL))
        return EXCEPTION_CONTINUE_SEARCH;
    if (InterlockedExchange(&once, 1)) { Sleep(5000); TerminateProcess(GetCurrentProcess(), 3); }
    fprintf(stderr, "\n=== fault 0x%08lX at %p, thread %lu ===\n", r->ExceptionCode, r->ExceptionAddress,
            GetCurrentThreadId());
    if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2)
        fprintf(stderr, "  %s of 0x%08X\n", r->ExceptionInformation[0] == 0 ? "read" :
                r->ExceptionInformation[0] == 1 ? "write" : "execute", (uint32_t)r->ExceptionInformation[1]);
    fprintf(stderr, "  in lifted sub_%08X, last native call %s\n", g_cur_func, g_cur_import);
    fprintf(stderr, "  eax=%08X ecx=%08X edx=%08X ebx=%08X esp=%08X ebp=%08X esi=%08X edi=%08X\n",
            g_eax, g_ecx, g_edx, g_ebx, g_esp, g_ebp, g_esi, g_edi);
    native32_dump_icalls(12);
    recomp_trace_flush();
    TerminateProcess(GetCurrentProcess(), 3);
    return EXCEPTION_CONTINUE_SEARCH;
}

static DWORD g_close_s;   /* --close S: the window closed then, as its close box would */
static DWORD WINAPI close_later(LPVOID unused) {
    (void)unused;
    Sleep(g_close_s * 1000);
    printf("[close] WM_CLOSE to the game's window\n");
    PostMessageA(peggle_window(), WM_CLOSE, 0, 0);
    return 0;
}

static DWORD g_trace_at;   /* --native-trace-at S: the trace from then on */
static DWORD WINAPI trace_later(LPVOID unused) {
    (void)unused;
    Sleep(g_trace_at * 1000);
    native32_trace_native = 1;
    return 0;
}

static int g_stats;   /* --stats: frames a second, every 5 s */
static DWORD WINAPI stats_thread(LPVOID unused) {
    (void)unused;
    for (LONG last = 0;; ) {
        Sleep(5000);
        LONG now = g_frames;
        PROCESS_MEMORY_COUNTERS_EX m = { sizeof m };
        GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&m, sizeof m);
        printf("[stats] %.1f frames/s, private %u MB, working set %u MB (peak %u)\n", (now - last) / 5.0,
               (unsigned)(m.PrivateUsage >> 20), (unsigned)(m.WorkingSetSize >> 20), (unsigned)(m.PeakWorkingSetSize >> 20));
        last = now;
    }
}

static DWORD WINAPI watchdog(LPVOID unused) {
    (void)unused;
    Sleep(g_watchdog_s * 1000);
    fprintf(stderr, "\n[watchdog] %lu s: in sub_%08X, last native call %s, %u indirect calls, %ld frames\n",
            g_watchdog_s, g_cur_func, g_cur_import, g_icall_count, g_frames);
    native32_dump_icalls(8);
    recomp_trace_flush();
    fflush(stderr);
    record_close();
    TerminateProcess(GetCurrentProcess(), 4);
    return 0;
}

/* ---- the frames: --shot S FILE and --record FILE.mp4 ----------------------
 * native32 hands over the surface each frame is blitted to the window from
 * (SexyApp windowed: its 800x600 back buffer) or the primary after a flip
 * (fullscreen). Read with Lock: on --headless's private desktop a GDI copy
 * of the window is black. */
volatile LONG g_frames;
static DWORD g_shot_s[16];
static char g_shot_file[16][MAX_PATH];
static int g_shots;
static volatile LONG g_shot_due = -1;
static char g_record[MAX_PATH];
static FILE* g_rec;
static int g_rec_w, g_rec_h;

static void write_bmp(const char* file, int w, int h, const uint8_t* bgrx) {
    DWORD stride = ((DWORD)w * 3 + 3) & ~3u;
    BITMAPINFOHEADER bh = { sizeof bh, w, h, 1, 24, BI_RGB };
    BITMAPFILEHEADER fh = { 0x4D42, sizeof fh + sizeof bh + stride * h, 0, 0, sizeof fh + sizeof bh };
    uint8_t* row = (uint8_t*)calloc(1, stride);
    FILE* f = fopen(file, "wb");
    if (f && row) {
        fwrite(&fh, sizeof fh, 1, f);
        fwrite(&bh, sizeof bh, 1, f);
        for (int y = h - 1; y >= 0; y--) {
            for (int x = 0; x < w; x++) memcpy(row + x * 3, bgrx + ((size_t)y * w + x) * 4, 3);
            fwrite(row, stride, 1, f);
        }
        printf("[shot] %dx%d -> %s\n", w, h, file);
    }
    if (f) fclose(f);
    free(row);
}

/* The surface's pixels as 32-bit BGRX, top-down; *w x *h. NULL if it won't lock. */
static uint8_t* grab(IDirectDrawSurface7* s, int* w, int* h) {
    DDSURFACEDESC2 d;
    memset(&d, 0, sizeof d);
    d.dwSize = sizeof d;
    if (FAILED(IDirectDrawSurface7_Lock(s, NULL, &d, DDLOCK_WAIT | DDLOCK_READONLY, NULL))) return NULL;
    int bpp = d.ddpfPixelFormat.dwRGBBitCount;
    uint8_t* out = (bpp == 16 || bpp == 32) ? (uint8_t*)malloc((size_t)d.dwWidth * d.dwHeight * 4) : NULL;
    for (DWORD y = 0; out && y < d.dwHeight; y++) {
        const uint8_t* src = (const uint8_t*)d.lpSurface + (size_t)y * d.lPitch;
        uint32_t* dst = (uint32_t*)out + (size_t)y * d.dwWidth;
        if (bpp == 32) memcpy(dst, src, d.dwWidth * 4);
        else
            for (DWORD x = 0; x < d.dwWidth; x++) {
                uint16_t p = ((const uint16_t*)src)[x];
                uint32_t r = (p >> 11) & 31, g = (p >> 5) & 63, b = p & 31;
                dst[x] = (r << 19 | r >> 2 << 16) | (g << 10 | g >> 4 << 8) | (b << 3 | b >> 2);
            }
    }
    IDirectDrawSurface7_Unlock(s, NULL);
    *w = d.dwWidth;
    *h = d.dwHeight;
    return out;
}

static void on_present(void* surface, int version) {
    InterlockedIncrement(&g_frames);
    if (g_shot_due < 0 && !g_record[0]) return;
    /* SexyApp blits from an IDirectDrawSurface (version 1): read it as a 7. */
    IDirectDrawSurface7* s7 = NULL;
    if (version == 7) IDirectDrawSurface7_AddRef(s7 = (IDirectDrawSurface7*)surface);
    else IUnknown_QueryInterface((IUnknown*)surface, &IID_IDirectDrawSurface7, (void**)&s7);
    if (!s7) return;
    int w, h;
    uint8_t* px = grab(s7, &w, &h);
    IDirectDrawSurface7_Release(s7);
    if (!px) return;
    LONG due = g_shot_due;
    if (due >= 0) {
        write_bmp(g_shot_file[due], w, h, px);
        InterlockedExchange(&g_shot_due, -1);
    }
    if (g_record[0]) {
        if (!g_rec) {
            char cmd[MAX_PATH + 256];
            _snprintf(cmd, sizeof cmd - 1, "ffmpeg -hide_banner -loglevel error -y -f rawvideo -pix_fmt bgr0 -s %dx%d "
                      "-use_wallclock_as_timestamps 1 -i - -vf format=yuv420p -fps_mode vfr \"%s\"", w, h, g_record);
            cmd[sizeof cmd - 1] = 0;
            g_rec = _popen(cmd, "wb");
            g_rec_w = w, g_rec_h = h;
            if (!g_rec) { fprintf(stderr, "[record] cannot start ffmpeg\n"); g_record[0] = 0; }
        }
        if (g_rec && w == g_rec_w && h == g_rec_h) fwrite(px, (size_t)w * h * 4, 1, g_rec);
    }
    free(px);
}

/* ponytail: a 200 ms grace for the frame in flight, not a lock. */
static void record_close(void) {
    if (!g_rec) return;
    g_record[0] = 0;
    Sleep(200);
    _pclose(g_rec);
    g_rec = NULL;
}

static DWORD WINAPI shot_thread(LPVOID unused) {
    (void)unused;
    DWORD t0 = GetTickCount();
    for (int i = 0; i < g_shots; i++) {
        DWORD at = t0 + g_shot_s[i] * 1000, now = GetTickCount();
        if (at > now) Sleep(at - now);
        InterlockedExchange(&g_shot_due, i);
        for (int k = 0; k < 100 && g_shot_due >= 0; k++) Sleep(20);
        if (InterlockedExchange(&g_shot_due, -1) >= 0) {
            HWND w = peggle_window();
            RECT r = { 0 };
            if (w) GetClientRect(w, &r);
            printf("[shot] no frame in 2 s (%ld so far); window %p %ldx%ld%s%s%s: its contents instead\n",
                   g_frames, (void*)w, r.right, r.bottom, w && IsWindowVisible(w) ? " visible" : "",
                   w && IsIconic(w) ? " minimized" : "", w && GetForegroundWindow() == w ? " in front" : "");
            if (w && r.right > 0 && r.bottom > 0) {   /* a GDI copy: black on --headless's desktop */
                HDC wdc = GetDC(w), mdc = CreateCompatibleDC(wdc);
                BITMAPINFO bi = { { sizeof(BITMAPINFOHEADER), r.right, -r.bottom, 1, 32, BI_RGB } };
                void* bits;
                HBITMAP bm = CreateDIBSection(wdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
                HGDIOBJ old = SelectObject(mdc, bm);
                BitBlt(mdc, 0, 0, r.right, r.bottom, wdc, 0, 0, SRCCOPY);
                GdiFlush();
                write_bmp(g_shot_file[i], r.right, r.bottom, (const uint8_t*)bits);
                SelectObject(mdc, old);
                DeleteObject(bm);
                DeleteDC(mdc);
                ReleaseDC(w, wdc);
            }
        }
    }
    return 0;
}

/* ---- --key VK@S, --click X,Y@S, --click X,Y,X2,Y2@S (a drag), --move X,Y@S -----
 * Posted to the game's window in its 800x600 client coordinates, not
 * SendInput: under --headless the window is on a desktop of its own, and
 * SendInput would type into the user's session. Real input (netlab play
 * steps, a person) reaches the game the usual way. */
static struct { int x, y, x2, y2, move; WORD vk; DWORD at; } g_input[128];
static int g_ninput;

static BOOL CALLBACK find_window(HWND w, LPARAM out) {
    DWORD pid;
    char cls[64];
    GetWindowThreadProcessId(w, &pid);
    if (pid == GetCurrentProcessId() && GetClassNameA(w, cls, sizeof cls) && !strcmp(cls, "MainWindow")) {
        *(HWND*)out = w;
        return FALSE;
    }
    return TRUE;
}

HWND peggle_window(void) {
    HWND w = NULL;
    EnumWindows(find_window, (LPARAM)&w);
    return w;
}

static DWORD WINAPI input_thread(LPVOID unused) {
    (void)unused;
    DWORD t0 = GetTickCount();
    for (int i = 0; i < g_ninput; i++) {
        DWORD at = t0 + g_input[i].at, now = GetTickCount();
        if (at > now) Sleep(at - now);
        HWND w = peggle_window();
        if (!w) { printf("[input] no window\n"); continue; }
        if (g_input[i].vk) {
            UINT sc = MapVirtualKeyA(g_input[i].vk, 0);
            LPARAM lp = 1 | ((LPARAM)sc << 16);
            PostMessageA(w, WM_KEYDOWN, g_input[i].vk, lp);   /* its TranslateMessage makes the WM_CHAR */
            Sleep(120);
            PostMessageA(w, WM_KEYUP, g_input[i].vk, lp | 0xC0000000);
            printf("[key] 0x%02X at %lu ms\n", g_input[i].vk, GetTickCount() - t0);
            continue;
        }
        int x = g_input[i].x, y = g_input[i].y, x2 = g_input[i].x2, y2 = g_input[i].y2;
        PostMessageA(w, WM_MOUSEMOVE, 0, MAKELPARAM(x, y));
        if (g_input[i].move) { printf("[move] %d,%d at %lu ms\n", x, y, GetTickCount() - t0); continue; }
        Sleep(200);
        PostMessageA(w, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
        Sleep(120);
        for (int k = 1; k <= 10 && (x2 != x || y2 != y); k++) {
            PostMessageA(w, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(x + (x2 - x) * k / 10, y + (y2 - y) * k / 10));
            Sleep(60);
        }
        PostMessageA(w, WM_LBUTTONUP, 0, MAKELPARAM(x2, y2));
        printf("[click] %d,%d at %lu ms\n", x, y, GetTickCount() - t0);
    }
    return 0;
}

static int add_input(const char* spec, int kind) {   /* 0 key, 1 click, 2 move */
    const char* at = strchr(spec, '@');
    if (!at || g_ninput >= 128) return 0;
    memset(&g_input[g_ninput], 0, sizeof g_input[0]);
    if (kind) {
        int n = sscanf(spec, "%d,%d,%d,%d", &g_input[g_ninput].x, &g_input[g_ninput].y,
                       &g_input[g_ninput].x2, &g_input[g_ninput].y2);
        if (n == 2) g_input[g_ninput].x2 = g_input[g_ninput].x, g_input[g_ninput].y2 = g_input[g_ninput].y;
        else if (n != 4) return 0;
        g_input[g_ninput].move = kind == 2;
    } else {
        g_input[g_ninput].vk = (WORD)strtoul(spec, NULL, 0);
    }
    g_input[g_ninput++].at = (DWORD)(atof(at + 1) * 1000);
    return 1;
}

/* ---- the registry ---------------------------------------------------------
 * SexyApp keeps its settings in HKCU\Software\<partner.xml's RegistryKey>:
 * Steam\Peggle. They go to native32's sandbox (HKCU\Software\pcrecomp\sandbox\
 * peggle-recomp), so the original's own settings are never touched. A first
 * run starts in a window (ScreenMode 0); the original starts fullscreen. */
static void registry_first(void) {
    HKEY k;
    DWORD v = 0, n = sizeof v;
    const char* key = "Software\\pcrecomp\\sandbox\\peggle-recomp\\HKCU\\Software\\Steam\\Peggle";
    if (RegCreateKeyExA(HKEY_CURRENT_USER, key, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &k, NULL)) return;
    if (RegQueryValueExA(k, "ScreenMode", NULL, NULL, (BYTE*)&v, &n)) {
        v = 0;
        RegSetValueExA(k, "ScreenMode", 0, REG_DWORD, (const BYTE*)&v, sizeof v);
    }
    RegCloseKey(k);
}

static int host_main(int argc, char** argv) {
    const char* game = "game";
    const char* exe = "work\\Peggle.exe";
    const char* guest_args = "";
    int run = 0, sound = 0;
    setvbuf(stderr, NULL, _IONBF, 0);
    setvbuf(stdout, NULL, _IONBF, 0);
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--classic")) g_remaster = 0;
    if (g_remaster) present_load_settings();   /* peggle.ini; the command line wins */
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--sound")) sound = 1;
    if (g_remaster && g_present.muted) sound = 0;   /* the F10 menu's Mute */
    /* Muted unless --sound: native32_init mutes the process's audio session
     * when PCRECOMP_MUTE=1. Set before the relaunches, which inherit it. */
    if (!sound) SetEnvironmentVariableA("PCRECOMP_MUTE", "1");
    for (int i = 1; i < argc; i++) {
        int rc;
        if (!strcmp(argv[i], "--headless") && (rc = native32_headless()) >= 0) return rc;
    }
    for (int i = 1; i < argc; i++) {
        int n = recomp_trace_arg(argc, argv, i);
        if (n) { i += n - 1; continue; }
        if (!strcmp(argv[i], "--run")) run = 1;
        else if (!strcmp(argv[i], "--headless") || !strcmp(argv[i], "--sound")) ;
        else if (!strcmp(argv[i], "--game") && i + 1 < argc) game = argv[++i];
        else if (!strcmp(argv[i], "--exe") && i + 1 < argc) exe = argv[++i];
        else if (!strcmp(argv[i], "--args") && i + 1 < argc) guest_args = argv[++i];
        else if (!strcmp(argv[i], "--watchdog") && i + 1 < argc) g_watchdog_s = strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "--shot") && i + 2 < argc && g_shots < 16) {
            g_shot_s[g_shots] = strtoul(argv[++i], NULL, 0);
            GetFullPathNameA(argv[++i], MAX_PATH, g_shot_file[g_shots++], NULL);
        }
        else if (!strcmp(argv[i], "--key") && i + 1 < argc) { if (!add_input(argv[++i], 0)) return 1; }
        else if (!strcmp(argv[i], "--click") && i + 1 < argc) { if (!add_input(argv[++i], 1)) return 1; }
        else if (!strcmp(argv[i], "--move") && i + 1 < argc) { if (!add_input(argv[++i], 2)) return 1; }
        else if (!strcmp(argv[i], "--record") && i + 1 < argc) GetFullPathNameA(argv[++i], MAX_PATH, g_record, NULL);
        else if (!strcmp(argv[i], "--native-trace")) native32_trace_native = 1;
        else if (!strcmp(argv[i], "--stats")) g_stats = 1;
        else if (!strcmp(argv[i], "--close") && i + 1 < argc) g_close_s = strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "--saves") && i + 1 < argc) GetFullPathNameA(argv[++i], MAX_PATH, g_saves, NULL);
        else if (!strcmp(argv[i], "--native-trace-at") && i + 1 < argc) g_trace_at = strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "--callbacks")) native32_trace_callbacks = 1;
        else if (!strcmp(argv[i], "--classic")) ;
        else if (!strcmp(argv[i], "--no-pad")) g_pad_on = 0;
        else if (g_remaster && present_arg(argc, argv, &i)) ;   /* --fullscreen, --windowed, --scale ... */
        else {
            printf("usage: peggle [--run] [--game DIR] [--exe FILE] [--classic] [--sound] [--no-pad]\n"
                   "              [--fullscreen|--windowed] [--scale sharp|smooth|crt|nearest|integer]\n"
                   "              [--headless] [--watchdog S] [--stats] [--shot S FILE.bmp] [--record FILE.mp4]\n"
                   "              [--close S] [--saves DIR (default: saves beside the program)]\n"
                   "              [--key VK@S] [--click X,Y@S] [--click X,Y,X2,Y2@S] [--move X,Y@S]\n"
                   "              [--args \"<the game's switches>\"] [--native-trace] [--native-trace-at S] [--callbacks]\n"
                   "  --game: the installed game (main.pak, bass.dll); --exe: the game out of its\n"
                   "  wrapper (setup writes work\\Peggle.exe). Settings: peggle.ini beside the program.\n");
            recomp_trace_help();
            return argv[i][1] == 'h' || argv[i][2] == 'h' ? 0 : 1;
        }
    }
    char exe_full[MAX_PATH], *base;
    GetFullPathNameA(game, MAX_PATH, g_game_dir, NULL);
    GetFullPathNameA(exe, MAX_PATH, exe_full, &base);
    if (!base || _stricmp(base, "Peggle.exe")) { fprintf(stderr, "--exe must name a Peggle.exe\n"); return 1; }
    lstrcpynA(g_work_dir, exe_full, (int)(base - exe_full));
    if (!g_saves[0]) {   /* saves\ beside the program */
        char* slash;
        GetModuleFileNameA(NULL, g_saves, MAX_PATH);
        if ((slash = strrchr(g_saves, '\\')) != NULL) strcpy(slash + 1, "saves");
    }
    native32_hold_image(exe_full, EXE_BASE);

    native32_init();
    {   /* The game parses its own command line (SexyApp refuses a switch it
         * does not know): its exe in the game folder, and --args. */
        char line[2 * MAX_PATH];
        _snprintf(line, sizeof line - 1, "\"%s\\Peggle.exe\"%s%s", g_game_dir, *guest_args ? " " : "", guest_args);
        line[sizeof line - 1] = 0;
        native32_set_command_line(line);
    }
    if (!native32_registry_sandbox("peggle-recomp")) { fprintf(stderr, "cannot make the registry sandbox\n"); return 1; }
    registry_first();
    AddVectoredExceptionHandler(0, crash);
    printf("Peggle recomp host\n  lifted functions in dispatch: %u\n", recomp_dispatch_count);
    /* Mapped from work\, reported in the game folder: SexyApp finds its data
     * beside the program. */
    if (native32_modules_map(g_work_dir, g_game_dir, g_mods, 1) != 1) {
        fprintf(stderr, "cannot map %s at 0x%08X\n", exe_full, EXE_BASE);
        return 1;
    }
    /* The host's shims, and the remaster's window calls unless --classic. */
    native32_shim_t shims[32];
    int nshims = 0;
    for (int i = 0; i < (int)(sizeof g_shims / sizeof g_shims[0]); i++) shims[nshims++] = g_shims[i];
    for (int i = 0; g_remaster && i < g_remaster_nshims; i++) shims[nshims++] = g_remaster_shims[i];
    int missing = native32_modules_bind(shims, nshims);
    if (missing) fprintf(stderr, "warning: %d imports unresolved\n", missing);
    IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)(uintptr_t)(EXE_BASE + MEM32(EXE_BASE + 0x3C));
    uint32_t entry = EXE_BASE + nt->OptionalHeader.AddressOfEntryPoint;
    if (!run) {
        printf("\n(dry run: mapped and bound; --run enters 0x%08X)\n", entry);
        return missing ? 1 : 0;
    }
    if (!SetCurrentDirectoryA(g_game_dir)) { fprintf(stderr, "cannot enter %s\n", g_game_dir); return 1; }
    native32_on_present(on_present);
    remaster_start();
    if (!launcher_start()) { fprintf(stderr, "cannot start the launcher's stand-in\n"); return 1; }
    if (g_watchdog_s) CloseHandle(CreateThread(NULL, 0, watchdog, NULL, 0, NULL));
    if (g_shots) CloseHandle(CreateThread(NULL, 0, shot_thread, NULL, 0, NULL));
    if (g_stats) CloseHandle(CreateThread(NULL, 0, stats_thread, NULL, 0, NULL));
    if (g_close_s) CloseHandle(CreateThread(NULL, 0, close_later, NULL, 0, NULL));
    if (g_trace_at) CloseHandle(CreateThread(NULL, 0, trace_later, NULL, 0, NULL));
    if (g_ninput) CloseHandle(CreateThread(NULL, 0, input_thread, NULL, 0, NULL));
    if (!native32_attach_imports(EXE_BASE)) return 1;
    printf("  audio: %s\n  entering 0x%08X\n\n", sound ? "on" : "muted (--sound to hear it)", entry);
    native32_call_guest(entry, 0, NULL);
    record_close();
    printf("\nentry returned eax=%08X\n", g_eax);
    return (int)g_eax;
}

/* Lifted code runs on the host's C stack and nests deeply, so it gets 16 MB on
 * a thread of its own; the first thread is linked with 256 KB (CMakeLists.txt)
 * so its stack fits below the image (native32_hold_image). */
static int g_argc;
static char** g_argv;
static DWORD WINAPI host_thread(LPVOID unused) { (void)unused; return (DWORD)host_main(g_argc, g_argv); }

int main(int argc, char** argv) {
    DWORD code = 1;
    g_argc = argc;
    g_argv = argv;
    HANDLE t = CreateThread(NULL, 16u << 20, host_thread, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!t) return 1;
    WaitForSingleObject(t, INFINITE);
    GetExitCodeThread(t, &code);
    return (int)code;
}
