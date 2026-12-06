/* msglog.exe : top-level overlapped window that logs non-client/syscommand traffic to C:\Users\Public\msglog.txt.
   Used to see where a caption min/max button click gets lost (N18 F.3). Logs mouse/pointer messages only, no keyboard.
   Claude, 2026-12-05. Build: cl /O1 msglog.c user32.lib gdi32.lib */
#include <windows.h>
#include <stdio.h>

static FILE *g_f;
static DWORD g_t0;

static const char *nm(UINT m)
{
    switch (m) {
    case WM_NCHITTEST: return "NCHITTEST"; case WM_NCLBUTTONDOWN: return "NCLBUTTONDOWN";
    case WM_NCLBUTTONUP: return "NCLBUTTONUP"; case WM_LBUTTONUP: return "LBUTTONUP"; case WM_SYSCOMMAND: return "SYSCOMMAND";
    case WM_CAPTURECHANGED: return "CAPTURECHANGED"; case WM_NCMOUSELEAVE: return "NCMOUSELEAVE";
    case WM_WINDOWPOSCHANGING: return "WINDOWPOSCHANGING"; case WM_SIZE: return "SIZE"; case WM_GETMINMAXINFO: return "GETMINMAXINFO";
    case WM_ENTERSIZEMOVE: return "ENTERSIZEMOVE"; case WM_EXITSIZEMOVE: return "EXITSIZEMOVE"; case 0x00AE: return "NCUAHDRAWCAPTION";
    case 0x00AF: return "NCUAHDRAWFRAME"; case WM_NCPOINTERUP: return "NCPOINTERUP"; case WM_NCPOINTERDOWN: return "NCPOINTERDOWN";
    case WM_POINTERCAPTURECHANGED: return "POINTERCAPTURECHANGED";
    default: return NULL;
    }
}

static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM w, LPARAM l)
{
    LRESULT r;
    const char *n = nm(m);
    char pb[16];
    if (!n && m >= 0x240 && m <= 0x25F) { wsprintfA(pb, "PTR_%03X", m); n = pb; }   /* pointer messages */
    if (m == WM_DESTROY) { PostQuitMessage(0); }
    r = DefWindowProcW(h, m, w, l);
    if (n && !(m == WM_NCHITTEST && r == HTCLIENT)) {
        fprintf(g_f, "%6lu %-22s w=%llx l=%llx -> %llx\n", GetTickCount() - g_t0, n, (unsigned long long)w,
                (unsigned long long)l, (unsigned long long)r);
        fflush(g_f);
    }
    return r;
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE p, LPWSTR c, int s)
{
    WNDCLASSW wc = {0}; MSG msg; HWND h;
    g_f = fopen("C:\\Users\\Public\\msglog.txt", "w");
    g_t0 = GetTickCount();
    wc.lpfnWndProc = wp; wc.hInstance = hi; wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1); wc.lpszClassName = L"MsgLogWnd";
    RegisterClassW(&wc);
    h = CreateWindowExW(0, L"MsgLogWnd", L"msglog", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 200, 200, 400, 300, NULL, NULL, hi, NULL);
    fprintf(g_f, "hwnd %p\n", h); fflush(g_f);
    (void)p; (void)c; (void)s;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    fclose(g_f);
    return 0;
}
