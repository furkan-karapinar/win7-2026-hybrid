/* uxtdwm7.dll - N18 Faz B: theme layer for the Win7 uDWM (Windows\dwm7). Claude, 2026-12-01.
 *
 * Why: Win7 uDWM (CTopLevelWindow::EnsureImages) needs the Win7 DWMWindow class (TMT_SIZINGMARGINS per part).
 * The 19041 uxtheme cannot load the Win7 aero.msstyles (its loader requires the AMAP resource -> 0x80070715),
 * and the 19041 DWMWindow class has no SIZINGMARGINS for the Win7 part ids (0x80070490).
 *
 * What: uDWM's UxTheme.dll import is redirected to this DLL (stage_w10k -Dwm7, same-length name). The 8 functions
 * uDWM imports are served by a private copy of the original Win7 uxtheme (dwm7\w7uxthm.dll):
 *   w7uxthm #2  OpenThemeFile(path, color, size, &hThemeFile, fGlobal=0)   - parses the Win7 msstyles in-process
 *   w7uxthm #16 OpenThemeDataFromFile(hThemeFile, hwnd, classList, 0)       - HTHEME bound to that file
 *   GetThemeInt/Color/Stream/Margins/Rect, CloseThemeData                    - the Win7 functions as they are
 *   GetCurrentThemeName                                                       - the msstyles path that was opened
 * Win7 CThemeServices::LoadTheme parses the file itself, then hands the section to the Win7 theme service over
 * \ThemeApiPort (NtConnectPort; NtRequestWaitReplyPort API 7: req+0x60 section -> reply +0x28 status, +0x30 HRESULT,
 * +0x38 section handle). There is no Win7 theme service on 19041, so the copy's ntdll IAT entries for those two
 * calls are pointed here (in memory, this process only) and API 7 is answered locally with a duplicate of the
 * section the copy created. Every other port goes to ntdll unchanged. The msstyles signature check
 * (CThemeSignature::Verify) runs unchanged.
 */
#include <windows.h>

typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } USTR;
typedef LONG (NTAPI *PFN_CONN)(HANDLE *, USTR *, void *, void *, void *, ULONG *, void *, ULONG *);
typedef LONG (NTAPI *PFN_RWR)(HANDLE, void *, void *);
typedef HRESULT (WINAPI *PFN_OTF)(LPCWSTR, LPCWSTR, LPCWSTR, void **, int);
typedef HANDLE (WINAPI *PFN_OTDFF)(void *, HWND, LPCWSTR, int);

extern IMAGE_DOS_HEADER __ImageBase;
#define FAKE_PORT ((HANDLE)(ULONG_PTR)0x7e7e0)

static HMODULE g_w7;
static void *g_file;
static LONG volatile g_state;         /* 0 untried, 1 loading, 2 ready, 3 failed */
static WCHAR g_path[MAX_PATH];
static PFN_CONN g_conn;
static PFN_RWR g_rwr;

static void dbg(const char *f, DWORD a, DWORD b, DWORD c)
{
    char m[256];
    wsprintfA(m, f, a, b, c);
    OutputDebugStringA(m);
}

static LONG NTAPI H_NtConnectPort(HANDLE *ph, USTR *name, void *qos, void *cv, void *sv, ULONG *ml, void *ci, ULONG *cl)
{
    static const WCHAR want[] = L"\\ThemeApiPort";
    if (name && name->Buffer && name->Length == sizeof want - sizeof(WCHAR) &&
        CompareStringOrdinal(name->Buffer, name->Length / 2, want, -1, TRUE) == CSTR_EQUAL) {
        *ph = FAKE_PORT;
        dbg("UXTDWM7: \\ThemeApiPort connect emulated%c%c%c\n", ' ', ' ', ' ');
        return 0;
    }
    return g_conn(ph, name, qos, cv, sv, ml, ci, cl);
}

static LONG NTAPI H_NtRequestWaitReplyPort(HANDLE h, void *req, void *rep)
{
    unsigned char *q = (unsigned char *)req, *r = (unsigned char *)rep;
    DWORD api;
    if (h != FAKE_PORT) return g_rwr(h, req, rep);
    api = *(DWORD *)(q + 0x28);
    *(LONG *)(r + 0x28) = 0;
    if (api == 7) {   /* LoadTheme: register the section the client built -> give back a handle to it */
        HANDLE out = NULL;
        BOOL ok = DuplicateHandle(GetCurrentProcess(), *(HANDLE *)(q + 0x60), GetCurrentProcess(), &out, 0, FALSE,
                                  DUPLICATE_SAME_ACCESS);
        *(LONG *)(r + 0x30) = ok ? S_OK : HRESULT_FROM_WIN32(GetLastError());
        *(HANDLE *)(r + 0x38) = ok ? out : NULL;
        dbg("UXTDWM7: ThemeApiPort LoadTheme -> section %x dup=%u%c\n", (DWORD)(ULONG_PTR)out, ok, ' ');
    } else {
        *(LONG *)(r + 0x30) = E_NOTIMPL;
        dbg("UXTDWM7: ThemeApiPort api %u -> E_NOTIMPL%c%c\n", api, ' ', ' ');
    }
    return 0;
}

