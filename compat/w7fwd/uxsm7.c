/*
 * uxsm7.dll - in-process stand-in for the Win7 UxSms service (N18 Faz A.2). Claude, 2026-11-30.
 * The patched Win7 dwm.exe (%windir%\dwm7) imports "uxsm7.dll" instead of "ntdll.dll" (same length). Every ntdll
 * function dwm.exe imports forwards to the 19041 ntdll unchanged, except the old-LPC client calls on one port:
 *
 * Win7: UxSms (uxsms.dll, LocalSystem) starts dwm.exe per session. dwm!CDwmAppHost::InitializeSessionPort then
 *   CPortClient::ConnectWithNameNative -> NtConnectPort(L"\UxSmsApiPort")
 *   SendComplexSyncRequestNative(cmd 1, SESSION_PORTPATH 0x76 bytes in, SESSION_INIT 0x10 bytes out)
 *       -> NtRequestWaitReplyPort; reply: PORT_MESSAGE.DataLength 8+0x10, +0x2C HRESULT, +0x30 SESSION_INIT
 *   SESSION_INIT (uxsms!CSessionAnchor::LpcRequestSessionInit): +0 anchor DWORD (dwm never reads it), +4 UxSms pid
 *   (CSessionPort+0x98), +8 SYNCHRONIZE handle of the UxSms process, duplicated into dwm:
 *   CSessionPort::SetSessionInitInfo RegisterWaitForSingleObject(it, TerminateIfOrphaned) - dwm exits when it fires.
 *   uxsms checks the caller is the dwm it started itself (IsPrivilegedLpcClient pid / parent pid) and opens it.
 * 19041: winlogon (dwminit) starts dwm as DWM-n, no UxSms anchor -> connect / OpenProcess fail -> dwm exits
 * D0000022 (dwm7a). Here: the connect returns a private handle (an unnamed event, so NtClose stays valid), cmd 1 is
 * answered with SESSION_INIT {0, parent pid, handle of the parent process (dwmlnch, which dies with dwminit's
 * dwm) or a never-set event}, other commands with E_NOTIMPL (logged). uxsms never connects back to dwm's session
 * port, which only served Win7 dwmapi clients (19041 apps query composition through win32k). Log prefix "UXSM7:".
 */
#include <windows.h>
#include <winternl.h>
#include <sddl.h>

#pragma comment(linker, "/EXPORT:NtConnectPort=U7NtConnectPort")
#pragma comment(linker, "/EXPORT:NtRequestWaitReplyPort=U7NtRequestWaitReplyPort")
#pragma comment(linker, "/EXPORT:NtRequestPort=U7NtRequestPort")
#pragma comment(linker, "/EXPORT:NtClose=U7NtClose")
#pragma comment(linker, "/EXPORT:NtReplyWaitReceivePort=U7NtReplyWaitReceivePort")
#pragma comment(linker, "/EXPORT:NtCreateWaitablePort=U7NtCreateWaitablePort")   /* N18 C.9 */
#pragma comment(linker, "/EXPORT:NtAcceptConnectPort=U7NtAcceptConnectPort")     /* N18 C.9 diag */
#define F(n) __pragma(comment(linker, "/EXPORT:" #n "=ntdll." #n))
F(RtlCaptureContext) F(RtlLookupFunctionEntry) F(RtlVirtualUnwind) F(DbgPrompt) F(NtQuerySystemInformation)
F(DbgPrintEx) F(RtlCaptureStackBackTrace) F(WinSqmAddToStreamEx) F(NtReplyPort)
F(WinSqmIsOptedIn) F(NtCompleteConnectPort)
F(WinSqmIncrementDWORD) F(RtlFreeSid) F(NtQueryInformationProcess) F(NtWaitForSingleObject) F(RtlNtStatusToDosError)
F(NtOpenEvent) F(NtAlpcSendWaitReceivePort) F(EtwEventWriteNoRegistration) F(NtAlpcConnectPort)
F(RtlAllocateAndInitializeSid) F(RtlUpcaseUnicodeChar) F(RtlInitUnicodeString) F(RtlInsertElementGenericTable)
F(RtlIsGenericTableEmpty) F(RtlLookupElementGenericTable) F(RtlInitializeGenericTable) F(EtwEventEnabled)
F(EtwEventRegister) F(EtwEventUnregister) F(RtlEnumerateGenericTableWithoutSplaying) F(RtlDeleteElementGenericTable)
F(WinSqmAddToStream) F(EtwEventWrite)

