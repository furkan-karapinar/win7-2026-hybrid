/*
 * lui7.exe (staged as System32\LogonUI.exe) - N18 Faz C.12: Win7 LogonUI under the 19041 winlogon. Claude, 2026-12-02.
 *
 * Contract (REA + PDB symbols, reports\faz3-w10k-boot.md C.12):
 *   - winlogon -> LogonUI is one-way RPC. LogonUI is the server, on a dynamic ncalrpc endpoint registered in the
 *     endpoint mapper with object UUID "3BDB59A0-D736-4D44-9074-C1EE%08X" (session id). Same scheme in both builds.
 *   - Win7 : interface 24019106-a203-4642-b88d-82dae9158929, 16 Wluir* procs (authui!WluipStartServer).
 *     19041: interface f3f09ffd-fbcf-4291-944d-70ad6e0e73bb, 29 Wluir* procs (LogonController!WluipStartServer),
 *     plus "ready" = RtlPublishWnfStateData(state0 | state1 << 32, DWORD 2) (/state0: /state1: on the command line).
 *   - Win7 LogonUI.exe only does CoCreateInstance(7986d495-.., authui) -> vtbl[3](flags, testpid).
 *
 * This host runs the Win7 authui (System32\authu7.dll, side-by-side copy) like the Win7 LogonUI.exe, then serves
 * the 19041 interface with the 19041 LogonController.dll's own NDR stubs/format strings (no hand-written IDL) but
 * its own manager routines, which forward each call to the Win7 authui server with NdrClientCall2 over the Win7
 * authui's own format strings. 19041-only procs get neutral answers. If the Win7 side cannot be loaded the 19041
 * LogonUI (System32\LogonUI10.exe) runs with the original command line instead.
 * Log: OutputDebugString "LUI7:" + C:\Windows\Temp\lui7.txt.
 */
#include <windows.h>
#include <rpc.h>
#include <rpcndr.h>
#include <intrin.h>

#pragma comment(linker, "/MANIFESTDEPENDENCY:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

#pragma function(memset, memcpy)
void *__cdecl memset(void *d, int c, size_t n) { unsigned char *p = d; while (n--) *p++ = (unsigned char)c; return d; }
void *__cdecl memcpy(void *d, const void *s, size_t n) { unsigned char *p = d; const unsigned char *q = s; while (n--) *p++ = *q++; return d; }

typedef ULONG_PTR UP;
static HANDLE g_log = INVALID_HANDLE_VALUE;
static void lg(const char *f, UP a, UP b, UP c, UP e)
{
    char m[400]; DWORD w; int n;
    lstrcpyA(m, "LUI7: ");
    n = wsprintfA(m + 6, f, a, b, c, e) + 6;
    if (n < 398) { m[n++] = '\n'; m[n] = 0; }
    OutputDebugStringA(m);
    if (g_log != INVALID_HANDLE_VALUE) WriteFile(g_log, m, n, &w, NULL);
}

/* ---------------------------------------------------------------- RPC memory (both stub descs share it) */
void __RPC_FAR *__RPC_USER x_alloc(size_t n) { return HeapAlloc(GetProcessHeap(), 0, n ? n : 1); }
void __RPC_USER x_free(void __RPC_FAR *p) { if (p) HeapFree(GetProcessHeap(), 0, p); }

static const GUID IF7  = {0x24019106, 0xa203, 0x4642, {0xb8, 0x8d, 0x82, 0xda, 0xe9, 0x15, 0x89, 0x29}};
static const GUID IF10 = {0xf3f09ffd, 0xfbcf, 0x4291, {0x94, 0x4d, 0x70, 0xad, 0x6e, 0x0e, 0x73, 0xbb}};
static const GUID CLSID_W7LogonUI = {0x7986d495, 0xce42, 0x4926, {0x8a, 0xfc, 0x26, 0xdf, 0xa2, 0x99, 0xca, 0xdb}};
static const GUID IID_W7LogonUI   = {0x5319868c, 0x9f13, 0x41bd, {0xb6, 0xd9, 0x10, 0x5d, 0xac, 0xfd, 0xf2, 0x44}};

static BOOL same(const void *a, const void *b, int n) { const BYTE *p = a, *q = b; while (n--) if (*p++ != *q++) return FALSE; return TRUE; }

/* find the RPC_SERVER_INTERFACE (Length 0x60 + InterfaceId, with interpreter info) inside a loaded image */
static RPC_SERVER_INTERFACE *find_if(HMODULE m, const GUID *id)
{
    BYTE *b = (BYTE *)m;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    DWORD sz = nt->OptionalHeader.SizeOfImage, i;
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    WORD k;
    for (k = 0; k < nt->FileHeader.NumberOfSections; k++, sh++) {
        if (sh->Characteristics & IMAGE_SCN_MEM_EXECUTE) continue;   /* data sections only */
        for (i = sh->VirtualAddress; i + sizeof(RPC_SERVER_INTERFACE) <= sh->VirtualAddress + sh->Misc.VirtualSize && i < sz; i += 8) {
            RPC_SERVER_INTERFACE *s = (RPC_SERVER_INTERFACE *)(b + i);
            if (s->Length == sizeof(RPC_SERVER_INTERFACE) && same(&s->InterfaceId.SyntaxGUID, id, 16) && s->InterpreterInfo)
                return s;
        }
    }
    return NULL;
}

/* ---------------------------------------------------------------- client side: Win7 authui 24019106 */
static RPC_CLIENT_INTERFACE g_cif;
static MIDL_STUB_DESC g_cdesc;
static PFORMAT_STRING g_cproc;
static const unsigned short *g_coff;
static RPC_BINDING_HANDLE g_b7;
static INT_PTR *g_ctx;        /* the Win7 per-request context (io ref*unique*int3264); 19041 dropped it */
static WCHAR g_obj[40];

#define C7(n, ...) NdrClientCall2(&g_cdesc, g_cproc + g_coff[n], g_b7, __VA_ARGS__).Simple
#define C7_0(n)    NdrClientCall2(&g_cdesc, g_cproc + g_coff[n], g_b7).Simple

