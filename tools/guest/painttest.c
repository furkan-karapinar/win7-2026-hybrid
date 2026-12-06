/* painttest.exe : N18 F.4 check. A window that repaints itself (GDI, no size/position change) 3 s after it is shown:
   white -> red, then every 2 s alternates. Such a repaint produces no kernel sprite message, so whether the Win7 DWM
   shows it depends only on dwmtrans' DirtySprite flush. Claude, 2026-12-06. Build: cl /O1 painttest.c user32.lib gdi32.lib */
#include <windows.h>

static int g_red;

static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_TIMER:
        g_red = !g_red;
        InvalidateRect(h, NULL, FALSE);
        SetTimer(h, 1, 2000, NULL);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        RECT rc;
        HDC dc = BeginPaint(h, &ps);
        HBRUSH b = CreateSolidBrush(g_red ? RGB(220, 0, 0) : RGB(255, 255, 255));
        GetClientRect(h, &rc);
        FillRect(dc, &rc, b);
        DeleteObject(b);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE p, LPWSTR c, int s)
{
    WNDCLASSW wc = {0};
    MSG msg;
    HWND h;
    wc.lpfnWndProc = wp; wc.hInstance = hi; wc.hCursor = LoadCursor(NULL, IDC_ARROW); wc.lpszClassName = L"PaintTest";
    RegisterClassW(&wc);
    h = CreateWindowExW(0, L"PaintTest", L"painttest", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 600, 380, 300, 220, NULL, NULL,
                        hi, NULL);
    SetTimer(h, 1, 3000, NULL);
    (void)p; (void)c; (void)s;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) DispatchMessageW(&msg);
    return 0;
}