typedef LONG (NTAPI *PFN_CONN)(HANDLE *, UNICODE_STRING *, void *, void *, void *, ULONG *, void *, ULONG *);
typedef LONG (NTAPI *PFN_RWR)(HANDLE, void *, void *);
typedef LONG (NTAPI *PFN_RP)(HANDLE, void *);
typedef LONG (NTAPI *PFN_CLOSE)(HANDLE);

static HANDLE g_port;               /* the emulated \UxSmsApiPort client handle */

static FARPROC nt(const char *n) { return GetProcAddress(GetModuleHandleW(L"ntdll.dll"), n); }

static void logf(const char *f, DWORD a, DWORD b, DWORD c)
{
    char m[200];
    wsprintfA(m, f, a, b, c);
    OutputDebugStringA(m);
}

static DWORD parent_pid(void)
{
    PROCESS_BASIC_INFORMATION pbi;
    ULONG n = 0;
    typedef LONG (NTAPI *PFN_QIP)(HANDLE, ULONG, void *, ULONG, ULONG *);
    PFN_QIP q = (PFN_QIP)nt("NtQueryInformationProcess");
    if (q && q(GetCurrentProcess(), 0, &pbi, sizeof(pbi), &n) >= 0) return (DWORD)(ULONG_PTR)pbi.Reserved3;
    return 0;                       /* Reserved3 = InheritedFromUniqueProcessId */
}

LONG NTAPI U7NtConnectPort(HANDLE *ph, UNICODE_STRING *name, void *qos, void *cv, void *sv, ULONG *maxlen,
                           void *ci, ULONG *cilen)
{
    static const WCHAR want[] = L"\\UxSmsApiPort";
    if (name && name->Buffer && name->Length == sizeof(want) - sizeof(WCHAR)) {
        WCHAR tmp[sizeof(want) / sizeof(WCHAR)];
        USHORT i;
        for (i = 0; i < name->Length / sizeof(WCHAR); i++) tmp[i] = name->Buffer[i];
        tmp[i] = 0;
        if (!lstrcmpiW(tmp, want)) {
            HANDLE h = CreateEventW(NULL, TRUE, FALSE, NULL);
            if (!h) return (LONG)0xC0000017;            /* STATUS_NO_MEMORY */
            *ph = h;
            InterlockedExchangePointer(&g_port, h);
            if (maxlen) *maxlen = 0x200;
            if (cilen) *cilen = 0;
            logf("UXSM7: \\UxSmsApiPort connect emulated (pid %u, parent %u)%c\n", GetCurrentProcessId(), parent_pid(), ' ');
            return 0;
        }
    }
    return ((PFN_CONN)nt("NtConnectPort"))(ph, name, qos, cv, sv, maxlen, ci, cilen);
}

static void dump_ring(const char *nm, unsigned char *mod, DWORD idx_rva, DWORD fr_rva, int t)
{
    char m[200];
    DWORD last = *(DWORD *)(mod + idx_rva) & 0xff, k, n = 0;
    for (k = 0; k < 256 && n < 32; k++) {
        unsigned char *e = mod + fr_rva + k * 40;
        ULONG_PTR *fr = (ULONG_PTR *)(e + 0x10);
        if (!*(DWORD *)e && !*(DWORD *)(e + 8)) continue;
        n++;
        wsprintfA(m, "UXSM7: t%d %s err[%u] hr=%08x tid=%u line=%u ret=%x %x %x\n", t, nm, k, *(DWORD *)e,
                  *(DWORD *)(e + 4), *(DWORD *)(e + 8),
                  fr[0] ? (DWORD)(fr[0] - (ULONG_PTR)mod) : 0, fr[1] ? (DWORD)(fr[1] - (ULONG_PTR)mod) : 0,
                  fr[2] ? (DWORD)(fr[2] - (ULONG_PTR)mod) : 0);
        OutputDebugStringA(m);
    }
    wsprintfA(m, "UXSM7: t%d %s err index=%u entries=%u\n", t, nm, last, n);
    OutputDebugStringA(m);
}

