/* winlist.exe [class] : list visible top-level windows of the current desktop (hwnd, pid/tid, hung, rect, class,
   title); windows whose class matches the argument also get their child tree. Run in the console session
   (agent 'runsys'). Claude, 2026-12-05 (N18 F). Build: cl /O1 winlist.c user32.lib */
#include <windows.h>
#include <stdio.h>

static const char *g_cls;

static void line(HWND h, int depth)
{
    char c[128], t[128];
    RECT r;
    DWORD pid = 0, tid = GetWindowThreadProcessId(h, &pid);
    GetClassNameA(h, c, sizeof c);
    t[0] = 0; GetWindowTextA(h, t, sizeof t);
    GetWindowRect(h, &r);
    printf("%*s%p pid %lu tid %lu %s%s%s (%ld,%ld)-(%ld,%ld) [%s] '%s'\n", depth * 2, "", h, pid, tid,
           IsWindowVisible(h) ? "vis" : "hid", IsHungAppWindow(h) ? " HUNG" : "", IsIconic(h) ? " min" : "",
           r.left, r.top, r.right, r.bottom, c, t);
}

static BOOL CALLBACK child(HWND h, LPARAM d)
{
    if (GetParent(h) != (HWND)((LPARAM *)d)[0]) return TRUE;   /* direct children only; recurse below */
    line(h, (int)((LPARAM *)d)[1]);
    { LPARAM nd[2] = { (LPARAM)h, ((LPARAM *)d)[1] + 1 }; EnumChildWindows(h, child, (LPARAM)nd); }
    return TRUE;
}

static BOOL CALLBACK top(HWND h, LPARAM d)
{
    char c[128];
    UNREFERENCED_PARAMETER(d);
    if (!IsWindowVisible(h)) return TRUE;
    line(h, 0);
    GetClassNameA(h, c, sizeof c);
    if (g_cls && !lstrcmpiA(c, g_cls)) { LPARAM nd[2] = { (LPARAM)h, 1 }; EnumChildWindows(h, child, (LPARAM)nd); }
    return TRUE;
}

int main(int argc, char **argv)
{
    g_cls = argc > 1 ? argv[1] : NULL;
    EnumWindows(top, 0);
    return 0;
}