/* point the copy's ntdll!NtConnectPort / NtRequestWaitReplyPort IAT slots at the handlers above */
static int hook_iat(HMODULE m)
{
    unsigned char *b = (unsigned char *)m;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    IMAGE_DATA_DIRECTORY *dd = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(b + dd->VirtualAddress);
    int n = 0;
    for (; d->Name; d++) {
        IMAGE_THUNK_DATA64 *o, *t;
        if (lstrcmpiA((char *)(b + d->Name), "ntdll.dll")) continue;
        o = (IMAGE_THUNK_DATA64 *)(b + d->OriginalFirstThunk);
        t = (IMAGE_THUNK_DATA64 *)(b + d->FirstThunk);
        for (; o->u1.AddressOfData; o++, t++) {
            const char *nm;
            void *fn = NULL;
            DWORD old;
            if (IMAGE_SNAP_BY_ORDINAL64(o->u1.Ordinal)) continue;
            nm = (const char *)((IMAGE_IMPORT_BY_NAME *)(b + o->u1.AddressOfData))->Name;
            if (!lstrcmpA(nm, "NtConnectPort")) { g_conn = (PFN_CONN)t->u1.Function; fn = (void *)H_NtConnectPort; }
            else if (!lstrcmpA(nm, "NtRequestWaitReplyPort")) { g_rwr = (PFN_RWR)t->u1.Function; fn = (void *)H_NtRequestWaitReplyPort; }
            if (!fn) continue;
            if (VirtualProtect(&t->u1.Function, 8, PAGE_READWRITE, &old)) {
                t->u1.Function = (ULONGLONG)fn;
                VirtualProtect(&t->u1.Function, 8, old, &old);
                n++;
            }
        }
    }
    return n;
}

static void load(void)
{
    WCHAR dll[MAX_PATH], *s;
    DWORD n = GetModuleFileNameW((HMODULE)&__ImageBase, dll, MAX_PATH - 16);
    PFN_OTF otf;
    HRESULT hr = E_FAIL;
    int hooked = 0;
    for (s = dll + n; s > dll && s[-1] != L'\\'; s--) ;
    lstrcpyW(s, L"w7uxthm.dll");
    g_w7 = LoadLibraryW(dll);
    if (!g_w7) { dbg("UXTDWM7: w7uxthm.dll load failed %u%c%c\n", GetLastError(), ' ', ' '); goto fail; }
    hooked = hook_iat(g_w7);
    otf = (PFN_OTF)GetProcAddress(g_w7, MAKEINTRESOURCEA(2));
    if (hooked != 2 || !otf) { dbg("UXTDWM7: hook %d otf %d%c\n", hooked, otf != NULL, ' '); goto fail; }
    n = GetWindowsDirectoryW(g_path, MAX_PATH - 48);
    lstrcpyW(g_path + n, L"\\Resources\\Themes\\aero7\\aero.msstyles");
    if (GetFileAttributesW(g_path) == INVALID_FILE_ATTRIBUTES)   /* -W7Theme: the Win7 file is the system theme */
        lstrcpyW(g_path + n, L"\\Resources\\Themes\\aero\\aero.msstyles");
    hr = otf(g_path, L"NormalColor", L"NormalSize", &g_file, 0);
    dbg("UXTDWM7: Win7 OpenThemeFile hr=%08x file=%x aero7=%u\n", (DWORD)hr, (DWORD)(ULONG_PTR)g_file,
        g_path[n + 22] == L'7');
    if (FAILED(hr) || !g_file) goto fail;
    InterlockedExchange(&g_state, 2);
    return;
fail:
    InterlockedExchange(&g_state, 3);
}

static BOOL ready(void)
{
    if (g_state == 0 && !InterlockedCompareExchange(&g_state, 1, 0)) load();
    while (g_state == 1) Sleep(1);
    return g_state == 2;
}

static FARPROC w7(const char *name) { return ready() ? GetProcAddress(g_w7, name) : NULL; }

/* N18 Faz C.10: uxthem7 (Win7 explorer / shell32 / comctl32) serves the Win7 Start menu classes (StartPanelPriv,
 * StartPanelComposited::*) from this same private Win7 uxtheme copy; it reaches any of the copy's exports here. */
