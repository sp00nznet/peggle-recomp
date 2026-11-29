/*
 * The DRM launcher's part.
 *
 * Peggle.exe as installed is PopCap's launcher (DRMProtectRun2) with the game
 * inside it. The launcher checks the licence (the Steam build asks Steam
 * whether the account owns the game), then runs the game, which looks for it
 * and asks it questions through registered window messages. The game's side,
 * read from its code (its DRM client at 0x431B10):
 *
 *   PopCapDrm_IPC           the game broadcasts it (wParam its process id,
 *                           lParam its own message window) to find the launcher
 *   PopCapDrm_IPC_Response  the launcher answers: wParam the same process id,
 *                           lParam the launcher's window. The game keeps that
 *                           window and sends it everything else
 *   PopCapDRM_QueryData     wParam 4: is it registered (non-zero: yes);
 *                           0 and 2: the trial's minutes played and allowed
 *   PopCapDRM_EnableTiming, _EnableLocking, _ShowScreen, _BuyGame, _ForceLock,
 *   PopCapDRM_WaitUI        the trial's clock and its screens
 *
 * Unanswered, the game is the trial: partner.xml's MarketingMode is Stage3,
 * and an unregistered copy locks Adventure from its third stage. The Steam
 * launcher answers "registered" for an owned copy, and this does the same:
 * setup builds only from the Steam install (README). The trial's clock and
 * screens are never needed, and get 0.
 */
#include "peggle.h"
#include <stdio.h>

static UINT m_ipc, m_ipc_response, m_query;
static HWND g_launcher;

static LRESULT CALLBACK launcher_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    static int asked[8];
    if (m == m_ipc && w == GetCurrentProcessId()) {
        printf("[launcher] the game's DRM client found us\n");
        PostMessageA((HWND)l, m_ipc_response, w, (LPARAM)h);
        return 0;
    }
    if (m == m_query) {
        if (w < 8 && !asked[w]++) printf("[launcher] query %u: %s\n", (unsigned)w, w == 4 ? "registered" : "0");
        return w == 4;
    }
    return DefWindowProcA(h, m, w, l);
}

static DWORD WINAPI launcher_thread(LPVOID ready) {
    WNDCLASSA wc = { 0 };
    wc.lpfnWndProc = launcher_proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.lpszClassName = "PeggleRecompLauncher";
    RegisterClassA(&wc);
    /* Top-level (a broadcast reaches only those) and never shown. */
    g_launcher = CreateWindowExA(0, wc.lpszClassName, "", WS_POPUP, 0, 0, 0, 0, NULL, NULL, wc.hInstance, NULL);
    SetEvent((HANDLE)ready);
    MSG msg;
    while (g_launcher && GetMessageA(&msg, NULL, 0, 0) > 0) DispatchMessageA(&msg);
    return 0;
}

int launcher_start(void) {
    m_ipc = RegisterWindowMessageA("PopCapDrm_IPC");
    m_ipc_response = RegisterWindowMessageA("PopCapDrm_IPC_Response");
    m_query = RegisterWindowMessageA("PopCapDRM_QueryData");
    HANDLE ready = CreateEventA(NULL, TRUE, FALSE, NULL);
    CloseHandle(CreateThread(NULL, 0, launcher_thread, ready, 0, NULL));
    WaitForSingleObject(ready, 5000);
    CloseHandle(ready);
    return g_launcher != NULL;
}