/* Diagnostics (read-only): the composition-start conditions of dwm!CDwmAppHost::ProcessModeChange, read from the
 * Win7 dwm.exe 6.1.7600 image (TimeDateStamp 4a5bc541, RVAs from its PDB). Logged at 5/20/45/90 s. Also the first 40 messages dwm receives on its own ports. */
static DWORD WINAPI diag_thread(void *unused)
{
    static const DWORD at[] = { 5000, 15000, 25000, 45000 };
    unsigned char *b = (unsigned char *)GetModuleHandleW(NULL);
    IMAGE_NT_HEADERS *nh = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    int i;
    (void)unused;
    if (nh->FileHeader.TimeDateStamp != 0x4a5bc541) { logf("UXSM7: diag off (dwm.exe %08x)%c%c\n", nh->FileHeader.TimeDateStamp, ' ', ' '); return 0; }
    for (i = 0; i < 4; i++) {
        char m[300];
        Sleep(at[i]);
        wsprintfA(m, "UXSM7: diag t%d proto=%x themed=%u prefs=%x pol=%x enByPol=%u rtFail=%u remote=%u ovrPol=%u ovrHost=%u "
                     "poorPerf=%u sysmem=%u assess=%x inModeChg=%u shouldEn=%u\n", i,
                  *(DWORD *)(b + 0x1a164), b[0x1a14a], *(DWORD *)(b + 0x1b3fc), *(DWORD *)(b + 0x1b3f8), b[0x1a1dc],
                  b[0x1a14d], b[0x1a14b], b[0x1a149], b[0x1a14c], b[0x1b400], *(DWORD *)(b + 0x1b404),
                  *(DWORD *)(b + 0x1a170), b[0x1a14e], b[0x1a3b0 + 0x18a]);
        OutputDebugStringA(m);
        {   /* CRedirectionState (s_SessionPort+0xB0): +0 state, +0x70 MIL channel, +0x18C GraphicsCapabilities (0x2C,
             * +0x28 = disqualification event id), +0x1B0 result, +0x1B8 cached, +0x1B9 qualified */
            unsigned char *rs = b + 0x1a3b0;
            DWORD *c = (DWORD *)(rs + 0x18c);
            wsprintfA(m, "UXSM7: caps t%d state=%u chan=%p res=%u cached=%u qual=%u reason=%x | %x %x %x %x %x %x %x %x %x %x\n",
                      i, *(DWORD *)rs, *(void **)(rs + 0x70), rs[0x1b0], rs[0x1b8], rs[0x1b9], *(DWORD *)(rs + 0x1b4),
                      c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8], c[9]);
            OutputDebugStringA(m);
        }
        if (i == 0) {   /* N18 Faz B (dwm7l): uDWM #101 gates on the license value ...-Core-CompositionAllowed
                           (SLGetWindowsInformationDWORD -> NtQueryLicenseValue); log what this kernel returns */
            static const WCHAR *ln[] = { L"Microsoft-Windows-DesktopWindowManager-Core-CompositionAllowed",
                L"Microsoft-Windows-DesktopWindowManager-Core-TransparencyAllowed", L"Kernel-ProductInfo" };
            typedef LONG (WINAPI *PFN_SL)(const WCHAR *, DWORD *);
            typedef LONG (NTAPI *PFN_QLV)(void *, DWORD *, void *, ULONG, ULONG *);
            HMODULE hs = LoadLibraryW(L"slc.dll");
            PFN_SL sl = hs ? (PFN_SL)GetProcAddress(hs, "SLGetWindowsInformationDWORD") : NULL;
            PFN_QLV q = (PFN_QLV)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryLicenseValue");
            int j;
            for (j = 0; j < 3; j++) {
                DWORD v1 = 0xdead, v2 = 0xdead, ty = 0, rl = 0;
                LONG r1 = sl ? sl(ln[j], &v1) : -1, r2 = -1;
                struct { USHORT l, m; const WCHAR *b; } us;
                us.l = (USHORT)(lstrlenW(ln[j]) * 2); us.m = us.l + 2; us.b = ln[j];
                if (q) r2 = q(&us, &ty, &v2, 4, &rl);
                wsprintfA(m, "UXSM7: lic %S SL=%08x v=%x | NtQLV=%08x type=%u v=%x len=%u\n", ln[j], r1, v1, r2, ty, v2, rl);
                OutputDebugStringA(m);
            }
        }
        if (i < 2) {   /* failure rings, every non-empty slot (max 32), RVAs relative to the module:
                          dwmcore 6.1.7601 (4ce7c62d): index RVA d9040, frames RVA dfac0;
                          dwm 6.1.7600 (4a5bc541): index RVA 1b630, frames RVA 1b6c0 (dwm!FUN_10000fcc8);
                          256 x 40 bytes {hr, tid, line, pad, 3 return addresses} */
            unsigned char *dc = (unsigned char *)GetModuleHandleW(L"dwmcore.dll");
            IMAGE_NT_HEADERS *dh = dc ? (IMAGE_NT_HEADERS *)(dc + ((IMAGE_DOS_HEADER *)dc)->e_lfanew) : NULL;
            dump_ring("dwm", b, 0x1b630, 0x1b6c0, i);
            if (dh && dh->FileHeader.TimeDateStamp == 0x4ce7c62d) dump_ring("dwmcore", dc, 0xd9040, 0xdfac0, i);
            else logf("UXSM7: dwmcore %x not 7601/4ce7c62d%c%c\n", (DWORD)(ULONG_PTR)dc, ' ', ' ');
            {   /* uDWM 6.1.7600: ring index RVA 4a3e4, frames RVA 4a500 (uDWM!FUN_7ff72fdec90; records expected HRESULTs too) */
                unsigned char *ud = (unsigned char *)GetModuleHandleW(L"uDWM.dll");
                if (ud) dump_ring("uDWM", ud, 0x4a3e4, 0x4a500, i);
            }
        }
    }
    return 0;
}

