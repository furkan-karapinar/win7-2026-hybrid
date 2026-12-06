/*
 * d3dlog7.dll - logging stand-in for d3d10_1.dll, imported by the Win7 dwmcore.dll in %windir%\dwm7 (N18 Faz A.3).
 * Claude, 2026-11-30. dwmcore imports exactly one d3d10_1 function, D3D10CreateDevice1; its import name is renamed
 * "d3d10_1.dll" -> "d3dlog7.dll" (same length, tools\patch_import.py). Every call is forwarded unchanged to the
 * 19041 System32\d3d10_1.dll and its result returned unchanged; only logging is added:
 *   - arguments (driver type, flags, feature level, SDK version) and the HRESULT,
 *   - the adapter: IDXGIAdapter::GetDesc (name, vendor/device, memory) and CheckInterfaceSupport(ID3D10Device)
 *     (the UMD version dwmcore compares in CD3DDeviceTable),
 *   - on failure, one-time diagnostic probes per feature level (device released immediately, never returned):
 *     same call with Flags=0, with a NULL adapter, and a WARP device - to tell a rejected flag / an adapter the
 *     19041 runtime does not accept / a missing hardware path apart.
 * Log prefix "D3DLOG7:" (OutputDebugString -> kd).
 */
#define COBJMACROS
#define CINTERFACE
#include <windows.h>
#include <dxgi.h>
#include <d3d10_1.h>
#include <intrin.h>
#include <tlhelp32.h>

#pragma comment(linker, "/EXPORT:D3D10CreateDevice1=L7D3D10CreateDevice1")

typedef HRESULT (WINAPI *PFN_CD1)(IDXGIAdapter *, D3D10_DRIVER_TYPE, HMODULE, UINT, D3D10_FEATURE_LEVEL1, UINT,
                                  ID3D10Device1 **);

static const GUID IID_D3D10Dev = { 0x9b7e4c0f, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } };
static const GUID IID_Tex2D   = { 0x9b7e4c04, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } };
static const GUID IID_DXGIAd   = { 0x2411e7e1, 0x12ac, 0x4ccf, { 0xbd, 0x14, 0x97, 0x98, 0xe8, 0x53, 0x4d, 0xc0 } };

static PFN_CD1 g_real;
static IDXGIAdapter *g_lastAd;
static DWORD g_probed;               /* bit per feature level index already probed */
static LONG g_calls;

static void lg(const char *f, ...)
{
    char m[400];
    va_list a;
    va_start(a, f);
    wvsprintfA(m, f, a);
    va_end(a);
    OutputDebugStringA(m);
}

