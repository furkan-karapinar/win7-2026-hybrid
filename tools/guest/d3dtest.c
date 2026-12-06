/* d3dtest: D3D9 + D3D11 smoke test for the Win7-on-19041 guest. Opens a window, clears/draws with each API,
 * presents, reads the pixels back and writes results to argv[1] (default C:\Users\Public\d3dtest.txt).
 * Left half of the window: D3D9 (red clear + green rectangle), right half: D3D11 (blue clear). */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <d3d9.h>
#include <d3d11.h>
#include <dxgi.h>
#include <stdio.h>
#pragma comment(lib, "d3d9.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
static FILE *g_f;
static void L(const char *fmt, ...) { va_list a; va_start(a, fmt); vfprintf(g_f, fmt, a); va_end(a); fflush(g_f); }
static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcW(h, m, w, l); }
static HWND mkwin(const wchar_t *title, int x)
{
    HWND h = CreateWindowExW(0, L"d3dtest", title, WS_OVERLAPPEDWINDOW | WS_VISIBLE, x, 120, 320, 240, 0, 0, GetModuleHandleW(0), 0);
    MSG m; int i;
    for (i = 0; i < 20; i++) { while (PeekMessageW(&m, 0, 0, 0, PM_REMOVE)) DispatchMessageW(&m); Sleep(10); }
    return h;
}
static void pump(int ms) { MSG m; DWORD t = GetTickCount(); while (GetTickCount() - t < (DWORD)ms) { while (PeekMessageW(&m, 0, 0, 0, PM_REMOVE)) DispatchMessageW(&m); Sleep(10); } }
static void test9(void)
{
    IDirect3D9 *d = Direct3DCreate9(D3D_SDK_VERSION);
    D3DADAPTER_IDENTIFIER9 id; D3DCAPS9 caps; D3DPRESENT_PARAMETERS pp; IDirect3DDevice9 *dev = NULL;
    IDirect3DSurface9 *bb = NULL, *sys = NULL; D3DLOCKED_RECT lr; HRESULT hr; HWND h; int i; D3DRECT r = { 40, 40, 140, 120 };
    L("D3D9: Direct3DCreate9 -> %p\n", (void *)d);
    if (!d) return;
    L("D3D9: adapters %u\n", IDirect3D9_GetAdapterCount(d));
    if (SUCCEEDED(IDirect3D9_GetAdapterIdentifier(d, 0, 0, &id))) L("D3D9: adapter '%s' driver '%s' ven %04lx dev %04lx\n", id.Description, id.Driver, id.VendorId, id.DeviceId);
    hr = IDirect3D9_GetDeviceCaps(d, 0, D3DDEVTYPE_HAL, &caps);
    L("D3D9: HAL caps hr %08lx VS %08lx PS %08lx\n", hr, caps.VertexShaderVersion, caps.PixelShaderVersion);
    h = mkwin(L"D3D9 test", 60);
    ZeroMemory(&pp, sizeof(pp)); pp.Windowed = TRUE; pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferWidth = 200; pp.BackBufferHeight = 150; pp.hDeviceWindow = h;
    hr = IDirect3D9_CreateDevice(d, 0, D3DDEVTYPE_HAL, h, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &dev);
    L("D3D9: CreateDevice(HAL) hr %08lx dev %p\n", hr, (void *)dev);
    if (dev) {
        for (i = 0; i < 30; i++) {
            IDirect3DDevice9_Clear(dev, 0, NULL, D3DCLEAR_TARGET, D3DCOLOR_XRGB(220, 30, 30), 1.0f, 0);
            IDirect3DDevice9_Clear(dev, 1, &r, D3DCLEAR_TARGET, D3DCOLOR_XRGB(30, 200, 30), 1.0f, 0);
            hr = IDirect3DDevice9_Present(dev, NULL, NULL, NULL, NULL);
            pump(30);
        }
        L("D3D9: Present hr %08lx\n", hr);
        IDirect3DDevice9_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &bb);
        IDirect3DDevice9_Clear(dev, 0, NULL, D3DCLEAR_TARGET, D3DCOLOR_XRGB(220, 30, 30), 1.0f, 0);
        IDirect3DDevice9_Clear(dev, 1, &r, D3DCLEAR_TARGET, D3DCOLOR_XRGB(30, 200, 30), 1.0f, 0);
        IDirect3DDevice9_CreateOffscreenPlainSurface(dev, 200, 150, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &sys, NULL);
        hr = (bb && sys) ? IDirect3DDevice9_GetRenderTargetData(dev, bb, sys) : E_FAIL;
        if (SUCCEEDED(hr) && SUCCEEDED(IDirect3DSurface9_LockRect(sys, &lr, NULL, D3DLOCK_READONLY))) {
            DWORD *p = (DWORD *)lr.pBits;
            L("D3D9: readback px(5,5)=%08lx px(80,80)=%08lx (want 00dc1e1e / 001ec81e)\n", p[5 * lr.Pitch / 4 + 5] & 0xffffff, p[80 * lr.Pitch / 4 + 80] & 0xffffff);
            IDirect3DSurface9_UnlockRect(sys);
        } else L("D3D9: readback hr %08lx\n", hr);
        pump(1500);   /* keep it on screen for the screenshot window */
        if (sys) IDirect3DSurface9_Release(sys);
        if (bb) IDirect3DSurface9_Release(bb);
    }
    if (h) { ShowWindow(h, SW_SHOWNOACTIVATE); }
    (void)dev;   /* left alive so the window keeps its content for a screenshot */
}
static void test11(void)
{
    static const D3D_FEATURE_LEVEL fl[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0, D3D_FEATURE_LEVEL_9_3, D3D_FEATURE_LEVEL_9_1 };
    DXGI_SWAP_CHAIN_DESC sd; IDXGISwapChain *sc = NULL; ID3D11Device *dev = NULL; ID3D11DeviceContext *ctx = NULL;
    ID3D11Texture2D *bb = NULL, *st = NULL; ID3D11RenderTargetView *rtv = NULL; D3D_FEATURE_LEVEL got = 0; HRESULT hr; HWND h; int i;
    float blue[4] = { 0.1f, 0.2f, 0.9f, 1.0f };
    h = mkwin(L"D3D11 test", 400);
    ZeroMemory(&sd, sizeof(sd)); sd.BufferCount = 1; sd.BufferDesc.Width = 200; sd.BufferDesc.Height = 150;
    sd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM; sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.OutputWindow = h;
    sd.SampleDesc.Count = 1; sd.Windowed = TRUE; sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    hr = D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, fl, 5, D3D11_SDK_VERSION, &sd, &sc, &dev, &got, &ctx);
    L("D3D11: CreateDeviceAndSwapChain(HARDWARE) hr %08lx FL %04x\n", hr, got);
    if (FAILED(hr)) {
        hr = D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, fl, 5, D3D11_SDK_VERSION, &sd, &sc, &dev, &got, &ctx);
        L("D3D11: CreateDeviceAndSwapChain(WARP) hr %08lx FL %04x\n", hr, got);
    }
    if (FAILED(hr)) return;
    {
        IDXGIDevice *dd = NULL; IDXGIAdapter *ad = NULL; DXGI_ADAPTER_DESC ds;
        if (SUCCEEDED(ID3D11Device_QueryInterface(dev, &IID_IDXGIDevice, (void **)&dd)) && SUCCEEDED(IDXGIDevice_GetAdapter(dd, &ad)) &&
            SUCCEEDED(IDXGIAdapter_GetDesc(ad, &ds)))
            L("D3D11: adapter '%ls' ven %04x dev %04x\n", ds.Description, ds.VendorId, ds.DeviceId);
    }
    IDXGISwapChain_GetBuffer(sc, 0, &IID_ID3D11Texture2D, (void **)&bb);
    ID3D11Device_CreateRenderTargetView(dev, (ID3D11Resource *)bb, NULL, &rtv);
    for (i = 0; i < 30; i++) {
        ID3D11DeviceContext_ClearRenderTargetView(ctx, rtv, blue);
        hr = IDXGISwapChain_Present(sc, 0, 0);
        pump(30);
    }
    L("D3D11: Present hr %08lx\n", hr);
    {
        D3D11_TEXTURE2D_DESC td; D3D11_MAPPED_SUBRESOURCE ms;
        ID3D11Texture2D_GetDesc(bb, &td); td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ; td.MiscFlags = 0;
        ID3D11DeviceContext_ClearRenderTargetView(ctx, rtv, blue);
        if (SUCCEEDED(ID3D11Device_CreateTexture2D(dev, &td, NULL, &st))) {
            ID3D11DeviceContext_CopyResource(ctx, (ID3D11Resource *)st, (ID3D11Resource *)bb);
            hr = ID3D11DeviceContext_Map(ctx, (ID3D11Resource *)st, 0, D3D11_MAP_READ, 0, &ms);
            if (SUCCEEDED(hr)) { L("D3D11: readback px(5,5)=%08lx (want 1a33e5)\n", ((DWORD *)ms.pData)[5 * ms.RowPitch / 4 + 5] & 0xffffff); ID3D11DeviceContext_Unmap(ctx, (ID3D11Resource *)st, 0); }
            else L("D3D11: Map hr %08lx\n", hr);
        }
    }
}
int wmain(int argc, wchar_t **argv)
{
    WNDCLASSW wc; ZeroMemory(&wc, sizeof(wc)); wc.lpfnWndProc = wp; wc.hInstance = GetModuleHandleW(0); wc.lpszClassName = L"d3dtest";
    wc.hCursor = LoadCursorW(0, (LPCWSTR)IDC_ARROW);
    g_f = _wfopen(argc > 1 ? argv[1] : L"C:\\Users\\Public\\d3dtest.txt", L"w");
    if (!g_f) return 1;
    RegisterClassW(&wc);
    L("d3dtest %s\n", sizeof(void *) == 8 ? "x64" : "x86");
    __try { test9(); } __except (1) { L("D3D9: exception %08lx\n", GetExceptionCode()); }
    __try { test11(); } __except (1) { L("D3D11: exception %08lx\n", GetExceptionCode()); }
    L("done\n");
    pump(25000);   /* windows stay up for the screenshot */
    fclose(g_f);
    return 0;
}