LONG NTAPI U7NtRequestWaitReplyPort(HANDLE h, void *req, void *rep)
{
    unsigned char *q = (unsigned char *)req, *r = (unsigned char *)rep;
    DWORD cmd, ppid;
    HANDLE orphan = NULL, hp;
    if (!h || h != g_port) return ((PFN_RWR)nt("NtRequestWaitReplyPort"))(h, req, rep);
    cmd = *(WORD *)q >= 4 ? *(DWORD *)(q + 0x28) : 0;
    if (r != q) { int i; for (i = 0; i < 0x30; i++) r[i] = q[i]; }
    if (cmd == 1) {                                    /* SESSION_INIT */
        ppid = parent_pid();
        hp = ppid ? OpenProcess(SYNCHRONIZE, FALSE, ppid) : NULL;
        orphan = hp ? hp : CreateEventW(NULL, TRUE, FALSE, NULL);
        {   /* path of dwm's own session port, as uxsms would have connected to it */
            char m[200];
            wsprintfA(m, "UXSM7: SessionInit (dwm port %ls) -> uxsms pid=%u orphan=%s\n",
                      (const WCHAR *)(q + 0x30), ppid, hp ? "parent process" : "private event");
            OutputDebugStringA(m);
        }
        *(WORD *)r = 8 + 0x10;
        *(WORD *)(r + 2) = 0x28 + 8 + 0x10;
        *(DWORD *)(r + 0x28) = cmd;
        *(LONG *)(r + 0x2c) = 0;                       /* S_OK */
        *(DWORD *)(r + 0x30) = 0;
        *(DWORD *)(r + 0x34) = ppid;
        *(HANDLE *)(r + 0x38) = orphan;
        { HANDLE t = CreateThread(NULL, 0, diag_thread, NULL, 0, NULL); if (t) CloseHandle(t); }
        return 0;
    }
    logf("UXSM7: sync cmd %u (len %u) -> E_NOTIMPL%c\n", cmd, *(WORD *)q, ' ');
    *(WORD *)r = 8;
    *(WORD *)(r + 2) = 0x30;
    *(DWORD *)(r + 0x28) = cmd;
    *(LONG *)(r + 0x2c) = (LONG)0x80004001;
    return 0;
}

