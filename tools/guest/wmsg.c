/* wmsg.exe <hwnd-hex> <msg-hex> [wparam-hex] [lparam-hex] : SendMessageTimeout (5 s) and print the result,
   elapsed ms and the window rect before/after. Probes whether a window's thread processes messages.
   Claude, 2026-12-05 (N18 F). Build: cl /O1 wmsg.c user32.lib */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    HWND h; UINT m; WPARAM w = 0; LPARAM l = 0; DWORD_PTR r = 0; DWORD t; LRESULT ok; RECT a, b;
    if (argc < 3) { printf("usage: wmsg hwnd msg [wp] [lp]\n"); return 2; }
    h = (HWND)(ULONG_PTR)_strtoui64(argv[1], NULL, 16);
    m = strtoul(argv[2], NULL, 16);
    if (argc > 3) w = (WPARAM)_strtoui64(argv[3], NULL, 16);
    if (argc > 4) l = (LPARAM)_strtoui64(argv[4], NULL, 16);
    GetWindowRect(h, &a);
    t = GetTickCount();
    ok = SendMessageTimeoutA(h, m, w, l, SMTO_NORMAL, 5000, &r);
    t = GetTickCount() - t;
    Sleep(500);
    GetWindowRect(h, &b);
    printf("ok=%Id err=%lu result=%Ix ms=%lu rect (%ld,%ld)-(%ld,%ld) -> (%ld,%ld)-(%ld,%ld) vis=%d hung=%d\n", ok,
           ok ? 0 : GetLastError(), r, t, a.left, a.top, a.right, a.bottom, b.left, b.top, b.right, b.bottom,
           IsWindowVisible(h), IsHungAppWindow(h));
    return 0;
}