#pragma comment(linker, "/EXPORT:W7Proc=X_W7Proc")
FARPROC WINAPI X_W7Proc(const char *name) { return w7(name); }

#pragma comment(linker, "/EXPORT:OpenThemeData=X_OpenThemeData")
HANDLE WINAPI X_OpenThemeData(HWND hwnd, LPCWSTR cls)
{
    static PFN_OTDFF f;
    HANDLE h;
    if (!ready()) return NULL;
    if (!f) f = (PFN_OTDFF)GetProcAddress(g_w7, MAKEINTRESOURCEA(16));
    h = f ? f(g_file, hwnd, cls, 0) : NULL;
    dbg("UXTDWM7: OpenThemeData(%x) -> %x%c\n", (DWORD)(ULONG_PTR)hwnd, (DWORD)(ULONG_PTR)h, ' ');
    return h;
}

#pragma comment(linker, "/EXPORT:GetCurrentThemeName=X_GetCurrentThemeName")
HRESULT WINAPI X_GetCurrentThemeName(LPWSTR fn, int cf, LPWSTR col, int cc, LPWSTR sz, int cs)
{
    if (!ready()) return E_FAIL;
    if (fn && cf > 0) lstrcpynW(fn, g_path, cf);
    if (col && cc > 0) lstrcpynW(col, L"NormalColor", cc);
    if (sz && cs > 0) lstrcpynW(sz, L"NormalSize", cs);
    return S_OK;
}

typedef HRESULT (WINAPI *PFN_P1)(HANDLE);
typedef HRESULT (WINAPI *PFN_P5)(HANDLE, int, int, int, void *);
typedef HRESULT (WINAPI *PFN_P7)(HANDLE, void *, int, int, int, void *, void *);
typedef HRESULT (WINAPI *PFN_STREAM)(HANDLE, int, int, int, void **, DWORD *, HINSTANCE);

#pragma comment(linker, "/EXPORT:CloseThemeData=X_CloseThemeData")
HRESULT WINAPI X_CloseThemeData(HANDLE h) { PFN_P1 f = (PFN_P1)w7("CloseThemeData"); return f ? f(h) : E_FAIL; }

#pragma comment(linker, "/EXPORT:GetThemeInt=X_GetThemeInt")
HRESULT WINAPI X_GetThemeInt(HANDLE h, int p, int s, int id, int *v)
{ PFN_P5 f = (PFN_P5)w7("GetThemeInt"); return f ? f(h, p, s, id, v) : E_FAIL; }

#pragma comment(linker, "/EXPORT:GetThemeColor=X_GetThemeColor")
HRESULT WINAPI X_GetThemeColor(HANDLE h, int p, int s, int id, COLORREF *v)
{ PFN_P5 f = (PFN_P5)w7("GetThemeColor"); return f ? f(h, p, s, id, v) : E_FAIL; }

#pragma comment(linker, "/EXPORT:GetThemeRect=X_GetThemeRect")
HRESULT WINAPI X_GetThemeRect(HANDLE h, int p, int s, int id, RECT *v)
{
    PFN_P5 f = (PFN_P5)w7("GetThemeRect");
    HRESULT hr = f ? f(h, p, s, id, v) : E_FAIL;
    if (FAILED(hr)) dbg("UXTDWM7: GetThemeRect p%d id%d -> %08x\n", p, id, (DWORD)hr);
    return hr;
}

#pragma comment(linker, "/EXPORT:GetThemeMargins=X_GetThemeMargins")
HRESULT WINAPI X_GetThemeMargins(HANDLE h, HDC dc, int p, int s, int id, LPCRECT rc, void *v)
{
    PFN_P7 f = (PFN_P7)w7("GetThemeMargins");
    HRESULT hr = f ? f(h, dc, p, s, id, (void *)rc, v) : E_FAIL;
    if (FAILED(hr)) dbg("UXTDWM7: GetThemeMargins p%d id%d -> %08x\n", p, id, (DWORD)hr);
    return hr;
}

#pragma comment(linker, "/EXPORT:GetThemeStream=X_GetThemeStream")
HRESULT WINAPI X_GetThemeStream(HANDLE h, int p, int s, int id, void **pv, DWORD *cb, HINSTANCE hi)
{
    PFN_STREAM f = (PFN_STREAM)w7("GetThemeStream");
    HRESULT hr = f ? f(h, p, s, id, pv, cb, hi) : E_FAIL;
    if (FAILED(hr)) dbg("UXTDWM7: GetThemeStream p%d id%d -> %08x\n", p, id, (DWORD)hr);
    return hr;
}