LONG NTAPI U7NtRequestPort(HANDLE h, void *req)
{
    if (h && h == g_port) {
        logf("UXSM7: async cmd %u (len %u) dropped%c\n", *(WORD *)req >= 4 ? *(DWORD *)((unsigned char *)req + 0x28) : 0,
             *(WORD *)req, ' ');
        return 0;
    }
    return ((PFN_RP)nt("NtRequestPort"))(h, req);
}

typedef LONG (NTAPI *PFN_RWRP)(HANDLE, void **, void *, void *);
static LONG g_rcv, g_apin;
static HANDLE g_api;                /* N18 C.9: the client API port (\Sessions\<n>\Windows\DwmApiPort) */

/* N18 C.9 diag: connection requests and traffic on the client API port */
typedef LONG (NTAPI *PFN_ACP)(HANDLE *, void *, void *, BOOLEAN, void *, void *);
LONG NTAPI U7NtAcceptConnectPort(HANDLE *ph, void *ctx, void *msg, BOOLEAN acc, void *sv, void *cv)
{
    LONG st = ((PFN_ACP)nt("NtAcceptConnectPort"))(ph, ctx, msg, acc, sv, cv);
    static LONG n;
    if (InterlockedIncrement(&n) <= 40)
        logf("UXSM7: accept from=%u acc=%u -> %08x\n", msg ? (DWORD)*(ULONG_PTR *)((unsigned char *)msg + 8) : 0, acc,
             (DWORD)st);
    if (cv && n <= 40)   /* REMOTE_PORT_VIEW {Length, ViewSize @8, ViewBase @0x10} (N18 C.10 diag) */
        logf("UXSM7: accept client view size=%u base=%08x len=%u\n", (DWORD)((SIZE_T *)cv)[1],
             (DWORD)((ULONG_PTR *)cv)[2], *(DWORD *)cv);
    return st;
}

LONG NTAPI U7NtReplyWaitReceivePort(HANDLE h, void **ctx, void *rep, void *rcv)
{
    LONG st;
    if (h && h == g_api && rep && InterlockedIncrement(&g_apin) <= 120) {
        unsigned char *p = (unsigned char *)rep;
        char t[160];
        wsprintfA(t, "UXSM7: api reply type=%x len=%u cmd=%08x st=%08x\n", *(WORD *)(p + 4), *(WORD *)p,
                  *(WORD *)p >= 4 ? *(DWORD *)(p + 0x28) : 0, *(WORD *)p >= 8 ? *(DWORD *)(p + 0x2c) : 0);
        OutputDebugStringA(t);
    }
    st = ((PFN_RWRP)nt("NtReplyWaitReceivePort"))(h, ctx, rep, rcv);
    if (h && h == g_api && rcv && st >= 0 && !(*(WORD *)((unsigned char *)rcv + 4) & 0x8000) &&
        InterlockedIncrement(&g_apin) <= 120) {   /* client traffic only (kernel 0x8000 messages share the port) */
        unsigned char *m = (unsigned char *)rcv;
        char t[160];
        wsprintfA(t, "UXSM7: api rcv st=%08x type=%x len=%u from=%u cmd=%08x\n", (DWORD)st, st >= 0 ? *(WORD *)(m + 4) : 0,
                  st >= 0 ? *(WORD *)m : 0, st >= 0 ? (DWORD)*(ULONG_PTR *)(m + 8) : 0,
                  st >= 0 && *(WORD *)m >= 4 ? *(DWORD *)(m + 0x28) : 0);
        OutputDebugStringA(t);
    }
    if (st >= 0 && rcv && InterlockedIncrement(&g_rcv) <= 40) {
        unsigned char *m = (unsigned char *)rcv;
        char t[160];
        wsprintfA(t, "UXSM7: rcv port=%p type=%x len=%u from=%u cmd=%x\n", h, *(WORD *)(m + 4), *(WORD *)m,
                  (DWORD)*(ULONG_PTR *)(m + 8), *(WORD *)m >= 4 ? *(DWORD *)(m + 0x28) : 0);
        OutputDebugStringA(t);
    }
    return st;
}

