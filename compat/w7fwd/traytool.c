/*
 * traytool.exe - N18 C.9/C.10 experiment tool (black taskbar, Start menu). Claude, 2026-12-02.
 *   traytool <mode> [class]   z = re-assert z-order (SetWindowPos HWND_TOPMOST, no move/size/activate)
 *                             c = SendMessage WM_DWMCOMPOSITIONCHANGED      r = RedrawWindow (frame + children)
 *                             h = hide + show (SW_HIDE / SW_SHOWNA)          s = 1px resize and back
 *                             e = list every top-level window of the class: style, exstyle, rect, visible,
 *                                 layered attributes
 * Acts on Shell_TrayWnd unless a class is given; result to OutputDebugString "TRAYTOOL:".
 */
#include <windows.h>

static void say(const char *f, DWORD a, DWORD b, DWORD c, DWORD d, DWORD e, DWORD g, DWORD h)
{
    char m[256];
    wsprintfA(m, f, a, b, c, d, e, g, h);
    OutputDebugStringA(m);
}

void __cdecl tool_main(void)
{
    LPWSTR cl = GetCommandLineW(), p = cl, cls = L"Shell_TrayWnd";
    HWND h;
    BOOL r = FALSE; RECT rc; WCHAR mode;
    DWORD_PTR res = 0;
    if (*p == '"') { p++; while (*p && *p != '"') p++; if (*p) p++; } else while (*p && *p != ' ') p++;
    while (*p == ' ') p++;
    mode = *p;
    if (*p) p++;
    while (*p == ' ') p++;
    if (*p) cls = p;
    h = FindWindowW(cls, NULL);
    GetWindowRect(h, &rc);
    switch (mode) {
    case 'z': r = SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); break;
    case 'c': r = (BOOL)SendMessageTimeoutW(h, 0x031E, 0, 0, SMTO_ABORTIFHUNG, 3000, &res); break;
    case 'r': r = RedrawWindow(h, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW); break;
    case 'h': r = ShowWindow(h, SW_HIDE); Sleep(300); r = ShowWindow(h, SW_SHOWNA); break;
    case 's':
        r = SetWindowPos(h, NULL, 0, 0, rc.right - rc.left, rc.bottom - rc.top - 1, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        Sleep(300);
        r = SetWindowPos(h, NULL, 0, 0, rc.right - rc.left, rc.bottom - rc.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        break;
    case 'b': case 'B': {   /* b: DwmEnableBlurBehindWindow(region = window rect at 0,0), B: same without region */
        typedef struct { DWORD f; BOOL e; HRGN r; BOOL t; } BBH;
        typedef LONG (WINAPI *PFN)(HWND, const BBH *);
        PFN bb = (PFN)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmEnableBlurBehindWindow");
        BBH b = { 1, TRUE, NULL, FALSE };
        if (mode == 'b') { b.f = 3; b.r = CreateRectRgn(0, 0, 407, rc.bottom - rc.top); }
        r = bb ? bb(h, &b) : -2;
        say("TRAYTOOL: blur %08x hr %08x%c%c%c%c%c\n", (DWORD)(ULONG_PTR)h, (DWORD)r, ' ', ' ', ' ', ' ', ' ');
        break; }
    case 'g': {   /* window region of every window of the class (N18 C.10) */
        for (h = FindWindowExW(NULL, NULL, cls, NULL); h; h = FindWindowExW(NULL, h, cls, NULL)) {
            HRGN rg = CreateRectRgn(0, 0, 0, 0); RECT bx = {0};
            int ty = GetWindowRgn(h, rg);
            GetRgnBox(rg, &bx);
            say("TRAYTOOL: rgn hwnd %08x type %d box %d,%d,%d,%d bytes %u\n", (DWORD)(ULONG_PTR)h, ty, bx.left, bx.top,
                bx.right, bx.bottom, GetRegionData(rg, 0, NULL));
            DeleteObject(rg);
        }
        r = TRUE;
        break; }
    case 'e':
        for (h = FindWindowExW(NULL, NULL, cls, NULL); h; h = FindWindowExW(NULL, h, cls, NULL)) {
            COLORREF ck = 0; BYTE a = 0; DWORD fl = 0;
            BOOL la = GetLayeredWindowAttributes(h, &ck, &a, &fl);
            GetWindowRect(h, &rc);
            say("TRAYTOOL: hwnd %08x style %08x ex %08x vis %u rect %d,%d %c\n", (DWORD)(ULONG_PTR)h,
                (DWORD)GetWindowLongW(h, GWL_STYLE), (DWORD)GetWindowLongW(h, GWL_EXSTYLE), IsWindowVisible(h),
                rc.left, rc.top, ' ');
            say("TRAYTOOL:   size %dx%d layeredattr %u alpha %u flags %x%c%c\n", rc.right - rc.left, rc.bottom - rc.top,
                la, a, fl, ' ', ' ');
        }
        r = TRUE;
        break;
    }
    say("TRAYTOOL: mode %c hwnd %08x -> %d err %u%c%c%c\n", (DWORD)mode, (DWORD)(ULONG_PTR)FindWindowW(cls, NULL), r,
        GetLastError(), ' ', ' ', ' ');
    ExitProcess(0);
}