static PFN_CD1 real(void)
{
    if (!g_real) {
        HMODULE h = LoadLibraryExW(L"d3d10_1.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        g_real = h ? (PFN_CD1)GetProcAddress(h, "D3D10CreateDevice1") : NULL;
        lg("D3DLOG7: real d3d10_1=%p fn=%p gle=%u\n", h, g_real, h ? 0 : GetLastError());
    }
    return g_real;
}

static void desc_adapter(IDXGIAdapter *ad)
{
    DXGI_ADAPTER_DESC d;
    LARGE_INTEGER umd;
    IUnknown *q = NULL;
    HRESULT hr, hq;
    if (!ad) { lg("D3DLOG7: adapter NULL\n"); return; }
    hq = IUnknown_QueryInterface((IUnknown *)ad, &IID_DXGIAd, (void **)&q);
    if (q) IUnknown_Release(q);
    hr = IDXGIAdapter_GetDesc(ad, &d);
    if (SUCCEEDED(hr))
        lg("D3DLOG7: adapter %p QI(IDXGIAdapter)=%08x desc=\"%S\" ven=%04x dev=%04x sub=%08x rev=%x vram=%uK sys=%uK shared=%uK luid=%x:%x\n",
           ad, hq, d.Description, d.VendorId, d.DeviceId, d.SubSysId, d.Revision,
           (DWORD)(d.DedicatedVideoMemory >> 10), (DWORD)(d.DedicatedSystemMemory >> 10),
           (DWORD)(d.SharedSystemMemory >> 10), d.AdapterLuid.HighPart, d.AdapterLuid.LowPart);
    else
        lg("D3DLOG7: adapter %p QI(IDXGIAdapter)=%08x GetDesc=%08x\n", ad, hq, hr);
    umd.QuadPart = 0;
    hr = IDXGIAdapter_CheckInterfaceSupport(ad, &IID_D3D10Dev, &umd);
    lg("D3DLOG7: CheckInterfaceSupport(ID3D10Device)=%08x umd=%u.%u.%u.%u\n", hr, HIWORD(umd.HighPart),
       LOWORD(umd.HighPart), HIWORD(umd.LowPart), LOWORD(umd.LowPart));
}

static void probe(IDXGIAdapter *ad, D3D10_DRIVER_TYPE t, UINT fl, D3D10_FEATURE_LEVEL1 lv, UINT sdk, const char *what)
{
    ID3D10Device1 *dv = NULL;
    HRESULT hr = real()(ad, t, NULL, fl, lv, sdk, &dv);
    lg("D3DLOG7:   probe %s: type=%u flags=%x lvl=%x -> %08x\n", what, t, fl, lv, hr);
    if (dv) ID3D10Device1_Release(dv);
}

/* N18 Faz C: how the Win7 dwmcore opens kernel redirection surfaces (DwmGetSurfaceData handle) */
typedef HRESULT (STDMETHODCALLTYPE *PFN_OSR)(ID3D10Device1 *, HANDLE, REFIID, void **);
static PFN_OSR g_osr;
static LONG g_osrN;

/* N18 Faz C.5: are the 19041 DX redirection textures (OpenSharedResource) really empty? Kept (AddRef) and read back
 * on the DWM render thread from Present (the device is single-threaded): a 16x1 row from the middle -> staging. */
#define NTEX 16
static ID3D10Texture2D *g_tx[NTEX];
static ID3D10Device1 *g_txDev;
static LONG g_ntx;
static HANDLE g_sh[NTEX];
static LONG g_nsh;

static void sample_one(ID3D10Device1 *dv, ID3D10Texture2D *tx, LONG frame, LONG i);
static void sample_tex(LONG frame)
{
    LONG i;
    for (i = 0; i < g_ntx && i < NTEX; i++) sample_one(g_txDev, g_tx[i], frame, i);
}

/* N18 Faz C.6 (desktop black, dwm7an): whole-texture statistics (alpha 0 / alpha ff / rgb non-zero pixel counts).
 * With fix=1 and a screen-sized texture (the desktop): diagnostic - alpha forced to 0xff (rgb kept) to tell
 * "drawn but transparent" from "not drawn at all". */
static void full_stats(ID3D10Device1 *dv, ID3D10Texture2D *tx, LONG frame, LONG i, int fix)
{
    D3D10_TEXTURE2D_DESC td, sd;
    ID3D10Texture2D *st = NULL;
    D3D10_MAPPED_TEXTURE2D mp;
    HRESULT hr;
    ID3D10Texture2D_GetDesc(tx, &td);
    sd = td;
    sd.MipLevels = 1; sd.ArraySize = 1;
    sd.Usage = D3D10_USAGE_STAGING; sd.BindFlags = 0; sd.CPUAccessFlags = D3D10_CPU_ACCESS_READ; sd.MiscFlags = 0;
    if (FAILED(ID3D10Device1_CreateTexture2D(dv, &sd, NULL, &st))) return;
    ID3D10Device1_CopyResource(dv, (ID3D10Resource *)st, (ID3D10Resource *)tx);
    hr = ID3D10Texture2D_Map(st, 0, D3D10_MAP_READ, 0, &mp);
    if (SUCCEEDED(hr)) {
        UINT x, y, a0 = 0, aff = 0, rgb = 0, ao = 0;
        DWORD *buf = NULL;
        int doit = fix && td.Width >= 1000 && td.Height >= 700;
        if (doit) buf = (DWORD *)HeapAlloc(GetProcessHeap(), 0, (SIZE_T)td.Width * td.Height * 4);
        for (y = 0; y < td.Height; y++) {
            const DWORD *p = (const DWORD *)((const BYTE *)mp.pData + (SIZE_T)y * mp.RowPitch);
            for (x = 0; x < td.Width; x++) {
                DWORD a = p[x] >> 24;
                if (!a) a0++; else if (a == 0xff) aff++; else ao++;
                if (p[x] & 0xffffff) rgb++;
                if (buf) buf[(SIZE_T)y * td.Width + x] = p[x] | 0xff000000;
            }
        }
        ID3D10Texture2D_Unmap(st, 0);
        lg("D3DLOG7: frame%d tex#%d %ux%u full: a0=%u aFF=%u aOther=%u rgbNZ=%u of %u\n", frame, i, td.Width,
           td.Height, a0, aff, ao, rgb, td.Width * td.Height);
        if (buf) {
            ID3D10Device1_UpdateSubresource(dv, (ID3D10Resource *)tx, 0, NULL, buf, td.Width * 4, 0);
            ID3D10Device1_Flush(dv);
            HeapFree(GetProcessHeap(), 0, buf);
            lg("D3DLOG7: frame%d tex#%d DIAG alpha forced to ff\n", frame, i);
        }
    }
    ID3D10Texture2D_Release(st);
}

/* own device on its own thread: independent of the DWM render thread and of whether the DWM draws at all */
static DWORD WINAPI tex_thread(void *p)
{
    ID3D10Device1 *dv = NULL;
    HRESULT hr;
    int k;
    LONG i;
    UNREFERENCED_PARAMETER(p);
    Sleep(5000);
    hr = real()(g_lastAd, g_lastAd ? D3D10_DRIVER_TYPE_HARDWARE : D3D10_DRIVER_TYPE_HARDWARE, NULL, 0x20,
                D3D10_FEATURE_LEVEL_10_1, D3D10_1_SDK_VERSION, &dv);
    if (FAILED(hr) || !dv)
        hr = real()(g_lastAd, D3D10_DRIVER_TYPE_HARDWARE, NULL, 0x20, D3D10_FEATURE_LEVEL_10_0, D3D10_1_SDK_VERSION, &dv);
    lg("D3DLOG7: tex_thread own device -> %08x dev=%p\n", hr, dv);
    if (!dv) return 0;
    for (k = 0; k < 10; k++) {
        for (i = 0; i < g_nsh && i < NTEX; i++) {
            ID3D10Texture2D *t = NULL;
            hr = g_osr(dv, g_sh[i], &IID_Tex2D, (void **)&t);
            if (FAILED(hr) || !t) { lg("D3DLOG7: own open h=%p -> %08x\n", g_sh[i], hr); continue; }
            sample_one(dv, t, k, i);
            if (k == 1 || k == 5) full_stats(dv, t, k, i, 0);
            ID3D10Texture2D_Release(t);
        }
        Sleep(8000);
    }
    ID3D10Device1_Release(dv);
    return 0;
}

static void sample_one(ID3D10Device1 *dv, ID3D10Texture2D *tx, LONG frame, LONG i)
{
    {
        D3D10_TEXTURE2D_DESC td, sd;
        ID3D10Texture2D *st = NULL;
        D3D10_BOX bx;
        D3D10_MAPPED_TEXTURE2D mp;
        HRESULT hr;
        UINT w;
        ID3D10Texture2D_GetDesc(tx, &td);
        w = td.Width < 16 ? td.Width : 16;
        sd = td;
        sd.Width = w; sd.Height = 1; sd.MipLevels = 1; sd.ArraySize = 1;
        sd.Usage = D3D10_USAGE_STAGING; sd.BindFlags = 0; sd.CPUAccessFlags = D3D10_CPU_ACCESS_READ; sd.MiscFlags = 0;
        hr = ID3D10Device1_CreateTexture2D(dv, &sd, NULL, &st);
        if (FAILED(hr)) { lg("D3DLOG7: tex#%d staging -> %08x\n", i, hr); return; }
        bx.left = (td.Width - w) / 2; bx.right = bx.left + w; bx.top = td.Height / 2; bx.bottom = bx.top + 1;
        bx.front = 0; bx.back = 1;
        ID3D10Device1_CopySubresourceRegion(dv, (ID3D10Resource *)st, 0, 0, 0, 0, (ID3D10Resource *)tx, 0, &bx);
        hr = ID3D10Texture2D_Map(st, 0, D3D10_MAP_READ, 0, &mp);
        if (SUCCEEDED(hr)) {
            const DWORD *p = (const DWORD *)mp.pData;
            UINT k, nz = 0;
            for (k = 0; k < w; k++) if (p[k] & 0xffffff) nz++;
            lg("D3DLOG7: frame%d tex#%d %ux%u mid-row nonzero=%u/%u px=%08x %08x %08x %08x\n", frame, i, td.Width,
               td.Height, nz, w, p[0], p[w / 4], p[w / 2], p[w - 1]);
            ID3D10Texture2D_Unmap(st, 0);
        } else lg("D3DLOG7: tex#%d Map -> %08x\n", i, hr);
        ID3D10Texture2D_Release(st);
    }
}

static HRESULT STDMETHODCALLTYPE L7OpenSharedResource(ID3D10Device1 *dv, HANDLE h, REFIID riid, void **pp)
{
    HRESULT hr = g_osr(dv, h, riid, pp);
    LONG n = InterlockedIncrement(&g_osrN);
    if (SUCCEEDED(hr) && pp && *pp) {
        ID3D10Texture2D *t = NULL;
        if (SUCCEEDED(IUnknown_QueryInterface((IUnknown *)*pp, &IID_Tex2D, (void **)&t)) && t) {
            D3D10_TEXTURE2D_DESC d0;
            ID3D10Texture2D_GetDesc(t, &d0);
            ID3D10Texture2D_Release(t);
            if (d0.Width > 8) {
                LONG j;
                for (j = 0; j < g_nsh && g_sh[j] != h; j++) ;
                if (j == g_nsh && g_nsh < NTEX) {
                    g_sh[g_nsh] = h;
                    if (InterlockedIncrement(&g_nsh) == 1) CloseHandle(CreateThread(NULL, 0, tex_thread, NULL, 0, NULL));
                }
            }
        }
    }
    if (n <= 24 || FAILED(hr)) {
        D3D10_TEXTURE2D_DESC td;
        ID3D10Texture2D *t = NULL;
        SecureZeroMemory(&td, sizeof td);
        if (SUCCEEDED(hr) && pp && *pp &&
            SUCCEEDED(IUnknown_QueryInterface((IUnknown *)*pp, &IID_Tex2D, (void **)&t)) && t) {
            ID3D10Texture2D_GetDesc(t, &td);
            ID3D10Texture2D_Release(t);
        }
        lg("D3DLOG7: OpenSharedResource#%d(h=%p riid=%08x) -> %08x obj=%p tex=%ux%u fmt=%u bind=%x misc=%x\n", n, h,
           riid->Data1, hr, pp ? *pp : NULL, td.Width, td.Height, td.Format, td.BindFlags, td.MiscFlags);
    }
    return hr;
}

/* N18 Faz C: dwmcore section mapping (CMilGdiSpriteBitmap::HandleSectionChange) - in-memory IAT hook only */
typedef LONG (NTAPI *PFN_MVS)(HANDLE, HANDLE, PVOID *, ULONG_PTR, SIZE_T, PLARGE_INTEGER, PSIZE_T, DWORD, ULONG, ULONG);
static PFN_MVS g_mvs;
static LONG g_mvsN;
static ULONG_PTR g_core;

/* N18 Faz C.4: every GDI redirection view dwmcore maps (window surfaces too), sampled 10x every 4 s */
#define NVIEW 32
static volatile DWORD *g_vw[NVIEW];
static SIZE_T g_vwSz[NVIEW];
static LONG g_nvw;

static void log_procs(void)
{
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W pe;
    char line[380];
    int len = 0;
    if (s == INVALID_HANDLE_VALUE) { lg("D3DLOG7: procs: snapshot gle=%u\n", GetLastError()); return; }
    pe.dwSize = sizeof pe;
    if (Process32FirstW(s, &pe)) do {
        if (len > 300) { lg("D3DLOG7: procs:%s\n", line); len = 0; }
        len += wsprintfA(line + len, " %S(%u<%u)", pe.szExeFile, pe.th32ProcessID, pe.th32ParentProcessID);
    } while (Process32NextW(s, &pe));
    if (len) lg("D3DLOG7: procs:%s\n", line);
    CloseHandle(s);
}

static DWORD WINAPI sampler(void *p)
{
    int k;
    LONG j;
    UNREFERENCED_PARAMETER(p);
    for (k = 0; k < 10; k++) {
        if (k == 2 || k == 8) log_procs();
        Sleep(6000);
        for (j = 0; j < g_nvw && j < NVIEW; j++) {
            const volatile DWORD *v = g_vw[j];
            SIZE_T n = g_vwSz[j] / 4, i, nz = 0, cnt = 0, st = n / 600 ? n / 600 : 1;
            DWORD x = 0;
            if (!v || IsBadReadPtr((const void *)v, g_vwSz[j])) { lg("D3DLOG7: sample#%d v%d gone\n", k, j); continue; }
            for (i = 0; i < n; i += st, cnt++) { DWORD d = v[i]; if (d & 0xffffff) nz++; x ^= d + (DWORD)i; }
            lg("D3DLOG7: sample#%d v%d=%p sz=%x nonzero=%u/%u xor=%08x px0=%08x pxmid=%08x\n", k, j, v, (DWORD)g_vwSz[j],
               (DWORD)nz, (DWORD)cnt, x, v[0], v[n / 2]);
        }
    }
    return 0;
}
static LONG NTAPI L7NtMapViewOfSection(HANDLE s, HANDLE p, PVOID *base, ULONG_PTR z, SIZE_T cs, PLARGE_INTEGER off,
                                        PSIZE_T vs, DWORD inh, ULONG at, ULONG pr)
{
    LONG st = g_mvs(s, p, base, z, cs, off, vs, inh, at, pr);
    LONG n = InterlockedIncrement(&g_mvsN);
    if (n <= 32 || st < 0)
        lg("D3DLOG7: dwmcore NtMapViewOfSection#%d(sec=%p) from dwmcore+%x -> %08x base=%p size=%p\n", n, s,
           (DWORD)((ULONG_PTR)_ReturnAddress() - g_core), st, base ? *base : NULL, (void *)(vs ? *vs : 0));
    if (st >= 0 && base && *base && vs && *vs >= 0x1000) {
        LONG j = InterlockedIncrement(&g_nvw) - 1;
        if (j < NVIEW) { g_vwSz[j] = *vs; g_vw[j] = (volatile DWORD *)*base; }
        if (j == 0) CloseHandle(CreateThread(NULL, 0, sampler, NULL, 0, NULL));
    }
    return st;
}

static void *iat_hook(HMODULE m, const char *dll, const char *fn, void *nw)
{
    BYTE *b = (BYTE *)m;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    IMAGE_DATA_DIRECTORY *dd = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(b + dd->VirtualAddress);
    for (; dd->VirtualAddress && d->Name; d++) {
        IMAGE_THUNK_DATA *nt1, *it;
        if (lstrcmpiA((char *)(b + d->Name), dll)) continue;
        nt1 = (IMAGE_THUNK_DATA *)(b + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
        it = (IMAGE_THUNK_DATA *)(b + d->FirstThunk);
        for (; nt1->u1.AddressOfData; nt1++, it++) {
            DWORD op;
            void *old;
            if (IMAGE_SNAP_BY_ORDINAL(nt1->u1.Ordinal)) continue;
            if (lstrcmpA((char *)((IMAGE_IMPORT_BY_NAME *)(b + nt1->u1.AddressOfData))->Name, fn)) continue;
            if (!VirtualProtect(&it->u1.Function, sizeof(void *), PAGE_READWRITE, &op)) return NULL;
            old = (void *)it->u1.Function;
            it->u1.Function = (ULONG_PTR)nw;
            VirtualProtect(&it->u1.Function, sizeof(void *), op, &op);
            return old;
        }
    }
    return NULL;
}

static void hook_core(void)
{
    HMODULE m = GetModuleHandleA("dwmcore.dll");
    if (g_mvs || !m) return;
    g_core = (ULONG_PTR)m;
    g_mvs = (PFN_MVS)iat_hook(m, "ntdll.dll", "NtMapViewOfSection", (void *)L7NtMapViewOfSection);
    lg("D3DLOG7: dwmcore=%p IAT NtMapViewOfSection real=%p\n", m, g_mvs);
}

/* N18 Faz C: does the Win7 dwmcore present? IDXGIFactory::CreateSwapChain + IDXGISwapChain::Present (vtable, memory) */
typedef HRESULT (STDMETHODCALLTYPE *PFN_PRS)(IDXGISwapChain *, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *PFN_CSC)(IDXGIFactory *, IUnknown *, DXGI_SWAP_CHAIN_DESC *, IDXGISwapChain **);
static PFN_PRS g_prs;
static PFN_CSC g_csc;
static LONG g_prsN, g_prsFail;

static void patch_slot(void **slot, void *nw, void **old)
{
    DWORD op;
    if (*old) return;
    if (VirtualProtect(slot, sizeof(void *), PAGE_READWRITE, &op)) {
        *old = *slot;
        *slot = nw;
        VirtualProtect(slot, sizeof(void *), op, &op);
    }
}

static HRESULT STDMETHODCALLTYPE L7Present(IDXGISwapChain *sc, UINT sync, UINT fl)
{
    HRESULT hr = g_prs(sc, sync, fl);
    LONG n = InterlockedIncrement(&g_prsN);
    if (n <= 6 || (n & (n - 1)) == 0 || (FAILED(hr) && InterlockedIncrement(&g_prsFail) <= 16))
        lg("D3DLOG7: Present#%d(sc=%p sync=%u flags=%x) -> %08x\n", n, sc, sync, fl, hr);
    if (g_txDev && n % 300 == 0 && n <= 3000) sample_tex(n);
    return hr;
}

static HRESULT STDMETHODCALLTYPE L7CreateSwapChain(IDXGIFactory *f, IUnknown *dev, DXGI_SWAP_CHAIN_DESC *d,
                                                   IDXGISwapChain **pp)
{
    HRESULT hr = g_csc(f, dev, d, pp);
    lg("D3DLOG7: CreateSwapChain(%ux%u fmt=%u buf=%u hwnd=%p win=%u eff=%u fl=%x) -> %08x sc=%p\n",
       d ? d->BufferDesc.Width : 0, d ? d->BufferDesc.Height : 0, d ? d->BufferDesc.Format : 0,
       d ? d->BufferCount : 0, d ? d->OutputWindow : NULL, d ? d->Windowed : 0, d ? d->SwapEffect : 0,
       d ? d->Flags : 0, hr, pp ? *pp : NULL);
    if (SUCCEEDED(hr) && pp && *pp)
        patch_slot((void **)&(*pp)->lpVtbl->Present, (void *)L7Present, (void **)&g_prs);
    return hr;
}

static void hook_factory(ID3D10Device1 *dv)
{
    IDXGIDevice *xd = NULL;
    IDXGIAdapter *ad = NULL;
    IDXGIFactory *f = NULL;
    static const GUID IID_XDev = { 0x54ec77fa, 0x1377, 0x44e6, { 0x8c, 0x32, 0x88, 0xfd, 0x5f, 0x44, 0xc8, 0x4c } };
    static const GUID IID_XFac = { 0x7b7166ec, 0x21c7, 0x44ae, { 0xb2, 0x1a, 0xc9, 0xae, 0x32, 0x1a, 0xe3, 0x69 } };
    if (g_csc || !dv) return;
    if (SUCCEEDED(IUnknown_QueryInterface((IUnknown *)dv, &IID_XDev, (void **)&xd)) && xd &&
        SUCCEEDED(IDXGIDevice_GetAdapter(xd, &ad)) && ad &&
        SUCCEEDED(IDXGIAdapter_GetParent(ad, &IID_XFac, (void **)&f)) && f)
        patch_slot((void **)&f->lpVtbl->CreateSwapChain, (void *)L7CreateSwapChain, (void **)&g_csc);
    lg("D3DLOG7: hooked IDXGIFactory::CreateSwapChain real=%p (fac=%p)\n", g_csc, f);
    if (f) IDXGIFactory_Release(f);
    if (ad) IDXGIAdapter_Release(ad);
    if (xd) IDXGIDevice_Release(xd);
}

/* Win7 dwmcore presents through a private DXGI path (no CreateSwapChain on our factory): sample from Draw instead,
 * every 8 s, 10 times (render thread). */
typedef void (STDMETHODCALLTYPE *PFN_DRAW)(ID3D10Device1 *, UINT, UINT);
typedef void (STDMETHODCALLTYPE *PFN_DRAWI)(ID3D10Device1 *, UINT, UINT, INT);
static PFN_DRAW g_draw;
static PFN_DRAWI g_drawi;
static LONG g_drawN, g_smpN;
static DWORD g_smpT;
static void draw_tick(void)
{
    DWORD t = GetTickCount();
    LONG n = InterlockedIncrement(&g_drawN);
    if (!g_smpT) g_smpT = t;
    if (g_txDev && t - g_smpT >= 8000 && g_smpN < 10) { g_smpT = t; g_smpN++; sample_tex(n); }
}
static void STDMETHODCALLTYPE L7Draw(ID3D10Device1 *dv, UINT c, UINT s) { g_draw(dv, c, s); draw_tick(); }
static void STDMETHODCALLTYPE L7DrawIndexed(ID3D10Device1 *dv, UINT c, UINT s, INT b) { g_drawi(dv, c, s, b); draw_tick(); }

static void hook_device(ID3D10Device1 *dv)
{
    hook_factory(dv);
    if (dv) {
        patch_slot((void **)&dv->lpVtbl->Draw, (void *)L7Draw, (void **)&g_draw);
        patch_slot((void **)&dv->lpVtbl->DrawIndexed, (void *)L7DrawIndexed, (void **)&g_drawi);
    }
    DWORD op;
    void **slot = (void **)&dv->lpVtbl->OpenSharedResource;
    if (g_osr || !dv) return;
    if (VirtualProtect(slot, sizeof(void *), PAGE_READWRITE, &op)) {
        g_osr = (PFN_OSR)*slot;
        *slot = (void *)L7OpenSharedResource;
        VirtualProtect(slot, sizeof(void *), op, &op);
    }
    lg("D3DLOG7: hooked OpenSharedResource real=%p\n", g_osr);
}

HRESULT WINAPI L7D3D10CreateDevice1(IDXGIAdapter *ad, D3D10_DRIVER_TYPE t, HMODULE sw, UINT fl, D3D10_FEATURE_LEVEL1 lv,
                                    UINT sdk, ID3D10Device1 **pp)
{
    HRESULT hr;
    LONG n = InterlockedIncrement(&g_calls);
    if (!real()) return E_FAIL;
    if (ad != g_lastAd) { g_lastAd = ad; desc_adapter(ad); }
    hr = g_real(ad, t, sw, fl, lv, sdk, pp);
    if (n <= 64)
        lg("D3DLOG7: #%d D3D10CreateDevice1(ad=%p type=%u sw=%p flags=%x lvl=%x sdk=%x) -> %08x dev=%p\n",
           n, ad, t, sw, fl, lv, sdk, hr, pp ? *pp : NULL);
    if (SUCCEEDED(hr) && pp) hook_device(*pp);
    hook_core();
    if (FAILED(hr)) {
        DWORD bit = 0;
        switch (lv) {
        case D3D10_FEATURE_LEVEL_10_1: bit = 1; break;
        case D3D10_FEATURE_LEVEL_10_0: bit = 2; break;
        case D3D10_FEATURE_LEVEL_9_3:  bit = 4; break;
        case D3D10_FEATURE_LEVEL_9_2:  bit = 8; break;
        default:                       bit = 16; break;
        }
        if (!(g_probed & bit)) {
            g_probed |= bit;
            if (fl) probe(ad, t, 0, lv, sdk, "flags=0");
            probe(ad, t, D3D10_CREATE_DEVICE_BGRA_SUPPORT, lv, sdk, "flags=BGRA");
            if (ad) probe(NULL, D3D10_DRIVER_TYPE_HARDWARE, fl, lv, sdk, "adapter=NULL");
            probe(NULL, D3D10_DRIVER_TYPE_WARP, fl, lv, sdk, "WARP");
        }
    }
    return hr;
}