LONG NTAPI U7NtClose(HANDLE h)
{
    if (h && h == g_port) InterlockedCompareExchangePointer(&g_port, NULL, h);
    return ((PFN_CLOSE)nt("NtClose"))(h);
}

/* N18 C.9 (black taskbar): client API port name. Win7 dwm!CPortBase creates its API port as
 * "\Sessions\<n>\BaseNamedObjects\Dwm-XXXX-ApiPort-XXXX" (random) and hands the path to UxSms, from which the Win7
 * dwmapi learns it (\UxSmsApiPort, emulated here -> no client ever found the port). The 19041 dwmapi (what every
 * process here loads, Win7 explorer included) connects to the fixed "\Sessions\<n>\Windows\DwmApiPort"
 * (dwmapi!CPortClient, NtConnectPort, no connection info) - absent, so DwmEnableBlurBehindWindow /
 * DwmExtendFrameIntoClientArea / thumbnails returned DWM_E_COMPOSITIONDISABLED (dwmprobe) and the taskbar's alpha-0
 * pixels were composed opaque black. Create the Win7 port under the 19041 name instead (the kernel side is unaffected:
 * win32k gets the port through RegisterSessionPort). If that name cannot be created, the original is kept.
 * HKLM\SOFTWARE\dwm7 "KeepApiPortName"=1 disables this. Message ids are translated in dwmtrans. */
typedef LONG (NTAPI *PFN_CWP)(HANDLE *, OBJECT_ATTRIBUTES *, ULONG, ULONG, ULONG);
LONG NTAPI U7NtCreateWaitablePort(HANDLE *ph, OBJECT_ATTRIBUTES *oa, ULONG ci, ULONG msg, ULONG pool)
{
    PFN_CWP f = (PFN_CWP)nt("NtCreateWaitablePort");
    UNICODE_STRING *nm = oa ? oa->ObjectName : NULL;
    LONG st;
    if (nm && nm->Buffer && nm->Length > 18) {
        USHORT i, n = nm->Length / sizeof(WCHAR);
        BOOL hit = FALSE;
        for (i = 0; i + 9 <= n && !hit; i++) {
            USHORT k;
            for (k = 0; k < 9 && nm->Buffer[i + k] == L"-ApiPort-"[k]; k++) {}
            hit = k == 9;
        }
        if (hit) {
            DWORD sess = 0, v = 0, sz = sizeof(v);
            if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\dwm7", L"KeepApiPortName", RRF_RT_REG_DWORD, NULL, &v, &sz)) v = 0;
            if (!v) {
                static WCHAR buf[64];
                UNICODE_STRING un, *old = nm;
                OBJECT_ATTRIBUTES o2 = *oa;
                ProcessIdToSessionId(GetCurrentProcessId(), &sess);
                wsprintfW(buf, L"\\Sessions\\%u\\Windows\\DwmApiPort", sess);
                un.Buffer = buf; un.Length = (USHORT)(lstrlenW(buf) * sizeof(WCHAR)); un.MaximumLength = un.Length + 2;
                o2.ObjectName = &un;
                o2.RootDirectory = NULL;
                {   /* Win7's own descriptor lets no user process connect (dwmprobe: NtConnectPort -> C0000022; Win7
                     * clients reached it through the UxSms handoff). Like the 19041 DwmApiPort: SYSTEM full, PORT_CONNECT
                     * (1) for Everyone and ALL APPLICATION PACKAGES. The port lives in this session's namespace and the
                     * server still checks the caller's session per connection (CheckDesktopByThreadId, user7w). */
                    static PSECURITY_DESCRIPTOR sd;
                    if (!sd && !ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;GA;;;SY)(A;;0x1;;;WD)(A;;0x1;;;AC)",
                                                                                    SDDL_REVISION_1, &sd, NULL))
                        sd = NULL;
                    if (sd) o2.SecurityDescriptor = sd;
                }
                st = f(ph, &o2, ci, msg, pool);
                if (st >= 0) g_api = *ph;
                logf("UXSM7: API port created as \\Sessions\\%u\\Windows\\DwmApiPort -> %08x%c\n", sess, (DWORD)st, ' ');
                if (st >= 0) return st;
                (void)old;
            }
        }
    }
    return f(ph, oa, ci, msg, pool);
}