static BOOL client_init(HMODULE a7)
{
    RPC_SERVER_INTERFACE *s = find_if(a7, &IF7);
    MIDL_SERVER_INFO *si;
    if (!s) { lg("Win7 interface 24019106 not found in authu7%c%c%c%c", ' ', ' ', ' ', ' '); return FALSE; }
    si = (MIDL_SERVER_INFO *)s->InterpreterInfo;
    memcpy(&g_cif, s, sizeof(g_cif));
    g_cif.DispatchTable = NULL; g_cif.InterpreterInfo = NULL; g_cif.Flags = 0;
    memcpy(&g_cdesc, si->pStubDesc, sizeof(g_cdesc));
    g_cdesc.RpcInterfaceInformation = &g_cif;
    g_cdesc.pfnAllocate = x_alloc; g_cdesc.pfnFree = x_free;
    g_cproc = si->ProcString; g_coff = si->FmtStringOffset;
    lg("Win7 if at %p, procs %p", (UP)s, (UP)g_cproc, 0, 0);
    return TRUE;
}

static RPC_STATUS client_bind(void)
{
    RPC_WSTR sb = NULL; RPC_STATUS st;
    RPC_SECURITY_QOS q = {RPC_C_SECURITY_QOS_VERSION, RPC_C_QOS_CAPABILITIES_DEFAULT, RPC_C_QOS_IDENTITY_STATIC, RPC_C_IMP_LEVEL_IDENTIFY};
    st = RpcStringBindingComposeW((RPC_WSTR)g_obj, (RPC_WSTR)L"ncalrpc", NULL, NULL, NULL, &sb);
    if (!st) st = RpcBindingFromStringBindingW(sb, &g_b7);
    if (sb) RpcStringFreeW(&sb);
    if (!st) st = RpcEpResolveBinding(g_b7, &g_cif);
    if (!st) st = RpcBindingSetAuthInfoExW(g_b7, NULL, RPC_C_AUTHN_LEVEL_PKT_PRIVACY, RPC_C_AUTHN_WINNT, NULL, 0, &q);
    if (st && g_b7) { RpcBindingFree(&g_b7); g_b7 = NULL; }
    return st;
}

/* ---------------------------------------------------------------- server side: 19041 f3f09ffd */
static RPC_SERVER_INTERFACE g_sif;
static MIDL_SERVER_INFO g_sinfo;
static MIDL_STUB_DESC g_sdesc;
static LONG volatile g_calls;

static const char *const g_nm[29] = {
    "Abort", "SecureDisplayLocked", "DisplayLocked", "WaitForLockScreenDismiss", "DisplayMessage",
    "DisplayRequestCredentialsError", "DisplaySequentialLogonPrompt", "DisplaySecurityOptions", "DisplayStatus",
    "DisplayStatusOnCredentialPage", "DisplayTSDisconnectOptions", "DisplayWelcome", "NotifyIsReadyForDesktopSwitch",
    "PromptForCredentials", "ReleaseContext", "ClearUIState", "ReportResult", "RequestCredentials",
    "DisplayTSDisconnectUI", "DisplayTSReconnectUI", "NotifyUserIsLoggedOn", "FinishOperation", "InformLogonUI",
    "DelayLocked", "SecureDelayLocked", "GetShutdownResolverInfo", "SignalShutdown", "PrepareWebDialog",
    "WaitForWebDialogComplete"};

static void in_(int p, UP a, UP b, UP c) { InterlockedIncrement(&g_calls); lg("-> %s(%p, %p, %p)", (UP)g_nm[p], a, b, c); }
static long out_(int p, UP r) { lg("<- %s = %p%c%c", (UP)g_nm[p], r, ' ', ' '); return (long)r; }

/* Manager routines: same parameter order as the 19041 server stub passes them (binding handle first). Every
 * argument slot is pointer-sized on x64; 2/4-byte values are read with the size the format string gives, so
 * UP is used throughout and only the forwarded arguments are touched. */
static long __stdcall s0_Abort(handle_t h) { (void)h; in_(0, 0, 0, 0); return out_(0, C7_0(0)); }
static long __stdcall s1_SecureDisplayLocked(handle_t h, UP s1, UP s2, UP u1, UP u2, UP e)
{ (void)h; (void)u2; (void)e; in_(1, s1, s2, u1); return out_(1, C7(1, s1, s2, u1)); }
static long __stdcall s2_DisplayLocked(handle_t h, UP s1, UP s2, UP s3, UP u1, UP u2, UP e)
{ (void)h; (void)s3; (void)u2; (void)e; in_(2, s1, s2, u1); return out_(2, C7(1, s1, s2, u1)); }
static long __stdcall s3_WaitForLockScreenDismiss(handle_t h, long *o) { (void)h; in_(3, 0, 0, 0); if (o) *o = 0; return out_(3, 0); }
static long __stdcall s4_DisplayMessage(handle_t h, UP u, UP s, UP l, UP o)
{ (void)h; in_(4, u, s, l); return out_(4, C7(2, u, s, l, o)); }
static long __stdcall s5_DisplayRequestCredentialsError(handle_t h, UP a, UP b, UP u, UP s, UP l, UP o)
{ (void)h; in_(5, a, b, l); return out_(5, C7(3, a, b, u, s, l, o)); }
static long __stdcall s6_DisplaySequentialLogonPrompt(handle_t h, UP s, UP l, long *o)
{ (void)h; in_(6, s, l, 0); if (o) *o = 0; return out_(6, 0); }
static long __stdcall s7_DisplaySecurityOptions(handle_t h, UP st, UP o)
{
    long r;
    (void)h;
    in_(7, st ? ((DWORD *)st)[0] : 0, st ? ((DWORD *)st)[1] : 0, st ? ((DWORD *)st)[2] : 0);   /* the 12-byte options */
    r = out_(7, C7(4, st, o));
    lg("   DisplaySecurityOptions action out = %p", o ? (UP)*(long *)o : (UP)-1, 0, 0, 0);
    return r;
}
/* N18 Faz C.13: status text ("Welcome", "Locking", ...) is formatted by the 19041 winlogon from its own MUI. Only the
 * en-US one is staged (a 19041 tr-TR MUI does not exist here), so the Win7 LogonUI showed English. The string IDs of
 * the two winlogon builds match (1001-1011, 1100-1103), so: find the text in the 19041 en-US table and load the same
 * ID from the Win7 winlogon MUI of the UI language (System32\<lang>\winlogon.exe.mui, still the Win7 one). Exact
 * whole-string matches only; anything else (formatted %s texts) passes through unchanged. */
static HMODULE g_wl10, g_wl7;
static int g_trInit;
static const WORD g_trMap[][2] = {
    {1001, 1001}, {1002, 1002}, {1003, 1003}, {1004, 1004}, {1005, 1005}, {1006, 1006}, {1007, 1007}, {1008, 1008},
    {1009, 1009}, {1010, 1010}, {1011, 1011}, {1012, 1008}, {1013, 1008}, {1100, 1100}, {1101, 1101}, {1102, 1102},
    {1103, 1103}, {1204, 1100}, {1205, 1100}};

static void tr_init(void)
{
    WCHAR sys[MAX_PATH], p[MAX_PATH + 40], loc[LOCALE_NAME_MAX_LENGTH];
    g_trInit = 1;
    if (!GetSystemDirectoryW(sys, MAX_PATH)) return;
    if (!LCIDToLocaleName(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), loc, LOCALE_NAME_MAX_LENGTH, 0)) return;
    if (!lstrcmpiW(loc, L"en-US")) { lg("status text: UI language en-US, no translation%c%c%c%c", ' ', ' ', ' ', ' '); return; }
    wsprintfW(p, L"%s\\en-US\\winlogon.exe.mui", sys);
    g_wl10 = LoadLibraryExW(p, NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    wsprintfW(p, L"%s\\%s\\winlogon.exe.mui", sys, loc);
    g_wl7 = LoadLibraryExW(p, NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    lg("status text: en-US mui %p, %S mui %p (err %u)", (UP)g_wl10, (UP)loc, (UP)g_wl7, GetLastError());
}

static const WCHAR *tr_text(const WCHAR *s, WCHAR *buf, int cch)
{
    WCHAR en[256];
    int i;
    if (!g_trInit) tr_init();
    if (!s || !g_wl10 || !g_wl7) return s;
    for (i = 0; i < (int)(sizeof(g_trMap) / sizeof(g_trMap[0])); i++)
        if (LoadStringW(g_wl10, g_trMap[i][0], en, 256) > 0 && !lstrcmpW(en, s) &&
            LoadStringW(g_wl7, g_trMap[i][1], buf, cch) > 0) {
            lg("status text %u -> %u (translated)", g_trMap[i][0], g_trMap[i][1], 0, 0);
            return buf;
        }
    lg("status text '%S' passed through%c%c%c", (UP)s, ' ', ' ', ' ');
    return s;
}

static long __stdcall s8_DisplayStatus(handle_t h, UP s, UP e)
{
    WCHAR b[256];
    (void)h; in_(8, s, e, 0);
    return out_(8, C7(5, (UP)tr_text((const WCHAR *)s, b, 256), e));
}
static long __stdcall s9_DisplayStatusOnCredentialPage(handle_t h, UP e1, UP e2, UP u, UP s, UP e3)
{ (void)h; (void)u; (void)e3; in_(9, e1, e2, s); return out_(9, 0); }
static long __stdcall s10_DisplayTSDisconnectOptions(handle_t h, UP a, UP arr, UP b, UP o1, UP o2)
{ (void)h; in_(10, a, b, 0); return out_(10, C7(6, a, arr, b, o1, o2)); }
static long __stdcall s11_DisplayWelcome(handle_t h, UP e, UP u, UP o)
{ (void)h; (void)u; in_(11, e, u, 0); return out_(11, C7(7, (UP)0, o)); }   /* Win7 winlogon always passes 0 */
static long __stdcall s12_NotifyIsReadyForDesktopSwitch(handle_t h) { (void)h; in_(12, 0, 0, 0); return out_(12, C7_0(8)); }
static long __stdcall s13_PromptForCredentials(handle_t h) { (void)h; in_(13, 0, 0, 0); return out_(13, ERROR_NOT_SUPPORTED); }
static long __stdcall s14_ReleaseContext(handle_t h) { (void)h; in_(14, (UP)g_ctx, 0, 0); return out_(14, C7(10, &g_ctx)); }
static long __stdcall s15_ClearUIState(handle_t h) { (void)h; in_(15, 0, 0, 0); return out_(15, 0); }
static long __stdcall s16_ReportResult(handle_t h, UP e, UP l1, UP l2, UP u1, UP u2, UP u3, UP pu, UP pe)
{
    (void)h; (void)u2; (void)u3; in_(16, e, l1, l2);
    return out_(16, C7(11, &g_ctx, e, l1, l2, u1 ? u1 : (UP)L"", pu, pe));
}
static long __stdcall s17_RequestCredentials(handle_t h, UP e, UP e16, UP ub, UP us, UP ob, UP iol, WCHAR **o1, WCHAR **o2)
{
    (void)h; (void)us; in_(17, e, e16, ub);
    if (o1) *o1 = NULL;
    if (o2) *o2 = NULL;
    return out_(17, C7(12, &g_ctx, e, e16, ub, ob, iol));
}
static long __stdcall s18_DisplayTSDisconnectUI(handle_t h, UP a, UP arr, UP b, UP o1, UP o2)
{ (void)h; in_(18, a, b, 0); return out_(18, C7(13, a, arr, b, o1, o2)); }
static long __stdcall s19_DisplayTSReconnectUI(handle_t h, UP a, UP arr, UP o)
{ (void)h; in_(19, a, 0, 0); return out_(19, C7(14, a, arr, o)); }
static void __stdcall s20_NotifyUserIsLoggedOn(handle_t h, UP sh) { (void)h; in_(20, sh, 0, 0); C7(15, sh); }
static long __stdcall s21_FinishOperation(handle_t h, UP e, UP l) { (void)h; in_(21, e, l, 0); return out_(21, 0); }
static long __stdcall s22_InformLogonUI(handle_t h, UP a, UP b, UP c) { (void)h; in_(22, a, b, c); return out_(22, 0); }
static long __stdcall s23_DelayLocked(handle_t h, UP e, UP s, UP t, UP u) { (void)h; (void)u; in_(23, e, s, t); return out_(23, 0); }
static long __stdcall s24_SecureDelayLocked(handle_t h, UP e, UP t, UP u) { (void)h; (void)u; in_(24, e, t, 0); return out_(24, 0); }
static long __stdcall s25_GetShutdownResolverInfo(handle_t h, long *a, long *b, long *c)
{ (void)h; in_(25, 0, 0, 0); if (a) *a = 0; if (b) *b = 0; if (c) *c = 0; return out_(25, 0); }
static long __stdcall s26_SignalShutdown(handle_t h) { (void)h; in_(26, 0, 0, 0); return out_(26, 0); }
static long __stdcall s27_PrepareWebDialog(handle_t h, UP s) { (void)h; in_(27, s, 0, 0); return out_(27, ERROR_NOT_SUPPORTED); }
static long __stdcall s28_WaitForWebDialogComplete(handle_t h) { (void)h; in_(28, 0, 0, 0); return out_(28, ERROR_NOT_SUPPORTED); }

static const SERVER_ROUTINE g_routines[29] = {
    (SERVER_ROUTINE)s0_Abort, (SERVER_ROUTINE)s1_SecureDisplayLocked, (SERVER_ROUTINE)s2_DisplayLocked,
    (SERVER_ROUTINE)s3_WaitForLockScreenDismiss, (SERVER_ROUTINE)s4_DisplayMessage,
    (SERVER_ROUTINE)s5_DisplayRequestCredentialsError, (SERVER_ROUTINE)s6_DisplaySequentialLogonPrompt,
    (SERVER_ROUTINE)s7_DisplaySecurityOptions, (SERVER_ROUTINE)s8_DisplayStatus,
    (SERVER_ROUTINE)s9_DisplayStatusOnCredentialPage, (SERVER_ROUTINE)s10_DisplayTSDisconnectOptions,
    (SERVER_ROUTINE)s11_DisplayWelcome, (SERVER_ROUTINE)s12_NotifyIsReadyForDesktopSwitch,
    (SERVER_ROUTINE)s13_PromptForCredentials, (SERVER_ROUTINE)s14_ReleaseContext, (SERVER_ROUTINE)s15_ClearUIState,
    (SERVER_ROUTINE)s16_ReportResult, (SERVER_ROUTINE)s17_RequestCredentials, (SERVER_ROUTINE)s18_DisplayTSDisconnectUI,
    (SERVER_ROUTINE)s19_DisplayTSReconnectUI, (SERVER_ROUTINE)s20_NotifyUserIsLoggedOn,
    (SERVER_ROUTINE)s21_FinishOperation, (SERVER_ROUTINE)s22_InformLogonUI, (SERVER_ROUTINE)s23_DelayLocked,
    (SERVER_ROUTINE)s24_SecureDelayLocked, (SERVER_ROUTINE)s25_GetShutdownResolverInfo,
    (SERVER_ROUTINE)s26_SignalShutdown, (SERVER_ROUTINE)s27_PrepareWebDialog,
    (SERVER_ROUTINE)s28_WaitForWebDialogComplete};

/* only winlogon (our parent) or the /testclientprocessid client may call */
static DWORD g_parent, g_testpid;
static RPC_STATUS RPC_ENTRY sec_cb(RPC_IF_HANDLE ifh, void *ctx)
{
    ULONG pid = 0; RPC_STATUS st;
    (void)ifh;
    st = I_RpcBindingInqLocalClientPID(ctx, &pid);
    if (st || !pid || (pid != g_parent && pid != g_testpid)) {
        lg("RPC call from pid %u rejected (st %u, parent %u)", pid, st, g_parent, 0);
        return ERROR_ACCESS_DENIED;
    }
    return RPC_S_OK;
}

static BOOL server_init(HMODULE lc)
{
    RPC_SERVER_INTERFACE *s = find_if(lc, &IF10);
    MIDL_SERVER_INFO *si;
    if (!s) { lg("19041 interface f3f09ffd not found in LogonController%c%c%c%c", ' ', ' ', ' ', ' '); return FALSE; }
    si = (MIDL_SERVER_INFO *)s->InterpreterInfo;
    if (s->DispatchTable->DispatchTableCount != 29) { lg("f3f09ffd has %u procs, expected 29", s->DispatchTable->DispatchTableCount, 0, 0, 0); return FALSE; }
    memcpy(&g_sif, s, sizeof(g_sif));
    memcpy(&g_sinfo, si, sizeof(g_sinfo));
    memcpy(&g_sdesc, si->pStubDesc, sizeof(g_sdesc));
    g_sdesc.RpcInterfaceInformation = &g_sif;
    g_sdesc.pfnAllocate = x_alloc; g_sdesc.pfnFree = x_free;
    g_sinfo.pStubDesc = &g_sdesc;
    g_sinfo.DispatchTable = g_routines;
    g_sif.InterpreterInfo = &g_sinfo;
    g_sif.DefaultManagerEpv = NULL;
    lg("19041 if at %p (syntaxes %u)", (UP)s, g_sinfo.nCount, 0, 0);
    return TRUE;
}

/* ---------------------------------------------------------------- startup */
typedef LONG (NTAPI *PFN_PUBWNF)(ULONGLONG, const void *, const void *, ULONG, const void *);
typedef LONG (NTAPI *PFN_QIP)(HANDLE, ULONG, void *, ULONG, ULONG *);
static DWORD g_flags, g_state0, g_state1;
/* Win7 winlogon <-> LogonUI handshake (authui WluipStartServer): stdin = "ready" event, set by authui once its RPC
 * server listens; stdout = "exit" event, set by winlogon to end LogonUI (authui RegisterWaitForSingleObject on it). */
static HANDLE g_ready7, g_exit7;

static DWORD hexarg(LPCWSTR cl, LPCWSTR key)
{
    int kl = lstrlenW(key); DWORD v = 0;
    for (; *cl; cl++) {
        if (CompareStringW(LOCALE_INVARIANT, NORM_IGNORECASE, cl, kl, key, kl) == CSTR_EQUAL) {
            cl += kl;
            if (cl[0] == '0' && (cl[1] | 0x20) == 'x') cl += 2;
            for (;; cl++) {
                WCHAR c = *cl;
                if (c >= '0' && c <= '9') v = v * 16 + (c - '0');
                else if ((c | 0x20) >= 'a' && (c | 0x20) <= 'f') v = v * 16 + ((c | 0x20) - 'a' + 10);
                else break;
            }
            return v;
        }
    }
    return 0;
}

static DWORD WINAPI bridge_thread(void *p)
{
    RPC_STATUS st = 1;
    RPC_BINDING_VECTOR *bv = NULL;
    UUID obj; UUID_VECTOR uv;
    DWORD t0 = GetTickCount(), two = 2;
    (void)p;
    lg("wait Win7 ready event -> %u", WaitForSingleObject(g_ready7, 60000), 0, 0, 0);
    while (GetTickCount() - t0 < 60000) {   /* the Win7 authui registers its server inside Run() */
        if (!(st = client_bind())) break;
        Sleep(100);
    }
    lg("Win7 authui server bind -> %u after %u ms", st, GetTickCount() - t0, 0, 0);
    if (st) return 1;
    UuidFromStringW((RPC_WSTR)g_obj, &obj);
    uv.Count = 1; uv.Uuid[0] = &obj;
    st = RpcServerUseProtseqW((RPC_WSTR)L"ncalrpc", RPC_C_PROTSEQ_MAX_REQS_DEFAULT, NULL);
    lg("UseProtseq -> %u", st, 0, 0, 0);
    st = RpcServerRegisterIfEx(&g_sif, NULL, NULL, RPC_IF_AUTOLISTEN | RPC_IF_ALLOW_LOCAL_ONLY, RPC_C_LISTEN_MAX_CALLS_DEFAULT, sec_cb);
    lg("RegisterIfEx(f3f09ffd) -> %u", st, 0, 0, 0);
    if (!st) st = RpcServerInqBindings(&bv);
    if (!st) { st = RpcEpRegisterW(&g_sif, bv, &uv, (RPC_WSTR)L""); RpcBindingVectorFree(&bv); }
    lg("EpRegister(f3f09ffd, %S) -> %u", (UP)g_obj, st, 0, 0);
    if (!st && (g_state0 || g_state1)) {
        PFN_PUBWNF pub = (PFN_PUBWNF)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlPublishWnfStateData");
        LONG ns = pub ? pub(((ULONGLONG)g_state1 << 32) | g_state0, NULL, &two, 4, NULL) : -1;
        lg("WNF ready %08x%08x -> %08x", g_state1, g_state0, (UP)(ULONG)ns, 0);
    }
    return 0;
}

/* diagnostics: which windows does the Win7 authui create, on which desktop, and which desktop has input */
static DWORD g_mainTid;
static BOOL CALLBACK enum_w(HWND h, LPARAM l)
{
    DWORD pid = 0; WCHAR cls[64]; RECT r;
    GetWindowThreadProcessId(h, &pid);
    if (pid != GetCurrentProcessId()) {
        if (IsWindowVisible(h)) {
            GetClassNameW(h, cls, 64); GetWindowRect(h, &r);
            lg("  other wnd %p pid %u %S rect %u", (UP)h, pid, (UP)cls, (UP)((r.right - r.left) << 16 | (r.bottom - r.top)));
        }
        return TRUE;
    }
    GetClassNameW(h, cls, 64); GetWindowRect(h, &r);
    lg("  wnd %p %S vis %u rect %u", (UP)h, (UP)cls, IsWindowVisible(h), (UP)((r.right - r.left) << 16 | (r.bottom - r.top)));
    if (IsWindowVisible(h) && r.right - r.left > 200) {
        BYTE a = 0; DWORD fl = 0, ck = 0, nb[2] = {0, 0}; int k, w = r.right - r.left, ht = r.bottom - r.top;
        HDC sdc = GetDC(NULL), mdc = CreateCompatibleDC(sdc);
        HBITMAP bm = CreateCompatibleBitmap(sdc, w, ht), ob = (HBITMAP)SelectObject(mdc, bm);
        GetLayeredWindowAttributes(h, &ck, &a, &fl);
        for (k = 0; k < 2; k++) {
            int x, y;
            if (k == 0) PrintWindow(h, mdc, 0); else BitBlt(mdc, 0, 0, w, ht, sdc, r.left, r.top, SRCCOPY);
            for (y = 0; y < ht; y += 16) for (x = 0; x < w; x += 16) if (GetPixel(mdc, x, y) & 0xffffff) nb[k]++;
        }
        lg("    exstyle %08x style %08x layered a %u fl %u", (UP)(ULONG)GetWindowLongW(h, GWL_EXSTYLE), (UP)(ULONG)GetWindowLongW(h, GWL_STYLE), a, fl);
        lg("    non-black samples: PrintWindow %u, screen %u (of %u)", nb[0], nb[1], (UP)((w / 16 + 1) * (ht / 16 + 1)), 0);
        if (nb[1] == 0 && nb[0] > 0) {   /* drawn but not on screen: force a repaint and sample again */
            int x, y; DWORD n2 = 0;
            RedrawWindow(h, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
            Sleep(1500);
            BitBlt(mdc, 0, 0, w, ht, sdc, r.left, r.top, SRCCOPY);
            for (y = 0; y < ht; y += 16) for (x = 0; x < w; x += 16) if (GetPixel(mdc, x, y) & 0xffffff) n2++;
            lg("    after RedrawWindow: screen %u", n2, 0, 0, 0);
            {   /* direct GDI vs uxtheme buffered paint, straight to the frame window DC */
                typedef HANDLE (WINAPI *PBBP)(HDC, const RECT *, int, void *, HDC *);
                typedef HRESULT (WINAPI *PEBP)(HANDLE, BOOL);
                typedef HRESULT (WINAPI *PBPI)(void);
                HMODULE ux = LoadLibraryW(L"uxtheme.dll");
                PBBP bbp = (PBBP)GetProcAddress(ux, "BeginBufferedPaint"); PEBP ebp = (PEBP)GetProcAddress(ux, "EndBufferedPaint");
                PBPI bpi = (PBPI)GetProcAddress(ux, "BufferedPaintInit");
                HDC wdc = GetDC(h); RECT a1 = {0, 0, 128, 128}, a2 = {200, 0, 328, 128}; HDC bdc = NULL; HANDLE bp; COLORREF c1, c2;
                HBRUSH g = CreateSolidBrush(RGB(0, 200, 0)), rd = CreateSolidBrush(RGB(200, 0, 0));
                FillRect(wdc, &a1, g); GdiFlush();
                if (bpi) bpi();
                bp = bbp ? bbp(wdc, &a2, 0, NULL, &bdc) : NULL;
                if (bp) { FillRect(bdc, &a2, rd); ebp(bp, TRUE); }
                GdiFlush(); ReleaseDC(h, wdc); Sleep(500);
                c1 = GetPixel(sdc, r.left + 64, r.top + 64); c2 = GetPixel(sdc, r.left + 264, r.top + 64);
                lg("    direct GDI pixel %06x, buffered paint (%p) pixel %06x", c1, (UP)bp, c2, 0);
                DeleteObject(g); DeleteObject(rd); }
            {   static WORD ramp[3][256]; HDC wdc = GetWindowDC(h); int q;
                BOOL g1 = GetDeviceGammaRamp(wdc, ramp);
                lg("    gamma ramp get %u: r[0]=%u r[128]=%u r[255]=%u", g1, ramp[0][0], ramp[0][128], ramp[0][255]);
                for (q = 0; q < 256; q++) ramp[0][q] = ramp[1][q] = ramp[2][q] = (WORD)(q * 257);
                lg("    identity gamma set -> %u", SetDeviceGammaRamp(wdc, ramp), 0, 0, 0);
                ReleaseDC(h, wdc); Sleep(1000); n2 = 0;
                BitBlt(mdc, 0, 0, w, ht, sdc, r.left, r.top, SRCCOPY);
                for (y = 0; y < ht; y += 16) for (x = 0; x < w; x += 16) if (GetPixel(mdc, x, y) & 0xffffff) n2++;
                lg("    after gamma reset: screen %u", n2, 0, 0, 0); }
        }
        SelectObject(mdc, ob); DeleteObject(bm); DeleteDC(mdc); ReleaseDC(NULL, sdc);
    }
    (void)l; return TRUE;
}
static DWORD WINAPI diag_thread(void *p)
{
    int i; (void)p;
    for (i = 0; i < 6; i++) {
        WCHAR dn[64] = L"?", inn[64] = L"?"; DWORD n;
        HDESK d = GetThreadDesktop(g_mainTid), in = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
        Sleep(i ? 15000 : 8000);
        GetUserObjectInformationW(d, UOI_NAME, dn, sizeof(dn), &n);
        if (in) { GetUserObjectInformationW(in, UOI_NAME, inn, sizeof(inn), &n); CloseDesktop(in); }
        lg("diag: thread desktop %S, input desktop %S (err %u)", (UP)dn, (UP)inn, in ? 0 : GetLastError(), 0);
        EnumDesktopWindows(d, enum_w, 0);
        { POINT pt = {512, 384}; HWND hw = WindowFromPoint(pt); DWORD pp = 0; WCHAR c2[64] = L"";
          GetWindowThreadProcessId(hw, &pp); GetClassNameW(hw, c2, 64);
          lg("  at center: %p pid %u %S, foreground %p", (UP)hw, pp, (UP)c2, (UP)GetForegroundWindow()); }
    }
    return 0;
}

static void run_logonui10(LPWSTR cl)
{
    WCHAR cmd[1024]; STARTUPINFOW si = {sizeof(si)}; PROCESS_INFORMATION pi; DWORD ec = 1;
    LPWSTR args = cl;
    if (*args == '"') { args++; while (*args && *args != '"') args++; if (*args) args++; }
    else while (*args && *args != ' ') args++;
    GetSystemDirectoryW(cmd, MAX_PATH);
    lstrcatW(cmd, L"\\LogonUI10.exe");
    if (lstrlenW(cmd) + lstrlenW(args) < 1020) lstrcatW(cmd, args);
    lg("fallback: %S", (UP)cmd, 0, 0, 0);
    if (CreateProcessW(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, INFINITE);
        GetExitCodeProcess(pi.hProcess, &ec);
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
    ExitProcess(ec);
}

/* N18 Faz C.14 diagnostics: the default logon background (imageres.dll "Image" resource -> SHLWAPI #628 stream ->
 * GdipCreateBitmapFromStream) never shows. Log each link from inside the Win7 authui via its own import table
 * (normal + delay imports; only authu7's IAT in this process is redirected). */
typedef HMODULE (WINAPI *PFN_LLEX)(LPCWSTR, HANDLE, DWORD);
typedef HRESULT (WINAPI *PFN_SCS)(HMODULE, LPCWSTR, LPCWSTR, void **);
typedef int (WINAPI *PFN_GCB)(void *, void **);
static PFN_LLEX r_llex; static PFN_SCS r_scs; static PFN_GCB r_gcb;
static UP g_a7;
static HMODULE WINAPI h_llex(LPCWSTR n, HANDLE f, DWORD fl)
{
    HMODULE m = r_llex(n, f, fl);
    lg("bg: LoadLibraryExW(%S, %x) -> %p from rva %x", (UP)n, fl, (UP)m, (UP)_ReturnAddress() - g_a7);
    return m;
}
static int WINAPI h_gsm(int i)
{
    UP rva = (UP)_ReturnAddress() - g_a7;
    if (rva >= 0xe160 && rva < 0xe480) lg("bg: GetSystemMetrics(%d) from background picker rva %x", i, rva, 0, 0);
    return GetSystemMetrics(i);
}
static HRESULT WINAPI h_scs(HMODULE m, LPCWSTR n, LPCWSTR t, void **s)
{
    HRESULT hr = r_scs(m, n, t, s);
    lg("bg: SHCreateStreamOnModuleResourceW(%p, %p, %S) -> %08x", (UP)m, (UP)n, (UP)(IS_INTRESOURCE(t) ? L"#" : t), (UP)(ULONG)hr);
    return hr;
}
static int WINAPI h_gcb(void *s, void **b)
{
    int st = r_gcb(s, b);
    lg("bg: GdipCreateBitmapFromStream(%p) -> %d bmp %p", (UP)s, st, (UP)(b ? *b : 0), 0);
    return st;
}
static int iat_patch(BYTE *b, IMAGE_THUNK_DATA *nt, IMAGE_THUNK_DATA *it, const char *name, WORD ord, void *fn)
{
    int n = 0;
    for (; nt->u1.AddressOfData; nt++, it++) {
        BOOL hit;
        if (IMAGE_SNAP_BY_ORDINAL(nt->u1.Ordinal)) hit = ord && IMAGE_ORDINAL(nt->u1.Ordinal) == ord;
        else hit = name && !lstrcmpA((char *)((IMAGE_IMPORT_BY_NAME *)(b + nt->u1.AddressOfData))->Name, name);
        if (hit) { DWORD op; VirtualProtect(&it->u1.Function, 8, PAGE_READWRITE, &op); it->u1.Function = (ULONG_PTR)fn; VirtualProtect(&it->u1.Function, 8, op, &op); n++; }
    }
    return n;
}
static void iat_hook(HMODULE m, const char *dll, const char *name, WORD ord, void *fn)
{
    BYTE *b = (BYTE *)m;
    IMAGE_NT_HEADERS *nh = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    IMAGE_DATA_DIRECTORY *dd = nh->OptionalHeader.DataDirectory;
    int n = 0;
    if (dd[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress) {
        IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(b + dd[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
        for (; d->Name; d++)
            if (!dll || !lstrcmpiA((char *)(b + d->Name), dll))
                n += iat_patch(b, (IMAGE_THUNK_DATA *)(b + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk)),
                               (IMAGE_THUNK_DATA *)(b + d->FirstThunk), name, ord, fn);
    }
    if (dd[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT].VirtualAddress) {
        IMAGE_DELAYLOAD_DESCRIPTOR *d = (IMAGE_DELAYLOAD_DESCRIPTOR *)(b + dd[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT].VirtualAddress);
        for (; d->DllNameRVA; d++)
            if (!dll || !lstrcmpiA((char *)(b + d->DllNameRVA), dll))
                n += iat_patch(b, (IMAGE_THUNK_DATA *)(b + d->ImportNameTableRVA), (IMAGE_THUNK_DATA *)(b + d->ImportAddressTableRVA), name, ord, fn);
    }
    lg("bg hook %s!%s #%u -> %u slots", (UP)(dll ? dll : "*"), (UP)(name ? name : "-"), ord, n);
}
static void bg_hooks(HMODULE a7)
{
    HMODULE sh = LoadLibraryW(L"shlwapi.dll"), gp = LoadLibraryW(L"gdiplus.dll");
    r_llex = (PFN_LLEX)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryExW");
    r_scs = sh ? (PFN_SCS)GetProcAddress(sh, (LPCSTR)628) : NULL;
    r_gcb = gp ? (PFN_GCB)GetProcAddress(gp, "GdipCreateBitmapFromStream") : NULL;
    lg("bg: shlwapi %p #628 %p gdiplus %p Gdip %p", (UP)sh, (UP)r_scs, (UP)gp, (UP)r_gcb);
    g_a7 = (UP)a7;
    if (r_llex) iat_hook(a7, NULL, "LoadLibraryExW", 0, (void *)h_llex);
    iat_hook(a7, NULL, "GetSystemMetrics", 0, (void *)h_gsm);
    if (r_scs) iat_hook(a7, "SHLWAPI.dll", NULL, 628, (void *)h_scs);
    if (r_gcb) iat_hook(a7, NULL, "GdipCreateBitmapFromStream", 0, (void *)h_gcb);
}

typedef HRESULT (STDAPICALLTYPE *PFN_DGCO)(REFCLSID, REFIID, void **);

/* N18 Faz C.14: the Win7 authui creates some of its own helper objects through COM (CoCreateInstance), e.g. the
 * logon settings object {4a714c8e-..} whose method 3 picks the default background (imageres.dll "Image" 5031..).
 * In this system HKCR maps those CLSIDs to System32\authui.dll = the 19041 authui, so inside this process the Win7 UI
 * got 19041 objects (or none) and drew no background. Process-local fix: register the Win7 authu7 class objects for
 * every CLSID that the Win7 class map serves and the registry sends to authui.dll (no registry change; the 19041
 * components elsewhere keep their own classes). */
static const GUID g_w7cls[] = {
    {0xb1325ef5, 0xdd4d, 0x4988, {0xa2, 0xb3, 0xc7, 0x76, 0xad, 0x45, 0xd0, 0xd6}},
    {0xf9bcb2f0, 0x7df0, 0x4a39, {0x93, 0x2e, 0xbd, 0xef, 0x29, 0xdf, 0xb1, 0x6b}},
    {0x14ce31dc, 0xabc2, 0x484c, {0xb0, 0x61, 0xcf, 0x34, 0x16, 0xae, 0xd8, 0xff}},
    {0x7f8e7858, 0xc362, 0x4c0a, {0xb8, 0x68, 0x4c, 0xdd, 0x92, 0x9d, 0xa7, 0x15}},
    {0x4a714c8e, 0xe664, 0x4024, {0x9c, 0x74, 0x1a, 0x82, 0xa3, 0xda, 0x84, 0x2a}},
    {0xfbe5c2f7, 0x027e, 0x4033, {0xaf, 0xcd, 0xfa, 0xa0, 0x4a, 0xf9, 0xbe, 0x8d}},
    {0xa0d018ee, 0x1100, 0x4389, {0xab, 0x44, 0x46, 0x4f, 0xaf, 0x00, 0x12, 0x88}},
    {0x8c4fce56, 0xfc9a, 0x4fcb, {0xbd, 0x35, 0x2c, 0xca, 0xbf, 0xd9, 0x38, 0x44}},
    {0x35117bca, 0x71f9, 0x4399, {0x87, 0x09, 0xf3, 0x80, 0xc7, 0xaa, 0xa8, 0xbd}},
    /* {548968f5-..}: authui FUN_81fe30 asks this object (method 7) whether the frame shows the background image;
     * through the 19041 authui the answer was 0, so FUN_81e022 never called the {4a714c8e} picker. */
    {0x548968f5, 0x17f7, 0x4751, {0xa5, 0x81, 0xff, 0x0f, 0x1c, 0x73, 0x29, 0x95}}};

/* N18 Faz C.15: CoRegisterClassObject from the main STA is only visible to that apartment. The language bar
 * (LogonLanguageBarClass, WM_PAINT FUN_8562b0) asks {548968f5} method 7 "show background?" from another apartment, got the
 * 19041 object / failure -> flag 0 -> FillRect with the hard-coded teal brush 0x7a5f1d. Route authu7's own
 * CoCreateInstance for the Win7 class-map CLSIDs straight to authu7's DllGetClassObject, in every apartment. */
static PFN_DGCO g_dgco;
static HRESULT WINAPI h_cci(REFCLSID c, LPUNKNOWN outer, DWORD ctx, REFIID iid, void **pv)
{
    int i; HRESULT hr;
    if (g_dgco && (ctx & CLSCTX_INPROC_SERVER))
        for (i = 0; i < (int)(sizeof(g_w7cls) / sizeof(g_w7cls[0])); i++)
            if (((const ULONGLONG *)c)[0] == ((const ULONGLONG *)&g_w7cls[i])[0] &&
                ((const ULONGLONG *)c)[1] == ((const ULONGLONG *)&g_w7cls[i])[1]) {
                IClassFactory *f = NULL;
                hr = g_dgco(c, &IID_IClassFactory, (void **)&f);
                if (SUCCEEDED(hr)) { hr = f->lpVtbl->CreateInstance(f, outer, iid, pv); f->lpVtbl->Release(f); }
                if (c->Data1 == 0x548968f5)
                    lg("cci: Win7 class %08x -> authu7 direct %08x tid %u rva %x", c->Data1, (UP)(ULONG)hr, GetCurrentThreadId(), (UP)_ReturnAddress() - g_a7);
                if (SUCCEEDED(hr)) return hr;
                break;
            }
    return CoCreateInstance(c, outer, ctx, iid, pv);
}

static void register_w7_classes(PFN_DGCO dgco)
{
    int i;
    g_dgco = dgco;
    iat_hook((HMODULE)g_a7, NULL, "CoCreateInstance", 0, (void *)h_cci);
    for (i = 0; i < (int)(sizeof(g_w7cls) / sizeof(g_w7cls[0])); i++) {
        IUnknown *f = NULL; DWORD cookie = 0; HRESULT hr;
        hr = dgco(&g_w7cls[i], &IID_IClassFactory, (void **)&f);
        if (SUCCEEDED(hr)) { hr = CoRegisterClassObject(&g_w7cls[i], f, CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE, &cookie); f->lpVtbl->Release(f); }
        lg("Win7 class %08x -> authu7 factory registered in-process: %08x", g_w7cls[i].Data1, (UP)(ULONG)hr, 0, 0);
    }
}

void __cdecl lui_main(void)
{
    LPWSTR cl = GetCommandLineW();
    HMODULE a7, lc;
    PFN_DGCO dgco;
    IClassFactory *cf = NULL;
    IUnknown *ui = NULL;
    HRESULT hr;
    DWORD sess = 0;
    struct { LONG_PTR r0; void *peb; ULONG_PTR r2[2]; ULONG_PTR pid; ULONG_PTR ppid; } pbi;
    PFN_QIP qip = (PFN_QIP)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess");

    g_log = CreateFileW(L"C:\\Windows\\Temp\\lui7.txt", FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, 0, NULL);
    g_flags = hexarg(cl, L"/flags:"); g_state0 = hexarg(cl, L"/state0:"); g_state1 = hexarg(cl, L"/state1:");
    g_testpid = hexarg(cl, L"/testclientprocessid:");
    if (qip && !qip(GetCurrentProcess(), 0, &pbi, sizeof(pbi), NULL)) g_parent = (DWORD)pbi.ppid;
    ProcessIdToSessionId(GetCurrentProcessId(), &sess);
    wsprintfW(g_obj, L"3BDB59A0-D736-4D44-9074-C1EE%08X", sess);
    lg("pid %u parent %u session %u cmd %S", GetCurrentProcessId(), g_parent, sess, (UP)cl);

    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);   /* as the Win7 LogonUI.exe */
    a7 = LoadLibraryW(L"authu7.dll");
    lc = LoadLibraryW(L"LogonController.dll");
    lg("authu7 %p (err %u), LogonController %p", (UP)a7, a7 ? 0 : GetLastError(), (UP)lc, 0);
    if (!a7 || !lc || !client_init(a7) || !server_init(lc)) run_logonui10(cl);
    bg_hooks(a7);

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    dgco = (PFN_DGCO)GetProcAddress(a7, "DllGetClassObject");
    if (SUCCEEDED(hr) && dgco) register_w7_classes(dgco);
    if (SUCCEEDED(hr)) hr = dgco ? dgco(&CLSID_W7LogonUI, &IID_IClassFactory, (void **)&cf) : E_NOINTERFACE;
    if (SUCCEEDED(hr)) { hr = cf->lpVtbl->CreateInstance(cf, NULL, &IID_W7LogonUI, (void **)&ui); cf->lpVtbl->Release(cf); }
    lg("Win7 LogonUI object -> %08x (%p), flags %x", (UP)(ULONG)hr, (UP)ui, g_flags, 0);
    if (FAILED(hr)) run_logonui10(cl);


    /* Win7 LogonUI.exe: vtbl[3](this, flags, testpid) runs the whole UI until winlogon is done with it.
     * The 19041 /flags bits are not the Win7 ones: pass 0 (what the Win7 winlogon passes for a normal start). */
    /* Win7 CLogonUI::DoModal refuses (E_FAIL) unless stdin/stdout are not console handles and stderr is
     * INVALID_HANDLE_VALUE (the Win7 winlogon starts LogonUI with -1 std handles; 19041 leaves them NULL). */
    g_ready7 = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_exit7 = CreateEventW(NULL, TRUE, FALSE, NULL);
    { HANDLE r2, e2;   /* authui closes the std handles it took; keep our own copies */
      DuplicateHandle(GetCurrentProcess(), g_ready7, GetCurrentProcess(), &r2, 0, FALSE, DUPLICATE_SAME_ACCESS);
      DuplicateHandle(GetCurrentProcess(), g_exit7, GetCurrentProcess(), &e2, 0, FALSE, DUPLICATE_SAME_ACCESS);
      SetStdHandle(STD_INPUT_HANDLE, r2);
      SetStdHandle(STD_OUTPUT_HANDLE, e2); }
    SetStdHandle(STD_ERROR_HANDLE, INVALID_HANDLE_VALUE);
    CloseHandle(CreateThread(NULL, 0, bridge_thread, NULL, 0, NULL));
    g_mainTid = GetCurrentThreadId();
    CloseHandle(CreateThread(NULL, 0, diag_thread, NULL, 0, NULL));
    hr = ((HRESULT (STDMETHODCALLTYPE *)(IUnknown *, DWORD, DWORD))(*(void ***)ui)[3])(ui, 0, g_testpid);
    lg("Win7 LogonUI Run returned %08x, %u calls bridged", (UP)(ULONG)hr, (UP)g_calls, 0, 0);
    ui->lpVtbl->Release(ui);
    CoUninitialize();
    ExitProcess(0);
}
