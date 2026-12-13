#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d9.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_set>
#include <vector>

#include "renderer/D3D9Bridge.h"
#include "renderer/FrontendDevice9.h"
#include "renderer/D3D11StateCache.h"
#include "renderer/D3D11FixedFunction.h"
#include "renderer/D3D11Resources.h"
#include "renderer/D3D11CommandRing.h"
#include "renderer/D3D11Renderer.h"
#include "nativefix/RefractionSurfaceLeak.h"

#pragma comment(lib, "d3d9.lib")

namespace
{

std::vector<std::string> g_unimplementedHits;
std::vector<std::string> g_diagLogs;

void OnUnimplementedSlot(const char *slot)
{
    if (slot)
        g_unimplementedHits.emplace_back(slot);
}

void OnDiagLog(const char *msg)
{
    if (msg)
        g_diagLogs.emplace_back(msg);
}

struct TestWindow
{
    HWND hwnd = nullptr;
    ATOM atom = 0;
    std::wstring className;

    bool Create(const wchar_t *title, int w, int h, const wchar_t *wndClassName = L"SynaptixD3D9BridgeTestWnd")
    {
        className = wndClassName ? wndClassName : L"SynaptixD3D9BridgeTestWnd";
        WNDCLASSW wc{};
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = className.c_str();
        atom = RegisterClassW(&wc);
        DWORD style = WS_OVERLAPPEDWINDOW;
        RECT rc{0, 0, w, h};
        AdjustWindowRect(&rc, style, FALSE);
        hwnd = CreateWindowExW(0, className.c_str(), title, style, CW_USEDEFAULT, CW_USEDEFAULT, rc.right - rc.left,
                               rc.bottom - rc.top, nullptr, nullptr, wc.hInstance, nullptr);
        return hwnd != nullptr;
    }

    ~TestWindow()
    {
        if (hwnd)
            DestroyWindow(hwnd);
        if (atom && !className.empty())
            UnregisterClassW(className.c_str(), GetModuleHandleW(nullptr));
    }
};

struct Vertex2D
{
    float x, y, z, rhw;
    D3DCOLOR diffuse;
    float u, v;
};

struct Vertex3D
{
    float x, y, z;
    float nx, ny, nz;
    D3DCOLOR diffuse;
    float u, v;
};

D3DMATRIX MakePerspectiveLH(float fovY, float aspect, float zn, float zf)
{
    const float yScale = 1.0f / std::tan(fovY * 0.5f);
    const float xScale = yScale / aspect;
    D3DMATRIX m{};
    m._11 = xScale;
    m._22 = yScale;
    m._33 = zf / (zf - zn);
    m._34 = 1.0f;
    m._43 = (-zn * zf) / (zf - zn);
    return m;
}

D3DMATRIX MakeLookAtLH(float ex, float ey, float ez, float ax, float ay, float az)
{
    float zx = ax - ex, zy = ay - ey, zz = az - ez;
    const float zl = std::sqrt(zx * zx + zy * zy + zz * zz);
    zx /= zl;
    zy /= zl;
    zz /= zl;
    float xx = 1.0f * zz - 0.0f * zy;
    float xy = 0.0f * zx - 0.0f * zz;
    float xz = 0.0f * zy - 1.0f * zx;
    const float xl = std::sqrt(xx * xx + xy * xy + xz * xz);
    xx /= xl;
    xy /= xl;
    xz /= xl;
    const float yx = zy * xz - zz * xy;
    const float yy = zz * xx - zx * xz;
    const float yz = zx * xy - zy * xx;
    D3DMATRIX m{};
    m._11 = xx;
    m._12 = yx;
    m._13 = zx;
    m._14 = 0.0f;
    m._21 = xy;
    m._22 = yy;
    m._23 = zy;
    m._24 = 0.0f;
    m._31 = xz;
    m._32 = yz;
    m._33 = zz;
    m._34 = 0.0f;
    m._41 = -(xx * ex + xy * ey + xz * ez);
    m._42 = -(yx * ex + yy * ey + yz * ez);
    m._43 = -(zx * ex + zy * ey + zz * ez);
    m._44 = 1.0f;
    return m;
}

D3DMATRIX MakeRotationY(float rad)
{
    const float c = std::cos(rad), s = std::sin(rad);
    D3DMATRIX m = Synaptix::Client::Renderer::MakeIdentityD3DMatrix();
    m._11 = c;
    m._13 = -s;
    m._31 = s;
    m._33 = c;
    return m;
}

bool AssertInfoQueueClean(IDirect3DDevice9 *dev, const char *stepName)
{
    auto *fd = static_cast<Synaptix::Client::Renderer::FrontendDevice9 *>(dev);
    if (ID3D11Device *d11 = fd->Backend()->Device())
    {
        ID3D11InfoQueue *iq = nullptr;
        if (SUCCEEDED(d11->QueryInterface(__uuidof(ID3D11InfoQueue), reinterpret_cast<void **>(&iq))) && iq)
        {
            const UINT64 count = iq->GetNumStoredMessages();
            for (UINT64 i = 0; i < count; ++i)
            {
                SIZE_T len = 0;
                if (SUCCEEDED(iq->GetMessage(i, nullptr, &len)) && len > 0)
                {
                    std::vector<uint8_t> buf(len);
                    auto *msg = reinterpret_cast<D3D11_MESSAGE *>(buf.data());
                    if (SUCCEEDED(iq->GetMessage(i, msg, &len)) && msg->pDescription)
                    {
                        std::printf("[D3D11-IQ:%d] %s\n", static_cast<int>(msg->Severity), msg->pDescription);
                    }
                }
            }
            iq->Release();
        }
    }
    uint32_t errs = 0, warns = 0;
    fd->Backend()->PumpDebugInfoQueue(errs, warns);
    if (errs > 0 || warns > 0)
    {
        std::printf("[FAIL] %s: D3D11 InfoQueue errs=%u warns=%u\n", stepName, errs, warns);
        return false;
    }
    return true;
}

bool ReadBackBridgeBackBuffer(IDirect3DDevice9 *dev, std::vector<uint8_t> &outBgra, uint32_t &outW, uint32_t &outH)
{
    auto *fd = static_cast<Synaptix::Client::Renderer::FrontendDevice9 *>(dev);
    return fd->Backend()->ReadbackSurfaceBGRA(fd->Backend()->DefaultBackBuffer(), outBgra, outW, outH);
}

bool ReadBackD3D9BackBuffer(IDirect3DDevice9 *dev, UINT w, UINT h, std::vector<uint8_t> &outBgra)
{
    IDirect3DSurface9 *bb = nullptr;
    IDirect3DSurface9 *sys = nullptr;
    if (FAILED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)))
        return false;
    D3DSURFACE_DESC desc{};
    bb->GetDesc(&desc);
    if (FAILED(dev->CreateOffscreenPlainSurface(w, h, desc.Format, D3DPOOL_SYSTEMMEM, &sys, nullptr)))
    {
        bb->Release();
        return false;
    }
    if (FAILED(dev->GetRenderTargetData(bb, sys)))
    {
        sys->Release();
        bb->Release();
        return false;
    }
    D3DLOCKED_RECT lr{};
    if (FAILED(sys->LockRect(&lr, nullptr, D3DLOCK_READONLY)))
    {
        sys->Release();
        bb->Release();
        return false;
    }
    outBgra.resize(static_cast<size_t>(w) * h * 4u);
    for (UINT y = 0; y < h; ++y)
    {
        std::memcpy(outBgra.data() + static_cast<size_t>(y) * w * 4u,
                    static_cast<const uint8_t *>(lr.pBits) + static_cast<size_t>(y) * lr.Pitch,
                    static_cast<size_t>(w) * 4u);
    }
    sys->UnlockRect();
    sys->Release();
    bb->Release();
    return true;
}

void CompareImages(const std::vector<uint8_t> &a, const std::vector<uint8_t> &b, uint32_t w, uint32_t h,
                   int &outMaxDiff, double &outMeanDiff, uint32_t &outDiffPixels)
{
    outMaxDiff = 0;
    outDiffPixels = 0;
    uint64_t sum = 0;
    const size_t n = static_cast<size_t>(w) * h;
    for (size_t i = 0; i < n; ++i)
    {
        const int db = std::abs(static_cast<int>(a[i * 4 + 0]) - static_cast<int>(b[i * 4 + 0]));
        const int dg = std::abs(static_cast<int>(a[i * 4 + 1]) - static_cast<int>(b[i * 4 + 1]));
        const int dr = std::abs(static_cast<int>(a[i * 4 + 2]) - static_cast<int>(b[i * 4 + 2]));
        const int m = (std::max)({db, dg, dr});
        if (m > outMaxDiff)
            outMaxDiff = m;
        if (m > 0)
            ++outDiffPixels;
        sum += static_cast<uint64_t>(db + dg + dr);
    }
    outMeanDiff = static_cast<double>(sum) / (static_cast<double>(n) * 3.0);
}

bool TestFactoryAndCaps(IDirect3D9 *d3d)
{
    if (d3d->GetAdapterCount() != 1)
    {
        std::printf("[FAIL] GetAdapterCount != 1\n");
        return false;
    }
    D3DADAPTER_IDENTIFIER9 aid{};
    if (FAILED(d3d->GetAdapterIdentifier(0, 0, &aid)))
        return false;
    D3DDISPLAYMODE curMode{};
    if (FAILED(d3d->GetAdapterDisplayMode(0, &curMode)) || curMode.Width < 640 || curMode.Height < 400)
        return false;

    const UINT modeCount = d3d->GetAdapterModeCount(0, D3DFMT_X8R8G8B8);
    if (modeCount == 0)
        return false;
    bool has640x480 = false;
    for (UINT i = 0; i < modeCount; ++i)
    {
        D3DDISPLAYMODE m{};
        if (FAILED(d3d->EnumAdapterModes(0, D3DFMT_X8R8G8B8, i, &m)))
            return false;
        if (m.Width == 640 && m.Height == 480)
            has640x480 = true;
    }
    if (!has640x480)
    {
        std::printf("[FAIL] Missing 640x480 mode\n");
        return false;
    }

    D3DCAPS9 caps{};
    if (FAILED(d3d->GetDeviceCaps(0, D3DDEVTYPE_HAL, &caps)))
        return false;
    if (!(caps.DevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT))
        return false;
    if (caps.VertexShaderVersion < D3DVS_VERSION(1, 1) || caps.PixelShaderVersion < D3DPS_VERSION(1, 1))
        return false;
    if (FAILED(d3d->CheckDeviceType(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DFMT_X8R8G8B8, TRUE)))
        return false;
    if (SUCCEEDED(d3d->CheckDeviceType(0, D3DDEVTYPE_REF, D3DFMT_X8R8G8B8, D3DFMT_X8R8G8B8, TRUE)))
        return false;
    if (FAILED(
            d3d->CheckDeviceFormat(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8,
                                   D3DUSAGE_DYNAMIC | D3DUSAGE_QUERY_FILTER | D3DUSAGE_QUERY_POSTPIXELSHADER_BLENDING,
                                   D3DRTYPE_TEXTURE, D3DFMT_A8B8G8R8)))
        return false;
    if (FAILED(d3d->CheckDeviceFormat(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, 0, D3DRTYPE_TEXTURE, D3DFMT_A4R4G4B4)))
        return false;
    if (FAILED(d3d->CheckDeviceFormat(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, 0, D3DRTYPE_TEXTURE, D3DFMT_DXT1)))
        return false;
    if (FAILED(d3d->CheckDepthStencilMatch(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DFMT_X8R8G8B8, D3DFMT_D24S8)))
        return false;

    std::printf("[PASS] TestFactoryAndCaps adapter=\"%s\" modes=%u\n", aid.Description, modeCount);
    return true;
}

bool TestLifecycleAndResetContracts(IDirect3D9 *d3d, HWND hwnd)
{
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferWidth = 256;
    pp.BackBufferHeight = 256;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;
    pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    pp.hDeviceWindow = hwnd;

    IDirect3DDevice9 *dev = nullptr;
    if (FAILED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev)) || !dev)
    {
        std::printf("[FAIL] CreateDevice\n");
        return false;
    }

    if (dev->TestCooperativeLevel() != D3D_OK)
    {
        dev->Release();
        return false;
    }

    // Verify D3D.cpp invariant: GetRenderTarget(0) == GetBackBuffer(0,0,MONO)
    IDirect3DSurface9 *rt0 = nullptr;
    IDirect3DSurface9 *bb0 = nullptr;
    if (FAILED(dev->GetRenderTarget(0, &rt0)) || FAILED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb0)))
    {
        dev->Release();
        return false;
    }
    const bool exactPtrMatch = (rt0 == bb0);
    rt0->Release();
    bb0->Release();
    if (!exactPtrMatch)
    {
        std::printf("[FAIL] GetRenderTarget(0) != GetBackBuffer(0, 0)\n");
        dev->Release();
        return false;
    }

    // Verify non-ICF vtable uniqueness on hooked D3D9 slots
    void **vtable = *reinterpret_cast<void ***>(dev);
    std::unordered_set<void *> hookSlots{vtable[16], vtable[17], vtable[42], vtable[61]};
    if (hookSlots.size() != 4)
    {
        std::printf("[FAIL] Hooked vtable slots collided under ICF\n");
        dev->Release();
        return false;
    }

    // Create a MANAGED texture (must survive Reset) and a DEFAULT texture (must block Reset until released)
    IDirect3DTexture9 *managedTex = nullptr;
    IDirect3DTexture9 *defaultTex = nullptr;
    IDirect3DVertexBuffer9 *defaultVb = nullptr;
    if (FAILED(dev->CreateTexture(32, 32, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &managedTex, nullptr)))
    {
        dev->Release();
        return false;
    }
    if (FAILED(dev->CreateTexture(32, 32, 1, D3DUSAGE_DYNAMIC, D3DFMT_A8B8G8R8, D3DPOOL_DEFAULT, &defaultTex, nullptr)))
    {
        dev->Release();
        return false;
    }
    if (FAILED(dev->CreateVertexBuffer(1024, D3DUSAGE_DYNAMIC, D3DFVF_XYZRHW | D3DFVF_DIFFUSE, D3DPOOL_DEFAULT,
                                       &defaultVb, nullptr)))
    {
        dev->Release();
        return false;
    }

    if (dev->Reset(&pp) != D3DERR_INVALIDCALL)
    {
        std::printf("[FAIL] Reset succeeded while D3DPOOL_DEFAULT resources were still alive\n");
        defaultVb->Release();
        defaultTex->Release();
        managedTex->Release();
        dev->Release();
        return false;
    }

    defaultVb->Release();
    defaultTex->Release();

    // Verify multiple resizes succeed cleanly while managed texture lives
    const UINT widths[] = {400, 640, 128, 800, 1024, 1366, 1433, 512, 320, 128};
    const UINT heights[] = {300, 480, 128, 600, 768, 768, 768, 384, 240, 128};
    for (int i = 0; i < 10; ++i)
    {
        pp.BackBufferWidth = widths[i];
        pp.BackBufferHeight = heights[i];
        if (FAILED(dev->Reset(&pp)))
        {
            std::printf("[FAIL] Reset resize %ux%u failed\n", widths[i], heights[i]);
            managedTex->Release();
            dev->Release();
            return false;
        }
        IDirect3DSurface9 *bb = nullptr;
        D3DSURFACE_DESC bd{};
        dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb);
        bb->GetDesc(&bd);
        bb->Release();
        if (bd.Width != widths[i] || bd.Height != heights[i])
        {
            std::printf("[FAIL] Backbuffer size mismatch after Reset\n");
            managedTex->Release();
            dev->Release();
            return false;
        }
    }

    D3DSURFACE_DESC mdesc{};
    if (FAILED(managedTex->GetLevelDesc(0, &mdesc)) || mdesc.Width != 32)
    {
        managedTex->Release();
        dev->Release();
        return false;
    }

    // Verify BeginStateBlock/EndStateBlock, VertexDecl & FVF switching, and Unimplemented slots
    dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    DWORD fvfCheck = 0;
    dev->GetFVF(&fvfCheck);
    if (fvfCheck != (D3DFVF_XYZRHW | D3DFVF_DIFFUSE))
    {
        managedTex->Release();
        dev->Release();
        return false;
    }

    dev->BeginStateBlock();
    dev->SetTexture(0, managedTex);
    dev->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    dev->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    dev->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    IDirect3DStateBlock9 *sb = nullptr;
    if (FAILED(dev->EndStateBlock(&sb)) || !sb)
    {
        managedTex->Release();
        dev->Release();
        return false;
    }

    // Recording must NOT have mutated active device state yet
    DWORD blendActive = 99;
    dev->GetRenderState(D3DRS_ALPHABLENDENABLE, &blendActive);
    if (blendActive != FALSE)
    {
        std::printf("[FAIL] BeginStateBlock leaked state before Apply\n");
        sb->Release();
        managedTex->Release();
        dev->Release();
        return false;
    }
    sb->Apply();
    dev->GetRenderState(D3DRS_ALPHABLENDENABLE, &blendActive);
    if (blendActive != TRUE)
    {
        std::printf("[FAIL] StateBlock Apply did not set ALPHABLENDENABLE\n");
        sb->Release();
        managedTex->Release();
        dev->Release();
        return false;
    }
    sb->Release();

    g_unimplementedHits.clear();
    if (dev->DrawRectPatch(0, nullptr, nullptr) != E_NOTIMPL)
        return false;
    IDirect3DVolumeTexture9 *vol = nullptr;
    if (dev->CreateVolumeTexture(4, 4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &vol, nullptr) != E_NOTIMPL)
        return false;
    if (g_unimplementedHits.size() != 2)
    {
        std::printf("[FAIL] Expected 2 unimplemented slot reports, got %zu\n", g_unimplementedHits.size());
        managedTex->Release();
        dev->Release();
        return false;
    }

    if (!AssertInfoQueueClean(dev, "TestLifecycleAndResetContracts"))
    {
        managedTex->Release();
        dev->Release();
        return false;
    }

    managedTex->Release();
    const ULONG rem = dev->Release();
    if (rem != 0)
    {
        std::printf("[FAIL] Device leaked refs on final Release: rem=%lu\n", rem);
        return false;
    }

    std::printf("[PASS] TestLifecycleAndResetContracts\n");
    return true;
}

bool TestFormatsOffscreenTargetAndStretchRect(IDirect3D9 *d3d, HWND hwnd)
{
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferWidth = 64;
    pp.BackBufferHeight = 64;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;
    pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    pp.hDeviceWindow = hwnd;

    IDirect3DDevice9 *dev = nullptr;
    if (FAILED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev)))
        return false;

    // 1. Test D3DFMT_A4R4G4B4 (used by RF native font system sub_8EDE30)
    IDirect3DTexture9 *a4Tex = nullptr;
    if (FAILED(dev->CreateTexture(4, 4, 1, 0, D3DFMT_A4R4G4B4, D3DPOOL_MANAGED, &a4Tex, nullptr)))
    {
        dev->Release();
        return false;
    }
    D3DLOCKED_RECT lr{};
    if (FAILED(a4Tex->LockRect(0, &lr, nullptr, 0)))
    {
        a4Tex->Release();
        dev->Release();
        return false;
    }
    for (int y = 0; y < 4; ++y)
    {
        uint16_t *row = reinterpret_cast<uint16_t *>(static_cast<uint8_t *>(lr.pBits) + y * lr.Pitch);
        for (int x = 0; x < 4; ++x)
            row[x] = 0xFF0Fu; // A=15,R=15,G=0,B=15 -> magenta
    }
    a4Tex->UnlockRect(0);

    // 2. Test partial LockRect update on DYNAMIC D3DFMT_A8B8G8R8 (ImGui atlas pattern)
    IDirect3DTexture9 *dynTex = nullptr;
    if (FAILED(dev->CreateTexture(8, 8, 1, D3DUSAGE_DYNAMIC, D3DFMT_A8B8G8R8, D3DPOOL_DEFAULT, &dynTex, nullptr)))
    {
        a4Tex->Release();
        dev->Release();
        return false;
    }
    if (SUCCEEDED(dynTex->LockRect(0, &lr, nullptr, 0)))
    {
        std::memset(lr.pBits, 0xFF, 8 * static_cast<size_t>(lr.Pitch));
        dynTex->UnlockRect(0);
    }
    RECT subRect{2, 2, 4, 4};
    if (SUCCEEDED(dynTex->LockRect(0, &lr, &subRect, 0)))
    {
        for (int y = 0; y < 2; ++y)
        {
            uint32_t *row = reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(lr.pBits) + y * lr.Pitch);
            row[0] = 0xFF00FF00u; // ABGR -> pure green
            row[1] = 0xFF00FF00u;
        }
        dynTex->UnlockRect(0);
    }

    // 3. Test D3DFMT_DXT1 block-compressed texture upload
    IDirect3DTexture9 *dxt1Tex = nullptr;
    if (FAILED(dev->CreateTexture(4, 4, 1, 0, D3DFMT_DXT1, D3DPOOL_MANAGED, &dxt1Tex, nullptr)))
    {
        dynTex->Release();
        a4Tex->Release();
        dev->Release();
        return false;
    }
    if (SUCCEEDED(dxt1Tex->LockRect(0, &lr, nullptr, 0)))
    {
        // Pure red (R=31,G=0,B=0 -> 0xF800) with index 0 for all 16 texels
        uint16_t *blk = static_cast<uint16_t *>(lr.pBits);
        blk[0] = 0xF800u;
        blk[1] = 0xF800u;
        blk[2] = 0u;
        blk[3] = 0u;
        dxt1Tex->UnlockRect(0);
    }

    // 4. Offscreen RT + Z-buffer occlusion + StretchRect + GetRenderTargetData
    IDirect3DTexture9 *rtTex = nullptr;
    IDirect3DSurface9 *rtSurf = nullptr;
    IDirect3DSurface9 *rtDsv = nullptr;
    IDirect3DSurface9 *backSurf = nullptr;
    IDirect3DSurface9 *backDsv = nullptr;
    dev->CreateTexture(64, 64, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &rtTex, nullptr);
    rtTex->GetSurfaceLevel(0, &rtSurf);
    dev->CreateDepthStencilSurface(64, 64, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, TRUE, &rtDsv, nullptr);
    dev->GetRenderTarget(0, &backSurf);
    dev->GetDepthStencilSurface(&backDsv);

    dev->SetRenderTarget(0, rtSurf);
    dev->SetDepthStencilSurface(rtDsv);
    dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF102030u, 1.0f, 0);
    dev->BeginScene();
    dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
    dev->SetRenderState(D3DRS_ZENABLE, TRUE);
    dev->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
    dev->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);

    // Draw NEAR green quad (z = 0.25) across top half first, then FAR DXT1 red quad (z = 0.75) across whole target!
    // Z-buffer must keep GREEN in top half and RED in bottom half!
    const Vertex2D nearQuad[4] = {
        {-0.5f, -0.5f, 0.25f, 1.0f, 0xFF00FF00u, 0.0f, 0.0f},
        {63.5f, -0.5f, 0.25f, 1.0f, 0xFF00FF00u, 1.0f, 0.0f},
        {-0.5f, 31.5f, 0.25f, 1.0f, 0xFF00FF00u, 0.0f, 1.0f},
        {63.5f, 31.5f, 0.25f, 1.0f, 0xFF00FF00u, 1.0f, 1.0f},
    };
    const Vertex2D farQuad[4] = {
        {-0.5f, -0.5f, 0.75f, 1.0f, 0xFFFFFFFFu, 0.0f, 0.0f},
        {63.5f, -0.5f, 0.75f, 1.0f, 0xFFFFFFFFu, 1.0f, 0.0f},
        {-0.5f, 63.5f, 0.75f, 1.0f, 0xFFFFFFFFu, 0.0f, 1.0f},
        {63.5f, 63.5f, 0.75f, 1.0f, 0xFFFFFFFFu, 1.0f, 1.0f},
    };
    dev->SetTexture(0, nullptr);
    dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, nearQuad, sizeof(Vertex2D));
    dev->SetTexture(0, dxt1Tex);
    dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, farQuad, sizeof(Vertex2D));

    // Switch back to backbuffer and StretchRect offscreen RT -> backbuffer, plus draw A4R4G4B4 quad at bottom-right
    dev->SetRenderTarget(0, backSurf);
    dev->SetDepthStencilSurface(backDsv);
    dev->StretchRect(rtSurf, nullptr, backSurf, nullptr, D3DTEXF_POINT);

    const Vertex2D a4Quad[4] = {
        {47.5f, 47.5f, 0.0f, 1.0f, 0xFFFFFFFFu, 0.0f, 0.0f},
        {63.5f, 47.5f, 0.0f, 1.0f, 0xFFFFFFFFu, 1.0f, 0.0f},
        {47.5f, 63.5f, 0.0f, 1.0f, 0xFFFFFFFFu, 0.0f, 1.0f},
        {63.5f, 63.5f, 0.0f, 1.0f, 0xFFFFFFFFu, 1.0f, 1.0f},
    };
    dev->SetRenderState(D3DRS_ZENABLE, FALSE);
    dev->SetTexture(0, a4Tex);
    dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, a4Quad, sizeof(Vertex2D));
    dev->EndScene();

    std::vector<uint8_t> pixels;
    uint32_t rw = 0, rh = 0;
    ReadBackBridgeBackBuffer(dev, pixels, rw, rh);

    auto pxAt = [&](uint32_t x, uint32_t y) -> uint32_t
    {
        const size_t idx = (static_cast<size_t>(y) * rw + x) * 4u;
        return static_cast<uint32_t>(pixels[idx + 0]) | (static_cast<uint32_t>(pixels[idx + 1]) << 8u) |
               (static_cast<uint32_t>(pixels[idx + 2]) << 16u) | (0xFFu << 24u);
    };
    const uint32_t topPx = pxAt(10, 10); // Should be Green (occluded far red quad)
    const uint32_t midPx = pxAt(10, 40); // Should be Red (DXT1 far quad visible)
    const uint32_t brPx = pxAt(55, 55);  // Should be Magenta (A4R4G4B4)

    // Test GetRenderTargetData on rtSurf
    IDirect3DSurface9 *offPlain = nullptr;
    dev->CreateOffscreenPlainSurface(64, 64, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &offPlain, nullptr);
    const HRESULT grdHr = dev->GetRenderTargetData(rtSurf, offPlain);
    uint32_t rtReadPx = 0;
    if (SUCCEEDED(grdHr) && SUCCEEDED(offPlain->LockRect(&lr, nullptr, D3DLOCK_READONLY)))
    {
        const uint8_t *p = static_cast<const uint8_t *>(lr.pBits) + 10 * lr.Pitch + 10 * 4;
        rtReadPx = p[0] | (p[1] << 8u) | (p[2] << 16u) | 0xFF000000u;
        offPlain->UnlockRect();
    }

    const bool okInfo = AssertInfoQueueClean(dev, "TestFormatsOffscreenTargetAndStretchRect");
    offPlain->Release();
    backDsv->Release();
    backSurf->Release();
    rtDsv->Release();
    rtSurf->Release();
    rtTex->Release();
    dxt1Tex->Release();
    dynTex->Release();
    a4Tex->Release();
    dev->Release();

    if (!okInfo || topPx != 0xFF00FF00u || midPx != 0xFFFF0000u || brPx != 0xFFFF00FFu || rtReadPx != 0xFF00FF00u)
    {
        std::printf("[FAIL] Pixel mismatch: top=0x%08X mid=0x%08X br=0x%08X rtRead=0x%08X\n", topPx, midPx, brPx,
                    rtReadPx);
        return false;
    }

    std::printf("[PASS] TestFormatsOffscreenTargetAndStretchRect (A4R4G4B4 + DynamicSubRect + DXT1 + OffscreenRT/Z + "
                "StretchRect + GetRTData)\n");
    return true;
}

bool RenderParityScene(IDirect3DDevice9 *dev, UINT w, UINT h, bool isD3D9Ex)
{
    // 1. Create 16x16 checkerboard texture (B8G8R8A8)
    IDirect3DTexture9 *tex = nullptr;
    if (isD3D9Ex)
    {
        IDirect3DTexture9 *sysTex = nullptr;
        if (FAILED(dev->CreateTexture(16, 16, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &sysTex, nullptr)))
            return false;
        if (FAILED(dev->CreateTexture(16, 16, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &tex, nullptr)))
        {
            sysTex->Release();
            return false;
        }
        D3DLOCKED_RECT lr{};
        sysTex->LockRect(0, &lr, nullptr, 0);
        for (int y = 0; y < 16; ++y)
        {
            uint32_t *row = reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(lr.pBits) + y * lr.Pitch);
            for (int x = 0; x < 16; ++x)
                row[x] = (((x / 4) ^ (y / 4)) & 1) ? 0xFFFFFFFFu : 0xFF3399FFu;
        }
        sysTex->UnlockRect(0);
        dev->UpdateTexture(sysTex, tex);
        sysTex->Release();
    }
    else
    {
        if (FAILED(dev->CreateTexture(16, 16, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex, nullptr)))
            return false;
        D3DLOCKED_RECT lr{};
        tex->LockRect(0, &lr, nullptr, 0);
        for (int y = 0; y < 16; ++y)
        {
            uint32_t *row = reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(lr.pBits) + y * lr.Pitch);
            for (int x = 0; x < 16; ++x)
                row[x] = (((x / 4) ^ (y / 4)) & 1) ? 0xFFFFFFFFu : 0xFF3399FFu;
        }
        tex->UnlockRect(0);
    }

    // 2. Indexed 3D mesh (2 colored lit quads forming intersecting geometry + VB/IB + StateBlock + Scissor)
    IDirect3DVertexBuffer9 *vb = nullptr;
    IDirect3DIndexBuffer9 *ib = nullptr;
    if (FAILED(dev->CreateVertexBuffer(sizeof(Vertex3D) * 4, D3DUSAGE_WRITEONLY,
                                       D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1, D3DPOOL_DEFAULT, &vb,
                                       nullptr)))
    {
        tex->Release();
        return false;
    }
    if (FAILED(dev->CreateIndexBuffer(sizeof(uint16_t) * 6, D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_DEFAULT, &ib,
                                      nullptr)))
    {
        vb->Release();
        tex->Release();
        return false;
    }
    Vertex3D *vPtr = nullptr;
    vb->Lock(0, 0, reinterpret_cast<void **>(&vPtr), 0);
    vPtr[0] = {-1.0f, 1.0f, 0.0f, 0.0f, 0.0f, -1.0f, 0xFFFF8080u, 0.0f, 0.0f};
    vPtr[1] = {1.0f, 1.0f, 0.0f, 0.0f, 0.0f, -1.0f, 0xFF80FF80u, 1.0f, 0.0f};
    vPtr[2] = {-1.0f, -1.0f, 0.0f, 0.0f, 0.0f, -1.0f, 0xFF8080FFu, 0.0f, 1.0f};
    vPtr[3] = {1.0f, -1.0f, 0.0f, 0.0f, 0.0f, -1.0f, 0xFFFFFFFFu, 1.0f, 1.0f};
    vb->Unlock();

    uint16_t *iPtr = nullptr;
    ib->Lock(0, 0, reinterpret_cast<void **>(&iPtr), 0);
    iPtr[0] = 0;
    iPtr[1] = 1;
    iPtr[2] = 2;
    iPtr[3] = 1;
    iPtr[4] = 3;
    iPtr[5] = 2;
    ib->Unlock();

    dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF1A1C22u, 1.0f, 0);
    dev->BeginScene();

    D3DVIEWPORT9 vp{0, 0, w, h, 0.0f, 1.0f};
    dev->SetViewport(&vp);

    const D3DMATRIX world = MakeRotationY(0.35f);
    const D3DMATRIX view = MakeLookAtLH(0.0f, 0.0f, -3.0f, 0.0f, 0.0f, 0.0f);
    const D3DMATRIX proj =
        MakePerspectiveLH(3.14159265f * 0.25f, static_cast<float>(w) / static_cast<float>(h), 0.5f, 100.0f);
    dev->SetTransform(D3DTS_WORLD, &world);
    dev->SetTransform(D3DTS_VIEW, &view);
    dev->SetTransform(D3DTS_PROJECTION, &proj);

    D3DMATERIAL9 mat{};
    mat.Diffuse = {1.0f, 1.0f, 1.0f, 1.0f};
    mat.Ambient = {0.2f, 0.2f, 0.2f, 1.0f};
    dev->SetMaterial(&mat);
    D3DLIGHT9 light{};
    light.Type = D3DLIGHT_DIRECTIONAL;
    light.Diffuse = {1.0f, 0.95f, 0.9f, 1.0f};
    light.Ambient = {0.2f, 0.2f, 0.2f, 1.0f};
    light.Direction = {0.0f, 0.0f, 1.0f};
    dev->SetLight(0, &light);
    dev->LightEnable(0, TRUE);
    dev->SetRenderState(D3DRS_LIGHTING, TRUE);
    dev->SetRenderState(D3DRS_AMBIENT, 0xFF202020u);
    dev->SetRenderState(D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1);
    dev->SetRenderState(D3DRS_AMBIENTMATERIALSOURCE, D3DMCS_COLOR1);
    dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    dev->SetRenderState(D3DRS_ZENABLE, TRUE);
    dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);

    dev->SetTexture(0, tex);
    dev->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
    dev->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
    dev->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    dev->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    dev->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    dev->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);

    dev->SetStreamSource(0, vb, 0, sizeof(Vertex3D));
    dev->SetIndices(ib);
    dev->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1);

    // Emulate ImGui StateBlock save/restore mid-scene around scissored 2D UI triangle fan
    IDirect3DStateBlock9 *sb = nullptr;
    dev->CreateStateBlock(D3DSBT_ALL, &sb);
    sb->Capture();

    dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, 4, 0, 2);

    // Draw scissored UI TriangleFan (bottom-left) via DrawPrimitiveUP
    dev->SetRenderState(D3DRS_ZENABLE, FALSE);
    dev->SetRenderState(D3DRS_LIGHTING, FALSE);
    dev->SetRenderState(D3DRS_SCISSORTESTENABLE, TRUE);
    RECT sc{8, static_cast<LONG>(h) - 48, 80, static_cast<LONG>(h) - 8};
    dev->SetScissorRect(&sc);
    dev->SetTexture(0, nullptr);
    dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
    const Vertex2D uiFan[4] = {
        {-0.5f, static_cast<float>(h) - 64.5f, 0.0f, 1.0f, 0xFFFFD040u, 0.0f, 0.0f},
        {95.5f, static_cast<float>(h) - 64.5f, 0.0f, 1.0f, 0xFFFFD040u, 1.0f, 0.0f},
        {95.5f, static_cast<float>(h) - 0.5f, 0.0f, 1.0f, 0xFF40D0FFu, 1.0f, 1.0f},
        {-0.5f, static_cast<float>(h) - 0.5f, 0.0f, 1.0f, 0xFF40D0FFu, 0.0f, 1.0f},
    };
    dev->DrawPrimitiveUP(D3DPT_TRIANGLEFAN, 2, uiFan, sizeof(Vertex2D));

    sb->Apply();
    sb->Release();

    dev->EndScene();
    ib->Release();
    vb->Release();
    tex->Release();
    return true;
}

bool TestD3D9ExParity3DAndUI(IDirect3D9 *bridgeD3D, HWND bridgeHwnd, HWND refHwnd)
{
    const UINT w = 256, h = 256;

    IDirect3D9Ex *d3d9Ex = nullptr;
    if (FAILED(Direct3DCreate9Ex(D3D_SDK_VERSION, &d3d9Ex)) || !d3d9Ex)
    {
        std::printf("[WARN] Direct3DCreate9Ex unavailable in environment, skipping HW parity diff\n");
        return true;
    }

    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferWidth = w;
    pp.BackBufferHeight = h;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;
    pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;

    IDirect3DDevice9Ex *refDev = nullptr;
    pp.hDeviceWindow = refHwnd;
    if (FAILED(d3d9Ex->CreateDeviceEx(0, D3DDEVTYPE_HAL, refHwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, nullptr,
                                      &refDev)))
    {
        d3d9Ex->Release();
        std::printf("[WARN] CreateDeviceEx HW failed, skipping HW parity diff\n");
        return true;
    }

    IDirect3DDevice9 *bridgeDev = nullptr;
    pp.hDeviceWindow = bridgeHwnd;
    if (FAILED(bridgeD3D->CreateDevice(0, D3DDEVTYPE_HAL, bridgeHwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp,
                                       &bridgeDev)))
    {
        refDev->Release();
        d3d9Ex->Release();
        return false;
    }

    const bool okRef = RenderParityScene(refDev, w, h, true);
    const bool okBridge = RenderParityScene(bridgeDev, w, h, false);
    if (!okRef || !okBridge)
    {
        bridgeDev->Release();
        refDev->Release();
        d3d9Ex->Release();
        return false;
    }

    std::vector<uint8_t> refPixels, bridgePixels;
    uint32_t bw = 0, bh = 0;
    const bool rbRef = ReadBackD3D9BackBuffer(refDev, w, h, refPixels);
    const bool rbBridge = ReadBackBridgeBackBuffer(bridgeDev, bridgePixels, bw, bh);
    const bool okQueue = AssertInfoQueueClean(bridgeDev, "TestD3D9ExParity3DAndUI");

    bridgeDev->Release();
    refDev->Release();
    d3d9Ex->Release();

    if (!rbRef || !rbBridge || !okQueue || bw != w || bh != h)
        return false;

    int maxDiff = 0;
    double meanDiff = 0.0;
    uint32_t diffPixels = 0;
    CompareImages(refPixels, bridgePixels, w, h, maxDiff, meanDiff, diffPixels);
    std::printf("[INFO] 3D+UI Parity vs HW D3D9Ex (%ux%u): maxRgbDiff=%d meanDiff=%.4f diffPixels=%u/%u\n", w, h,
                maxDiff, meanDiff, diffPixels, w * h);
    auto sampleAt = [&](const std::vector<uint8_t> &buf, uint32_t x, uint32_t y) -> uint32_t
    {
        const size_t idx = (static_cast<size_t>(y) * w + x) * 4u;
        return static_cast<uint32_t>(buf[idx + 0]) | (static_cast<uint32_t>(buf[idx + 1]) << 8u) |
               (static_cast<uint32_t>(buf[idx + 2]) << 16u) | (static_cast<uint32_t>(buf[idx + 3]) << 24u);
    };
    std::printf("[INFO]   bg(5,5): ref=0x%08X bridge=0x%08X\n", sampleAt(refPixels, 5, 5),
                sampleAt(bridgePixels, 5, 5));
    std::printf("[INFO]   center(128,128): ref=0x%08X bridge=0x%08X\n", sampleAt(refPixels, 128, 128),
                sampleAt(bridgePixels, 128, 128));
    std::printf("[INFO]   ui(20,230): ref=0x%08X bridge=0x%08X\n", sampleAt(refPixels, 20, 230),
                sampleAt(bridgePixels, 20, 230));
    std::printf("[INFO]   uiScissorOut(2,230): ref=0x%08X bridge=0x%08X\n", sampleAt(refPixels, 2, 230),
                sampleAt(bridgePixels, 2, 230));
    uint32_t bigCount = 0;
    for (uint32_t y = 0; y < h && bigCount < 8; ++y)
    {
        for (uint32_t x = 0; x < w && bigCount < 8; ++x)
        {
            const uint32_t a = sampleAt(refPixels, x, y);
            const uint32_t b = sampleAt(bridgePixels, x, y);
            const int m =
                (std::max)({std::abs(static_cast<int>(a & 0xFF) - static_cast<int>(b & 0xFF)),
                            std::abs(static_cast<int>((a >> 8) & 0xFF) - static_cast<int>((b >> 8) & 0xFF)),
                            std::abs(static_cast<int>((a >> 16) & 0xFF) - static_cast<int>((b >> 16) & 0xFF))});
            if (m > 16)
            {
                std::printf("[INFO]   bigdiff(%u,%u): ref=0x%08X bridge=0x%08X diff=%d\n", x, y, a, b, m);
                ++bigCount;
            }
        }
    }

    // Tighten threshold: verified 0 diff on AMD Radeon(TM) Graphics hardware
    if (meanDiff > 0.25 || maxDiff > 16)
    {
        std::printf("[FAIL] Parity deviation exceeds threshold!\n");
        return false;
    }

    std::printf("[PASS] TestD3D9ExParity3DAndUI\n");
    return true;
}

bool RenderExtendedFeatureScene(IDirect3DDevice9 *dev, UINT w, UINT h, bool isD3D9Ex)
{
    // Vertex format WITHOUT diffuse color (XYZ | NORMAL | TEX0 | TEX1) to verify SetMaterial fallback parity,
    // plus BaseVertexIndex != 0, StateBlock restoring VertexDecl after SetFVF, Fog, AlphaTest, and sub-viewport.
    struct MeshVert
    {
        float x, y, z;
        float nx, ny, nz;
        float u0, v0;
        float u1, v1;
    };
    static const D3DVERTEXELEMENT9 kDecl[] = {
        {0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
        {0, 12, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_NORMAL, 0},
        {0, 24, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
        {0, 32, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 1},
        D3DDECL_END()};
    IDirect3DVertexDeclaration9 *decl = nullptr;
    if (FAILED(dev->CreateVertexDeclaration(kDecl, &decl)))
        return false;

    // 4x4 alpha-mask texture (left half opaque 255, right half alpha 64) + second tint texture
    IDirect3DTexture9 *tex0 = nullptr;
    IDirect3DTexture9 *tex1 = nullptr;
    const auto makeTex = [&](IDirect3DTexture9 **outTex, bool checkerAlpha) -> bool
    {
        IDirect3DTexture9 *src = nullptr;
        IDirect3DTexture9 *dst = nullptr;
        if (isD3D9Ex)
        {
            if (FAILED(dev->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &src, nullptr)))
                return false;
            if (FAILED(dev->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &dst, nullptr)))
            {
                src->Release();
                return false;
            }
        }
        else
        {
            if (FAILED(dev->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &dst, nullptr)))
                return false;
            src = dst;
        }
        D3DLOCKED_RECT lr{};
        src->LockRect(0, &lr, nullptr, 0);
        for (int y = 0; y < 4; ++y)
        {
            uint32_t *row = reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(lr.pBits) + y * lr.Pitch);
            for (int x = 0; x < 4; ++x)
            {
                if (checkerAlpha)
                    row[x] = (x < 2) ? 0xFFFFFFFFu : 0x40FFFFFFu;
                else
                    row[x] = (y < 2) ? 0xFF80C0FFu : 0xFFFFC080u;
            }
        }
        src->UnlockRect(0);
        if (isD3D9Ex)
        {
            dev->UpdateTexture(src, dst);
            src->Release();
        }
        *outTex = dst;
        return true;
    };
    if (!makeTex(&tex0, true) || !makeTex(&tex1, false))
    {
        if (tex0)
            tex0->Release();
        decl->Release();
        return false;
    }

    // 6 vertices in VB; indices reference vertices 2..5 via BaseVertexIndex = 2!
    IDirect3DVertexBuffer9 *vb = nullptr;
    IDirect3DIndexBuffer9 *ib = nullptr;
    dev->CreateVertexBuffer(sizeof(MeshVert) * 6, D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &vb, nullptr);
    dev->CreateIndexBuffer(sizeof(uint16_t) * 6, D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_DEFAULT, &ib, nullptr);
    MeshVert *vp = nullptr;
    vb->Lock(0, 0, reinterpret_cast<void **>(&vp), 0);
    std::memset(vp, 0, sizeof(MeshVert) * 6);
    vp[2] = {-1.0f, 1.0f, 0.5f, 0.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    vp[3] = {1.0f, 1.0f, 0.5f, 0.0f, 0.0f, -1.0f, 1.0f, 0.0f, 1.0f, 0.0f};
    vp[4] = {-1.0f, -1.0f, 0.5f, 0.0f, 0.0f, -1.0f, 0.0f, 1.0f, 0.0f, 1.0f};
    vp[5] = {1.0f, -1.0f, 0.5f, 0.0f, 0.0f, -1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    vb->Unlock();
    uint16_t *ip = nullptr;
    ib->Lock(0, 0, reinterpret_cast<void **>(&ip), 0);
    ip[0] = 0;
    ip[1] = 1;
    ip[2] = 2;
    ip[3] = 1;
    ip[4] = 3;
    ip[5] = 2;
    ib->Unlock();

    dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF202530u, 1.0f, 0);
    dev->BeginScene();

    D3DVIEWPORT9 subVp{16, 16, w - 32, h - 32, 0.0f, 1.0f};
    dev->SetViewport(&subVp);
    const D3DMATRIX id = Synaptix::Client::Renderer::MakeIdentityD3DMatrix();
    const D3DMATRIX view = MakeLookAtLH(0.0f, 0.0f, -3.0f, 0.0f, 0.0f, 0.0f);
    const D3DMATRIX proj = MakePerspectiveLH(3.14159265f * 0.25f, 1.0f, 0.5f, 100.0f);
    dev->SetTransform(D3DTS_WORLD, &id);
    dev->SetTransform(D3DTS_VIEW, &view);
    dev->SetTransform(D3DTS_PROJECTION, &proj);

    D3DMATERIAL9 mat{};
    mat.Diffuse = {0.9f, 0.5f, 0.3f, 1.0f};
    mat.Ambient = {0.4f, 0.4f, 0.4f, 1.0f};
    dev->SetMaterial(&mat);
    D3DLIGHT9 light{};
    light.Type = D3DLIGHT_DIRECTIONAL;
    light.Diffuse = {1.0f, 1.0f, 1.0f, 1.0f};
    light.Direction = {0.0f, 0.0f, 1.0f};
    dev->SetLight(0, &light);
    dev->LightEnable(0, TRUE);
    dev->SetRenderState(D3DRS_LIGHTING, TRUE);
    dev->SetRenderState(D3DRS_AMBIENT, 0xFF303030u);
    dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    dev->SetRenderState(D3DRS_ALPHATESTENABLE, TRUE);
    dev->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATER);
    dev->SetRenderState(D3DRS_ALPHAREF, 128);

    // Linear Fog
    float fogStart = 2.0f, fogEnd = 6.0f;
    dev->SetRenderState(D3DRS_FOGENABLE, TRUE);
    dev->SetRenderState(D3DRS_FOGCOLOR, 0xFF405060u);
    dev->SetRenderState(D3DRS_FOGVERTEXMODE, D3DFOG_LINEAR);
    dev->SetRenderState(D3DRS_FOGSTART, *reinterpret_cast<DWORD *>(&fogStart));
    dev->SetRenderState(D3DRS_FOGEND, *reinterpret_cast<DWORD *>(&fogEnd));

    // Multi-stage combine: stage0 = tex0 * diffuse, stage1 = stage0 * tex1
    dev->SetTexture(0, tex0);
    dev->SetTexture(1, tex1);
    dev->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
    dev->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
    dev->SetSamplerState(1, D3DSAMP_MINFILTER, D3DTEXF_POINT);
    dev->SetSamplerState(1, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
    dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    dev->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    dev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    dev->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_MODULATE);
    dev->SetTextureStageState(1, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    dev->SetTextureStageState(1, D3DTSS_COLORARG2, D3DTA_CURRENT);
    dev->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    dev->SetTextureStageState(1, D3DTSS_ALPHAARG1, D3DTA_CURRENT);
    dev->SetTextureStageState(2, D3DTSS_COLOROP, D3DTOP_DISABLE);

    dev->SetVertexDeclaration(decl);
    dev->SetStreamSource(0, vb, 0, sizeof(MeshVert));
    dev->SetIndices(ib);

    // StateBlock save -> switch to FVF -> restore VertexDecl via Apply -> draw!
    IDirect3DStateBlock9 *sb = nullptr;
    dev->CreateStateBlock(D3DSBT_ALL, &sb);
    sb->Capture();
    dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    sb->Apply();
    sb->Release();

    IDirect3DVertexDeclaration9 *checkDecl = nullptr;
    dev->GetVertexDeclaration(&checkDecl);
    const bool declRestored = (checkDecl == decl);
    if (checkDecl)
        checkDecl->Release();
    if (!declRestored)
    {
        dev->EndScene();
        ib->Release();
        vb->Release();
        tex1->Release();
        tex0->Release();
        decl->Release();
        return false;
    }

    dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 2, 0, 4, 0, 2);

    dev->EndScene();
    ib->Release();
    vb->Release();
    tex1->Release();
    tex0->Release();
    decl->Release();
    return true;
}

bool TestVertexDeclMultiStageFogAlphaAndSubViewport(IDirect3D9 *bridgeD3D, HWND bridgeHwnd, HWND refHwnd)
{
    const UINT w = 128, h = 128;
    IDirect3D9Ex *d3d9Ex = nullptr;
    if (FAILED(Direct3DCreate9Ex(D3D_SDK_VERSION, &d3d9Ex)) || !d3d9Ex)
        return true;

    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferWidth = w;
    pp.BackBufferHeight = h;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;
    pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;

    IDirect3DDevice9Ex *refDev = nullptr;
    pp.hDeviceWindow = refHwnd;
    if (FAILED(d3d9Ex->CreateDeviceEx(0, D3DDEVTYPE_HAL, refHwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, nullptr,
                                      &refDev)))
    {
        d3d9Ex->Release();
        return true;
    }

    IDirect3DDevice9 *bridgeDev = nullptr;
    pp.hDeviceWindow = bridgeHwnd;
    if (FAILED(bridgeD3D->CreateDevice(0, D3DDEVTYPE_HAL, bridgeHwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp,
                                       &bridgeDev)))
    {
        refDev->Release();
        d3d9Ex->Release();
        return false;
    }

    const bool okRef = RenderExtendedFeatureScene(refDev, w, h, true);
    const bool okBridge = RenderExtendedFeatureScene(bridgeDev, w, h, false);
    std::vector<uint8_t> refPx, bridgePx;
    uint32_t bw = 0, bh = 0;
    const bool rbRef = okRef && ReadBackD3D9BackBuffer(refDev, w, h, refPx);
    const bool rbBridge = okBridge && ReadBackBridgeBackBuffer(bridgeDev, bridgePx, bw, bh);
    const bool okQueue = AssertInfoQueueClean(bridgeDev, "TestVertexDeclMultiStageFogAlphaAndSubViewport");

    bridgeDev->Release();
    refDev->Release();
    d3d9Ex->Release();
    if (!rbRef || !rbBridge || !okQueue)
        return false;

    int maxDiff = 0;
    double meanDiff = 0.0;
    uint32_t diffPixels = 0;
    CompareImages(refPx, bridgePx, w, h, maxDiff, meanDiff, diffPixels);

    int outsideSeamMaxDiff = 0;
    uint32_t outsideSeamDiffPixels = 0;
    for (uint32_t y = 0; y < h; ++y)
    {
        for (uint32_t x = 0; x < w; ++x)
        {
            // Exact u=0.5 / v=0.5 POINT-sampling seams differ by 1px row/col due to D3D9 vs D3D11 tie-breaking.
            if (x == w / 2 || y == h / 2)
                continue;
            const size_t idx = (static_cast<size_t>(y) * w + x) * 4u;
            const int db = std::abs(static_cast<int>(refPx[idx + 0]) - static_cast<int>(bridgePx[idx + 0]));
            const int dg = std::abs(static_cast<int>(refPx[idx + 1]) - static_cast<int>(bridgePx[idx + 1]));
            const int dr = std::abs(static_cast<int>(refPx[idx + 2]) - static_cast<int>(bridgePx[idx + 2]));
            const int m = (std::max)({db, dg, dr});
            if (m > outsideSeamMaxDiff)
                outsideSeamMaxDiff = m;
            if (m > 0)
                ++outsideSeamDiffPixels;
        }
    }
    std::printf("[INFO] VertexDecl+Mat+MultiStage+AlphaTest+Fog+SubVP Parity (%ux%u): maxRgbDiff=%d meanDiff=%.4f "
                "diffPixels=%u/%u outsideSeamMaxDiff=%d outsideSeamDiffPixels=%u\n",
                w, h, maxDiff, meanDiff, diffPixels, w * h, outsideSeamMaxDiff, outsideSeamDiffPixels);
    if (outsideSeamMaxDiff > 2 || outsideSeamDiffPixels > 0 || meanDiff > 0.5)
    {
        std::printf("[FAIL] Extended fixed-function parity failed outside POINT uv=0.5 seams!\n");
        return false;
    }
    std::printf("[PASS] TestVertexDeclMultiStageFogAlphaAndSubViewport\n");
    return true;
}

bool CompileD3D9Bytecode(const char *hlsl, const char *target, std::vector<DWORD> &outTokens)
{
    ID3DBlob *code = nullptr;
    ID3DBlob *errs = nullptr;
    const HRESULT hr =
        D3DCompile(hlsl, std::strlen(hlsl), "ParityShader", nullptr, nullptr, "main", target, 0, 0, &code, &errs);
    if (FAILED(hr) || !code)
    {
        if (errs)
        {
            std::printf("[FAIL] D3DCompile(%s) failed: %.*s\n", target, static_cast<int>(errs->GetBufferSize()),
                        static_cast<const char *>(errs->GetBufferPointer()));
            errs->Release();
        }
        if (code)
            code->Release();
        return false;
    }
    if (errs)
        errs->Release();
    const size_t dwCount = code->GetBufferSize() / sizeof(DWORD);
    outTokens.resize(dwCount);
    std::memcpy(outTokens.data(), code->GetBufferPointer(), dwCount * sizeof(DWORD));
    code->Release();
    return dwCount >= 2;
}

bool RenderProgrammableParityScene(IDirect3DDevice9 *dev, UINT w, UINT h, bool isD3D9Ex)
{
    // Reproduces RF Online character rendering:
    // Pass 1: 64-byte vertex decl with SHORT4 BLENDINDICES + FLOAT3 BLENDWEIGHT + matWorld[0..3] @ c100
    //         via SetVertexShaderConstantF ONLY (no SetTransform!) + SetVertexShader(vs_2_0) + SetPixelShader(nullptr)
    // Pass 2: vs_2_0 + ps_3_0 using s0 and s4 (stage 4!), dp2add, cmp, and SetPixelShaderConstantF @ c15
    struct SkinnedVertex
    {
        float x, y, z;
        float w0, w1, w2;
        int16_t b0, b1, b2, b3;
        float nx, ny, nz;
        float u, v;
        float tx, ty, tz;
    };
    static_assert(sizeof(SkinnedVertex) == 64, "SkinnedVertex must match 64-byte character vertex");

    static const D3DVERTEXELEMENT9 kSkinnedDecl[] = {
        {0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
        {0, 12, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_BLENDWEIGHT, 0},
        {0, 24, D3DDECLTYPE_SHORT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_BLENDINDICES, 0},
        {0, 32, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_NORMAL, 0},
        {0, 44, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
        {0, 52, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TANGENT, 0},
        D3DDECL_END()};

    const char *kSkinVsHlsl = R"(
struct VS_INPUT {
    float3 Position     : POSITION;
    float3 BlendWeight  : BLENDWEIGHT;
    int4   BlendIndices : BLENDINDICES;
    float3 Normal       : NORMAL0;
    float2 Tex0         : TEXCOORD0;
    float3 Tangent      : TANGENT;
};
struct VS_OUTPUT {
    float4 Position : POSITION;
    float4 Color    : COLOR0;
    float2 UV0      : TEXCOORD0;
    float2 UV1      : TEXCOORD1;
};
row_major float4x4 matProj     : register(c2);
row_major float4x4 matView     : register(c6);
row_major float4x4 matWorld[4] : register(c100);
float4 LightDir : register(c10);
float4 k_d      : register(c18);
float4 k_a      : register(c19);

VS_OUTPUT main(const VS_INPUT Input) {
    VS_OUTPUT Out = (VS_OUTPUT)0;
    float4 pos1 = float4(Input.Position, 1.0f);
    float lastW = 1.0f - dot(Input.BlendWeight, 1.0f);
    float4 vPos =
        mul(pos1, matWorld[Input.BlendIndices.x]) * Input.BlendWeight.x +
        mul(pos1, matWorld[Input.BlendIndices.y]) * Input.BlendWeight.y +
        mul(pos1, matWorld[Input.BlendIndices.z]) * Input.BlendWeight.z +
        mul(pos1, matWorld[Input.BlendIndices.w]) * lastW;
    float3 vNrm =
        mul(Input.Normal, (float3x3)matWorld[Input.BlendIndices.x]) * Input.BlendWeight.x +
        mul(Input.Normal, (float3x3)matWorld[Input.BlendIndices.y]) * Input.BlendWeight.y +
        mul(Input.Normal, (float3x3)matWorld[Input.BlendIndices.z]) * Input.BlendWeight.z +
        mul(Input.Normal, (float3x3)matWorld[Input.BlendIndices.w]) * lastW;
    vNrm = normalize(vNrm);
    Out.Position = mul(mul(vPos, matView), matProj);
    Out.Color.xyz = k_a.xyz + k_d.xyz * max(0.1f, dot(vNrm, normalize(-LightDir.xyz)));
    Out.Color.a = k_d.a;
    Out.UV0 = Input.Tex0;
    Out.UV1 = Input.Tex0;
    return Out;
}
)";

    const char *kBumpPsHlsl = R"(
sampler2D DecalSamp : register(s0);
sampler2D NormSamp  : register(s4);
float4 TintColor    : register(c15);
struct PS_IN {
    float4 Diffuse : COLOR0;
    float2 UV0     : TEXCOORD0;
};
float4 main(const PS_IN i) : COLOR0 {
    float4 tex0 = tex2D(DecalSamp, i.UV0);
    float4 nrm4 = tex2D(NormSamp, i.UV0);
    float3 n = float3(2.0f * nrm4.xy - 1.0f, 0.0f);
    n.z = sqrt(max(0.0f, 1.0f - dot(n.xy, n.xy)));
    float ndl = dot(n, float3(0.0f, 0.0f, 1.0f));
    float3 col = (ndl >= 0.5f) ? (tex0.rgb * TintColor.rgb) : (tex0.rgb * 0.5f);
    return float4(saturate(col * i.Diffuse.rgb), 1.0f);
}
)";

    std::vector<DWORD> vsTokens, psTokens, vs3Tokens, ps3Tokens;
    if (!CompileD3D9Bytecode(kSkinVsHlsl, "vs_2_0", vsTokens) ||
        !CompileD3D9Bytecode(kBumpPsHlsl, "ps_2_0", psTokens) ||
        !CompileD3D9Bytecode(kSkinVsHlsl, "vs_3_0", vs3Tokens) ||
        !CompileD3D9Bytecode(kBumpPsHlsl, "ps_3_0", ps3Tokens))
    {
        return false;
    }

    IDirect3DVertexDeclaration9 *decl = nullptr;
    IDirect3DVertexShader9 *vs = nullptr;
    IDirect3DPixelShader9 *ps = nullptr;
    IDirect3DVertexShader9 *vs3 = nullptr;
    IDirect3DPixelShader9 *ps3 = nullptr;
    if (FAILED(dev->CreateVertexDeclaration(kSkinnedDecl, &decl)) ||
        FAILED(dev->CreateVertexShader(vsTokens.data(), &vs)) || FAILED(dev->CreatePixelShader(psTokens.data(), &ps)) ||
        FAILED(dev->CreateVertexShader(vs3Tokens.data(), &vs3)) ||
        FAILED(dev->CreatePixelShader(ps3Tokens.data(), &ps3)))
    {
        if (decl)
            decl->Release();
        if (vs)
            vs->Release();
        if (ps)
            ps->Release();
        if (vs3)
            vs3->Release();
        if (ps3)
            ps3->Release();
        return false;
    }

    auto makeSolidTex = [&](uint32_t c0, uint32_t c1) -> IDirect3DTexture9 *
    {
        IDirect3DTexture9 *src = nullptr;
        IDirect3DTexture9 *dst = nullptr;
        if (isD3D9Ex)
        {
            if (FAILED(dev->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &src, nullptr)))
                return nullptr;
            if (FAILED(dev->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &dst, nullptr)))
            {
                src->Release();
                return nullptr;
            }
        }
        else
        {
            if (FAILED(dev->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &dst, nullptr)))
                return nullptr;
            src = dst;
        }
        D3DLOCKED_RECT lr{};
        src->LockRect(0, &lr, nullptr, 0);
        for (int y = 0; y < 4; ++y)
        {
            uint32_t *row = reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(lr.pBits) + y * lr.Pitch);
            for (int x = 0; x < 4; ++x)
                row[x] = (x < 2) ? c0 : c1;
        }
        src->UnlockRect(0);
        if (isD3D9Ex)
        {
            dev->UpdateTexture(src, dst);
            src->Release();
        }
        return dst;
    };

    IDirect3DTexture9 *texDecal = makeSolidTex(0xFFFF8040u, 0xFF40C0FFu);
    IDirect3DTexture9 *texNorm =
        makeSolidTex(0xFF8080FFu, 0xFFF0F0FFu); // left: flat normal, right: tilted normal (cmp branch)

    // Deliberately leave SetTransform(WORLD/VIEW/PROJ) as Identity so only VS constants position the mesh!
    const D3DMATRIX id = Synaptix::Client::Renderer::MakeIdentityD3DMatrix();
    dev->SetTransform(D3DTS_WORLD, &id);
    dev->SetTransform(D3DTS_VIEW, &id);
    dev->SetTransform(D3DTS_PROJECTION, &id);

    const D3DMATRIX view = MakeLookAtLH(0.0f, 0.0f, -4.0f, 0.0f, 0.0f, 0.0f);
    const D3DMATRIX proj =
        MakePerspectiveLH(3.14159265f * 0.25f, static_cast<float>(w) / static_cast<float>(h), 0.5f, 100.0f);
    D3DMATRIX bone0 = MakeRotationY(0.25f);
    bone0._41 = -0.55f;
    bone0._42 = 0.45f;
    D3DMATRIX bone1 = Synaptix::Client::Renderer::MakeIdentityD3DMatrix();
    bone1._41 = 0.55f;
    bone1._42 = 0.45f;
    D3DMATRIX bone2 = Synaptix::Client::Renderer::MakeIdentityD3DMatrix();
    bone2._41 = 0.0f;
    bone2._42 = -0.55f;

    const float lightDir[4] = {0.0f, 0.0f, 1.0f, 0.0f};
    const float kd[4] = {0.8f, 0.8f, 0.8f, 1.0f};
    const float ka[4] = {0.15f, 0.15f, 0.15f, 1.0f};
    const float psTint[4] = {0.5f, 1.0f, 0.75f, 1.0f};

    dev->SetVertexShaderConstantF(2, &proj._11, 4);
    dev->SetVertexShaderConstantF(6, &view._11, 4);
    dev->SetVertexShaderConstantF(10, lightDir, 1);
    dev->SetVertexShaderConstantF(18, kd, 1);
    dev->SetVertexShaderConstantF(19, ka, 1);
    dev->SetVertexShaderConstantF(100, &bone0._11, 4);
    dev->SetVertexShaderConstantF(104, &bone1._11, 4);
    dev->SetVertexShaderConstantF(108, &bone2._11, 4);
    dev->SetPixelShaderConstantF(15, psTint, 1);

    // 12 vertices across 3 quads using bone 0/1/2 in a single managed VB
    IDirect3DVertexBuffer9 *vb = nullptr;
    IDirect3DIndexBuffer9 *ib = nullptr;
    const D3DPOOL pool = isD3D9Ex ? D3DPOOL_DEFAULT : D3DPOOL_MANAGED;
    if (FAILED(dev->CreateVertexBuffer(sizeof(SkinnedVertex) * 12, D3DUSAGE_WRITEONLY, 0, pool, &vb, nullptr)) ||
        FAILED(dev->CreateIndexBuffer(sizeof(uint16_t) * 18, D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, pool, &ib, nullptr)))
    {
        if (vb)
            vb->Release();
        if (ib)
            ib->Release();
        texDecal->Release();
        texNorm->Release();
        decl->Release();
        vs->Release();
        ps->Release();
        vs3->Release();
        ps3->Release();
        return false;
    }

    SkinnedVertex *vp = nullptr;
    vb->Lock(0, 0, reinterpret_cast<void **>(&vp), 0);
    vp[0] = {-0.40f, 0.40f, 0.0f, 0.7f, 0.3f, 0.0f, 0, 1, 0, 0, 0, 0, -1, 0.12f, 0.25f, 1, 0, 0};
    vp[1] = {0.40f, 0.40f, 0.0f, 0.7f, 0.3f, 0.0f, 0, 1, 0, 0, 0, 0, -1, 0.87f, 0.25f, 1, 0, 0};
    vp[2] = {-0.40f, -0.40f, 0.0f, 0.7f, 0.3f, 0.0f, 0, 1, 0, 0, 0, 0, -1, 0.12f, 0.75f, 1, 0, 0};
    vp[3] = {0.40f, -0.40f, 0.0f, 0.7f, 0.3f, 0.0f, 0, 1, 0, 0, 0, 0, -1, 0.87f, 0.75f, 1, 0, 0};
    vp[4] = {-0.40f, 0.40f, 0.0f, 1.0f, 0.0f, 0.0f, 1, 0, 0, 0, 0, 0, -1, 0.12f, 0.25f, 1, 0, 0};
    vp[5] = {0.40f, 0.40f, 0.0f, 1.0f, 0.0f, 0.0f, 1, 0, 0, 0, 0, 0, -1, 0.87f, 0.25f, 1, 0, 0};
    vp[6] = {-0.40f, -0.40f, 0.0f, 1.0f, 0.0f, 0.0f, 1, 0, 0, 0, 0, 0, -1, 0.12f, 0.75f, 1, 0, 0};
    vp[7] = {0.40f, -0.40f, 0.0f, 1.0f, 0.0f, 0.0f, 1, 0, 0, 0, 0, 0, -1, 0.87f, 0.75f, 1, 0, 0};
    vp[8] = {-0.40f, 0.40f, 0.0f, 1.0f, 0.0f, 0.0f, 2, 0, 0, 0, 0, 0, -1, 0.12f, 0.25f, 1, 0, 0};
    vp[9] = {0.40f, 0.40f, 0.0f, 1.0f, 0.0f, 0.0f, 2, 0, 0, 0, 0, 0, -1, 0.87f, 0.25f, 1, 0, 0};
    vp[10] = {-0.40f, -0.40f, 0.0f, 1.0f, 0.0f, 0.0f, 2, 0, 0, 0, 0, 0, -1, 0.12f, 0.75f, 1, 0, 0};
    vp[11] = {0.40f, -0.40f, 0.0f, 1.0f, 0.0f, 0.0f, 2, 0, 0, 0, 0, 0, -1, 0.87f, 0.75f, 1, 0, 0};
    vb->Unlock();

    uint16_t *ip = nullptr;
    ib->Lock(0, 0, reinterpret_cast<void **>(&ip), 0);
    ip[0] = 0;
    ip[1] = 1;
    ip[2] = 2;
    ip[3] = 1;
    ip[4] = 3;
    ip[5] = 2;
    ip[6] = 4;
    ip[7] = 5;
    ip[8] = 6;
    ip[9] = 5;
    ip[10] = 7;
    ip[11] = 6;
    ip[12] = 8;
    ip[13] = 9;
    ip[14] = 10;
    ip[15] = 9;
    ip[16] = 11;
    ip[17] = 10;
    ib->Unlock();

    dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF101820u, 1.0f, 0);
    dev->BeginScene();
    D3DVIEWPORT9 viewport{0, 0, w, h, 0.0f, 1.0f};
    dev->SetViewport(&viewport);
    dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    dev->SetRenderState(D3DRS_ZENABLE, TRUE);
    dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    dev->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    dev->SetRenderState(D3DRS_FOGENABLE, FALSE);
    dev->SetRenderState(D3DRS_SPECULARENABLE, FALSE);
    dev->SetVertexDeclaration(decl);
    dev->SetStreamSource(0, vb, 0, sizeof(SkinnedVertex));
    dev->SetIndices(ib);
    dev->SetTexture(0, texDecal);
    dev->SetTexture(4, texNorm);
    for (DWORD st = 0; st <= 4; st += 4)
    {
        dev->SetSamplerState(st, D3DSAMP_MINFILTER, D3DTEXF_POINT);
        dev->SetSamplerState(st, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
        dev->SetSamplerState(st, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    }

    // Pass 1: Custom vs_2_0 + Fixed-Function PS (TSS MODULATE tex0 * vColor)
    dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    dev->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    dev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    dev->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    dev->SetVertexShader(vs);
    dev->SetPixelShader(nullptr);
    dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, 4, 0, 2);

    // Pass 2: Custom vs_2_0 + Custom ps_2_0 reading s0 and s4 (stage 4)
    dev->SetPixelShader(ps);
    dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 4, 4, 6, 2);

    // Pass 3: Custom vs_3_0 + Custom ps_3_0 reading s0 and s4 (stage 4)
    dev->SetVertexShader(vs3);
    dev->SetPixelShader(ps3);
    dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 8, 4, 12, 2);

    dev->SetVertexShader(nullptr);
    dev->SetPixelShader(nullptr);
    dev->SetTexture(0, nullptr);
    dev->SetTexture(4, nullptr);
    dev->SetStreamSource(0, nullptr, 0, 0);
    dev->SetIndices(nullptr);
    dev->SetVertexDeclaration(nullptr);
    dev->EndScene();

    vb->Release();
    ib->Release();
    texDecal->Release();
    texNorm->Release();
    decl->Release();
    vs->Release();
    ps->Release();
    vs3->Release();
    ps3->Release();
    return true;
}

bool TestProgrammableShadersAndSkinnedMeshParity(IDirect3D9 *bridgeD3D, HWND bridgeHwnd, HWND refHwnd)
{
    const UINT w = 256, h = 256;
    IDirect3D9Ex *d3d9Ex = nullptr;
    if (FAILED(Direct3DCreate9Ex(D3D_SDK_VERSION, &d3d9Ex)) || !d3d9Ex)
        return false;

    D3DPRESENT_PARAMETERS pp{};
    pp.BackBufferWidth = w;
    pp.BackBufferHeight = h;
    pp.BackBufferFormat = D3DFMT_A8R8G8B8;
    pp.BackBufferCount = 1;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.hDeviceWindow = refHwnd;
    pp.Windowed = TRUE;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;

    IDirect3DDevice9Ex *refDev = nullptr;
    if (FAILED(d3d9Ex->CreateDeviceEx(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, refHwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING,
                                      &pp, nullptr, &refDev)))
    {
        d3d9Ex->Release();
        return false;
    }

    IDirect3DDevice9 *bridgeDev = nullptr;
    pp.hDeviceWindow = bridgeHwnd;
    if (FAILED(bridgeD3D->CreateDevice(0, D3DDEVTYPE_HAL, bridgeHwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp,
                                       &bridgeDev)))
    {
        refDev->Release();
        d3d9Ex->Release();
        return false;
    }

    g_unimplementedHits.clear();
    const bool okRef = RenderProgrammableParityScene(refDev, w, h, true);
    const bool okBridge = RenderProgrammableParityScene(bridgeDev, w, h, false);
    std::vector<uint8_t> refPx, bridgePx;
    uint32_t bw = 0, bh = 0;
    const bool rbRef = okRef && ReadBackD3D9BackBuffer(refDev, w, h, refPx);
    const bool rbBridge = okBridge && ReadBackBridgeBackBuffer(bridgeDev, bridgePx, bw, bh);
    const bool okQueue = AssertInfoQueueClean(bridgeDev, "TestProgrammableShadersAndSkinnedMeshParity");

    bridgeDev->Release();
    refDev->Release();
    d3d9Ex->Release();
    if (!rbRef || !rbBridge || !okQueue || !g_unimplementedHits.empty())
    {
        std::printf("[FAIL] Programmable shader setup/infoqueue/unimplemented hits (%zu)\n",
                    g_unimplementedHits.size());
        return false;
    }

    int maxDiff = 0;
    double meanDiff = 0.0;
    uint32_t diffPixels = 0;
    CompareImages(refPx, bridgePx, w, h, maxDiff, meanDiff, diffPixels);

    uint32_t nonClearPixels = 0;
    for (uint32_t y = 0; y < h; ++y)
    {
        for (uint32_t x = 0; x < w; ++x)
        {
            const size_t idx = (static_cast<size_t>(y) * w + x) * 4u;
            if (bridgePx[idx + 0] != 0x20 || bridgePx[idx + 1] != 0x18 || bridgePx[idx + 2] != 0x10)
            {
                ++nonClearPixels;
            }
        }
    }
    std::printf("[INFO] Skinned VS2.0/3.0 + FF/PS2.0/PS3.0(s0+s4) Parity (%ux%u): drawnPx=%u maxRgbDiff=%d "
                "meanDiff=%.4f diffPixels=%u/%u\n",
                w, h, nonClearPixels, maxDiff, meanDiff, diffPixels, w * h);
    if (nonClearPixels < 3000 || maxDiff > 2 || diffPixels > 0 || meanDiff > 0.05)
    {
        std::printf("[FAIL] Programmable shader + skinned mesh parity failed!\n");
        return false;
    }
    std::printf("[PASS] TestProgrammableShadersAndSkinnedMeshParity\n");
    return true;
}

} // namespace

bool TestCacheCoherencyAndMismatchGuard(IDirect3D9 *d3d, HWND hwnd)
{
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_A8R8G8B8;
    pp.BackBufferWidth = 128;
    pp.BackBufferHeight = 128;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;
    pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    pp.hDeviceWindow = hwnd;

    IDirect3DDevice9 *dev = nullptr;
    if (FAILED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev)) || !dev)
    {
        std::printf("[FAIL] TestCacheCoherencyAndMismatchGuard CreateDevice failed\n");
        return false;
    }

    auto makeSolidTex = [&](uint32_t argb) -> IDirect3DTexture9 *
    {
        IDirect3DTexture9 *t = nullptr;
        if (FAILED(dev->CreateTexture(8, 8, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t, nullptr)))
            return nullptr;
        D3DLOCKED_RECT lr{};
        if (SUCCEEDED(t->LockRect(0, &lr, nullptr, 0)))
        {
            for (int y = 0; y < 8; ++y)
            {
                uint32_t *row = reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(lr.pBits) + y * lr.Pitch);
                for (int x = 0; x < 8; ++x)
                    row[x] = argb;
            }
            t->UnlockRect(0);
        }
        return t;
    };

    IDirect3DTexture9 *texGreen = makeSolidTex(0xFF00FF00u);
    IDirect3DTexture9 *texRed = makeSolidTex(0xFFFF0000u);
    IDirect3DSurface9 *smallRt = nullptr;
    IDirect3DSurface9 *readOff = nullptr;
    IDirect3DSurface9 *mainRt = nullptr;
    dev->CreateRenderTarget(64, 64, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &smallRt, nullptr);
    dev->CreateOffscreenPlainSurface(64, 64, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &readOff, nullptr);
    dev->GetRenderTarget(0, &mainRt);

    struct QuadVtx
    {
        float x, y, z, rhw;
        DWORD diffuse;
        float u, v;
    };
    const DWORD kFvf = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1;
    IDirect3DVertexBuffer9 *dynVb = nullptr;
    dev->CreateVertexBuffer(sizeof(QuadVtx) * 8, D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, kFvf, D3DPOOL_DEFAULT, &dynVb,
                            nullptr);

    auto writeQuad = [](QuadVtx *dst, float size, DWORD color)
    {
        dst[0] = {0.0f, 0.0f, 0.0f, 1.0f, color, 0.0f, 0.0f};
        dst[1] = {size, 0.0f, 0.0f, 1.0f, color, 1.0f, 0.0f};
        dst[2] = {size, size, 0.0f, 1.0f, color, 1.0f, 1.0f};
        dst[3] = {0.0f, size, 0.0f, 1.0f, color, 0.0f, 1.0f};
    };

    // 1. RTV (64x64) vs DSV (128x128) mismatch guard + ZENABLE=FALSE + dynamic VB NOOVERWRITE->DISCARD recovery
    void *vbPtr = nullptr;
    if (SUCCEEDED(dynVb->Lock(0, sizeof(QuadVtx) * 4, &vbPtr, D3DLOCK_DISCARD)))
    {
        writeQuad(static_cast<QuadVtx *>(vbPtr), 64.0f, 0xFFFF0000u);
        dynVb->Unlock();
    }
    if (SUCCEEDED(dynVb->Lock(sizeof(QuadVtx) * 4, sizeof(QuadVtx) * 4, &vbPtr, D3DLOCK_NOOVERWRITE)))
    {
        writeQuad(static_cast<QuadVtx *>(vbPtr), 64.0f, 0xFF00FF00u);
        dynVb->Unlock();
    }
    // Verify subsequent full Lock(DISCARD) clears partial/shadow fallback cleanly -> Blue
    if (SUCCEEDED(dynVb->Lock(0, 0, &vbPtr, D3DLOCK_DISCARD)))
    {
        writeQuad(static_cast<QuadVtx *>(vbPtr), 64.0f, 0xFF0000FFu);
        dynVb->Unlock();
    }

    dev->SetRenderTarget(0, smallRt);
    dev->SetRenderState(D3DRS_ZENABLE, FALSE);
    dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF000000u, 1.0f, 0);
    dev->BeginScene();
    dev->SetFVF(kFvf);
    dev->SetStreamSource(0, dynVb, 0, sizeof(QuadVtx));
    dev->SetTexture(0, nullptr);
    dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    dev->DrawPrimitive(D3DPT_TRIANGLEFAN, 0, 2);
    dev->EndScene();

    uint32_t mismatchBluePx = 0;
    if (SUCCEEDED(dev->GetRenderTargetData(smallRt, readOff)))
    {
        D3DLOCKED_RECT lr{};
        if (SUCCEEDED(readOff->LockRect(&lr, nullptr, D3DLOCK_READONLY)))
        {
            const uint8_t *p = static_cast<const uint8_t *>(lr.pBits) + 16 * lr.Pitch + 16 * 4;
            mismatchBluePx = p[0] | (p[1] << 8u) | (p[2] << 16u) | 0xFF000000u;
            readOff->UnlockRect();
        }
    }

    // 2. StateBlock (D3DSBT_ALL) fast restore + SetTexture(green -> red -> Apply -> green)
    dev->SetRenderTarget(0, mainRt);
    dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    dev->SetTexture(0, texGreen);
    IDirect3DStateBlock9 *sb = nullptr;
    dev->CreateStateBlock(D3DSBT_ALL, &sb);
    dev->SetTexture(0, texRed);
    dev->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    dev->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ZERO);
    sb->Apply();

    dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF000000u, 1.0f, 0);
    dev->BeginScene();
    dev->DrawPrimitive(D3DPT_TRIANGLEFAN, 0, 2);
    dev->EndScene();

    IDirect3DSurface9 *mainRead = nullptr;
    dev->CreateOffscreenPlainSurface(128, 128, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &mainRead, nullptr);
    uint32_t sbGreenPx = 0;
    if (SUCCEEDED(dev->GetRenderTargetData(mainRt, mainRead)))
    {
        D3DLOCKED_RECT lr{};
        if (SUCCEEDED(mainRead->LockRect(&lr, nullptr, D3DLOCK_READONLY)))
        {
            const uint8_t *p = static_cast<const uint8_t *>(lr.pBits) + 16 * lr.Pitch + 16 * 4;
            sbGreenPx = p[0] | (p[1] << 8u) | (p[2] << 16u) | 0xFF000000u;
            mainRead->UnlockRect();
        }
    }

    // 3. Shader cache reuse across Release() + CreateVertexShader/CreatePixelShader
    const DWORD vsTokens[] = {0xFFFE0200u, 0x0200001Fu, 0x80000000u, 0x900F0000u, 0x0200001Fu,
                              0x80000005u, 0x900F0001u, 0x03000014u, 0xC00F0000u, 0x90E40000u,
                              0xA0E40000u, 0x02000001u, 0xE00F0000u, 0x90E40001u, 0x0000FFFFu};
    const DWORD psTokens[] = {0xFFFF0200u, 0x0200001Fu, 0x80000000u, 0xB0030000u, 0x0200001Fu, 0x90000000u, 0xA00F0800u,
                              0x03000042u, 0x800F0000u, 0xB0E40000u, 0xA0E40800u, 0x03000005u, 0x800F0000u, 0x80E40000u,
                              0xA0E40000u, 0x02000001u, 0x800F0800u, 0x80E40000u, 0x0000FFFFu};
    IDirect3DVertexShader9 *vs1 = nullptr;
    IDirect3DPixelShader9 *ps1 = nullptr;
    dev->CreateVertexShader(vsTokens, &vs1);
    dev->CreatePixelShader(psTokens, &ps1);
    const D3DVERTEXELEMENT9 declElems[] = {{0, 0, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
                                           {0, 20, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
                                           D3DDECL_END()};
    IDirect3DVertexDeclaration9 *decl = nullptr;
    dev->CreateVertexDeclaration(declElems, &decl);
    const float identity4x4[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const float redMul[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    dev->SetVertexDeclaration(decl);
    dev->SetVertexShader(vs1);
    dev->SetPixelShader(ps1);
    dev->SetVertexShaderConstantF(0, identity4x4, 4);
    dev->SetPixelShaderConstantF(0, redMul, 1);
    dev->SetTexture(0, texRed);
    dev->BeginScene();
    dev->DrawPrimitive(D3DPT_TRIANGLEFAN, 0, 2);
    dev->EndScene();
    vs1->Release();
    ps1->Release();

    IDirect3DVertexShader9 *vs2 = nullptr;
    IDirect3DPixelShader9 *ps2 = nullptr;
    dev->CreateVertexShader(vsTokens, &vs2);
    dev->CreatePixelShader(psTokens, &ps2);
    dev->SetVertexShader(vs2);
    dev->SetPixelShader(ps2);
    if (SUCCEEDED(dynVb->Lock(0, sizeof(QuadVtx) * 4, &vbPtr, D3DLOCK_DISCARD)))
    {
        auto *q = static_cast<QuadVtx *>(vbPtr);
        q[0] = {-1.0f, 1.0f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.0f, 0.0f};
        q[1] = {1.0f, 1.0f, 0.5f, 1.0f, 0xFFFFFFFFu, 1.0f, 0.0f};
        q[2] = {1.0f, -1.0f, 0.5f, 1.0f, 0xFFFFFFFFu, 1.0f, 1.0f};
        q[3] = {-1.0f, -1.0f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.0f, 1.0f};
        dynVb->Unlock();
    }
    dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF000000u, 1.0f, 0);
    dev->BeginScene();
    dev->DrawPrimitive(D3DPT_TRIANGLEFAN, 0, 2);
    dev->EndScene();
    uint32_t shaderReuseRedPx = 0;
    if (SUCCEEDED(dev->GetRenderTargetData(mainRt, mainRead)))
    {
        D3DLOCKED_RECT lr{};
        if (SUCCEEDED(mainRead->LockRect(&lr, nullptr, D3DLOCK_READONLY)))
        {
            const uint8_t *p = static_cast<const uint8_t *>(lr.pBits) + 16 * lr.Pitch + 16 * 4;
            shaderReuseRedPx = p[0] | (p[1] << 8u) | (p[2] << 16u) | 0xFF000000u;
            mainRead->UnlockRect();
        }
    }
    dev->SetVertexShader(nullptr);
    dev->SetPixelShader(nullptr);
    dev->SetVertexDeclaration(nullptr);

    const bool okQueue = AssertInfoQueueClean(dev, "TestCacheCoherencyAndMismatchGuard");
    vs2->Release();
    ps2->Release();
    decl->Release();
    sb->Release();
    mainRead->Release();
    mainRt->Release();
    readOff->Release();
    smallRt->Release();
    dynVb->Release();
    texRed->Release();
    texGreen->Release();
    const ULONG rem = dev->Release();

    const bool ok = okQueue && rem == 0 && mismatchBluePx == 0xFF0000FFu && sbGreenPx == 0xFF00FF00u &&
                    shaderReuseRedPx == 0xFFFF0000u;
    if (!ok)
    {
        std::printf("[FAIL] TestCacheCoherencyAndMismatchGuard blue=0x%08X sbGreen=0x%08X shaderRed=0x%08X rem=%lu\n",
                    mismatchBluePx, sbGreenPx, shaderReuseRedPx, rem);
    }
    else
    {
        std::printf(
            "[PASS] TestCacheCoherencyAndMismatchGuard (MismatchDSV + LockDiscard + StateBlock + ShaderCache)\n");
    }
    return ok;
}

bool TestCombatBlackQuadRegressions(IDirect3D9 *d3d, HWND hwnd)
{
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferWidth = 256;
    pp.BackBufferHeight = 256;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;
    pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    pp.hDeviceWindow = hwnd;

    IDirect3DDevice9 *dev = nullptr;
    if (FAILED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev)) || !dev)
    {
        std::printf("[FAIL] TestCombatBlackQuadRegressions: CreateDevice failed\n");
        return false;
    }

    auto readCenterPixel = [&](IDirect3DSurface9 *rt, UINT w, UINT h) -> uint32_t
    {
        IDirect3DSurface9 *sys = nullptr;
        if (FAILED(dev->CreateOffscreenPlainSurface(w, h, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &sys, nullptr)) || !sys)
        {
            return 0;
        }
        uint32_t px = 0;
        if (SUCCEEDED(dev->GetRenderTargetData(rt, sys)))
        {
            D3DLOCKED_RECT lr{};
            if (SUCCEEDED(sys->LockRect(&lr, nullptr, D3DLOCK_READONLY)))
            {
                const uint8_t *p = static_cast<const uint8_t *>(lr.pBits) + (h / 2) * lr.Pitch + (w / 2) * 4;
                px = p[0] | (p[1] << 8u) | (p[2] << 16u) | (p[3] << 24u);
                sys->UnlockRect();
            }
        }
        sys->Release();
        return px;
    };

    bool ok = true;

    // 1. Refraction / Plazma pattern (sub_8B6600 / sub_8B6580):
    // Scaled StretchRect from swapchain backbuffer (256x256) to offscreen RT texture (128x128),
    // which previously failed CreateShaderResourceView when swapchain lacked DXGI_USAGE_SHADER_INPUT
    // and left the refraction texture cleared to opaque black (0xFF000000).
    IDirect3DTexture9 *refractTex = nullptr;
    if (FAILED(dev->CreateTexture(128, 128, 1, D3DUSAGE_RENDERTARGET, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &refractTex,
                                  nullptr)) ||
        !refractTex)
    {
        std::printf("[FAIL] TestCombatBlackQuadRegressions: CreateTexture(refractTex) failed\n");
        dev->Release();
        return false;
    }
    IDirect3DTexture9 *sameSizeRefractTex = nullptr;
    if (FAILED(dev->CreateTexture(256, 256, 1, D3DUSAGE_RENDERTARGET, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT,
                                  &sameSizeRefractTex, nullptr)) ||
        !sameSizeRefractTex)
    {
        std::printf("[FAIL] TestCombatBlackQuadRegressions: CreateTexture(sameSizeRefractTex) failed\n");
        refractTex->Release();
        dev->Release();
        return false;
    }
    IDirect3DSurface9 *refractSurf = nullptr;
    refractTex->GetSurfaceLevel(0, &refractSurf);
    IDirect3DSurface9 *sameSizeRefractSurf = nullptr;
    sameSizeRefractTex->GetSurfaceLevel(0, &sameSizeRefractSurf);
    IDirect3DSurface9 *backSurf = nullptr;
    dev->GetRenderTarget(0, &backSurf);

    // Clear both offscreen RTs to opaque black first (matching sub_8C29D0(&dword_291FC48, -16777216)),
    // then clear backSurf to bright cyan (0xFF20C0FF) and StretchRect(backSurf -> refractSurf / sameSizeRefractSurf).
    dev->SetRenderTarget(0, refractSurf);
    dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF000000u, 1.0f, 0);
    dev->SetRenderTarget(0, sameSizeRefractSurf);
    dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF000000u, 1.0f, 0);
    dev->SetRenderTarget(0, backSurf);
    dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF20C0FFu, 1.0f, 0);
    if (FAILED(dev->StretchRect(backSurf, nullptr, refractSurf, nullptr, D3DTEXF_LINEAR)))
    {
        std::printf("[FAIL] TestCombatBlackQuadRegressions: StretchRect(backSurf -> refractSurf) failed\n");
        ok = false;
    }
    if (FAILED(dev->StretchRect(backSurf, nullptr, sameSizeRefractSurf, nullptr, D3DTEXF_LINEAR)))
    {
        std::printf("[FAIL] TestCombatBlackQuadRegressions: StretchRect(backSurf -> sameSizeRefractSurf) failed\n");
        ok = false;
    }
    uint32_t refractPixel = readCenterPixel(refractSurf, 128, 128);
    if (((refractPixel >> 8) & 0xFFu) < 150u || (refractPixel & 0xFFu) < 200u)
    {
        std::printf("[FAIL] TestCombatBlackQuadRegressions: refractSurf stayed black/wrong (0x%08X)\n", refractPixel);
        ok = false;
    }
    uint32_t sameSizeRefractPixel = readCenterPixel(sameSizeRefractSurf, 256, 256);
    if (((sameSizeRefractPixel >> 8) & 0xFFu) < 150u || (sameSizeRefractPixel & 0xFFu) < 200u)
    {
        std::printf("[FAIL] TestCombatBlackQuadRegressions: sameSizeRefractSurf stayed black/wrong (0x%08X)\n",
                    sameSizeRefractPixel);
        ok = false;
    }

    // 2. CMeshEffect NaN material pattern (sub_8CBB70):
    // 0.0f / 0.0f in Material.Diffuse.r + Emissive tint + Lighting=TRUE on un-normaled mesh (XYZ|TEX1).
    IDirect3DTexture9 *whiteTex = nullptr;
    if (SUCCEEDED(dev->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &whiteTex, nullptr)) && whiteTex)
    {
        D3DLOCKED_RECT lr{};
        if (SUCCEEDED(whiteTex->LockRect(0, &lr, nullptr, 0)))
        {
            for (int y = 0; y < 4; ++y)
            {
                auto *row = reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(lr.pBits) + y * lr.Pitch);
                for (int x = 0; x < 4; ++x)
                    row[x] = 0xFFFFFFFFu;
            }
            whiteTex->UnlockRect(0);
        }
    }
    struct UnlitMeshVtx
    {
        float x, y, z, u, v;
    };
    const UnlitMeshVtx meshQuad[4] = {
        {-1.0f, 1.0f, 0.5f, 0.0f, 0.0f},
        {1.0f, 1.0f, 0.5f, 1.0f, 0.0f},
        {-1.0f, -1.0f, 0.5f, 0.0f, 1.0f},
        {1.0f, -1.0f, 0.5f, 1.0f, 1.0f},
    };
    volatile float zeroVal = 0.0f;
    const float nanVal = zeroVal / zeroVal;
    D3DMATERIAL9 nanMat{};
    nanMat.Diffuse.r = nanVal; // 0.0 / 0.0 from sub_8CBB70 when R channel of tint is 0
    nanMat.Diffuse.g = 1.0f;
    nanMat.Diffuse.b = 1.0f;
    nanMat.Diffuse.a = 1.0f;
    nanMat.Emissive.r = 0.0f;
    nanMat.Emissive.g = 0.75f;
    nanMat.Emissive.b = 1.0f;
    nanMat.Emissive.a = 1.0f;

    D3DLIGHT9 light0{};
    light0.Type = D3DLIGHT_DIRECTIONAL;
    light0.Direction = {0.0f, 0.0f, 1.0f};
    light0.Diffuse = {1.0f, 1.0f, 1.0f, 1.0f};

    dev->SetRenderTarget(0, refractSurf);
    dev->SetDepthStencilSurface(nullptr);
    dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF000000u, 1.0f, 0);
    dev->BeginScene();
    dev->SetMaterial(&nanMat);
    dev->SetLight(0, &light0);
    dev->LightEnable(0, TRUE);
    dev->SetRenderState(D3DRS_LIGHTING, TRUE);
    dev->SetRenderState(D3DRS_ZENABLE, FALSE);
    dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    dev->SetTexture(0, whiteTex);
    dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    dev->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    dev->SetFVF(D3DFVF_XYZ | D3DFVF_TEX1);
    dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, meshQuad, sizeof(UnlitMeshVtx));
    dev->EndScene();

    uint32_t nanMeshPixel = readCenterPixel(refractSurf, 128, 128);
    if (((nanMeshPixel >> 8) & 0xFFu) < 140u || (nanMeshPixel & 0xFFu) < 200u)
    {
        std::printf("[FAIL] TestCombatBlackQuadRegressions: NaN material mesh rendered black (0x%08X)\n", nanMeshPixel);
        ok = false;
    }

    // 3. Projective camera-space texture mapping (sub_8B1260 / sub_905B60):
    // D3DTSS_TCI_CAMERASPACEPOSITION (0x20000) + D3DTTFF_COUNT3 | D3DTTFF_PROJECTED (259)
    // on a mesh without vertex TEXCOORD0 (D3DFVF_XYZ | D3DFVF_DIFFUSE).
    IDirect3DTexture9 *halfTex = nullptr;
    if (SUCCEEDED(dev->CreateTexture(8, 8, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &halfTex, nullptr)) && halfTex)
    {
        D3DLOCKED_RECT lr{};
        if (SUCCEEDED(halfTex->LockRect(0, &lr, nullptr, 0)))
        {
            for (int y = 0; y < 8; ++y)
            {
                auto *row = reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(lr.pBits) + y * lr.Pitch);
                for (int x = 0; x < 8; ++x)
                {
                    // u < 0.25 is black, u >= 0.25 is bright green (0xFF00FF00)
                    row[x] = (x >= 2) ? 0xFF00FF00u : 0xFF000000u;
                }
            }
            halfTex->UnlockRect(0);
        }
    }
    struct PosColorVtx
    {
        float x, y, z;
        DWORD color;
    };
    const PosColorVtx projQuad[4] = {
        {-1.0f, 1.0f, 0.5f, 0xFFFFFFFFu},
        {1.0f, 1.0f, 0.5f, 0xFFFFFFFFu},
        {-1.0f, -1.0f, 0.5f, 0xFFFFFFFFu},
        {1.0f, -1.0f, 0.5f, 0xFFFFFFFFu},
    };
    // At center pixel, camPos = (0, 0, 0.5, 1), whereas rawTex0 = (0, 0, 1.0, 1).
    // With _31 = -1.0, _41 = 1.0, _43 = 1.0:
    //   camPos (z=0.5) -> coord = (0.5, 0.5, 1.0, 1.0) -> projected xy/z = (0.5, 0.5) -> green!
    //   rawTex0 (z=1.0) -> coord = (0.0, 0.5, 1.0, 1.0) -> projected xy/z = (0.0, 0.5) -> black!
    D3DMATRIX texMat{};
    texMat._11 = 1.0f;
    texMat._22 = 1.0f;
    texMat._33 = 0.0f;
    texMat._44 = 1.0f;
    texMat._31 = -1.0f;
    texMat._41 = 1.0f;
    texMat._42 = 0.5f;
    texMat._43 = 1.0f;

    dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF000000u, 1.0f, 0);
    dev->BeginScene();
    dev->SetRenderState(D3DRS_LIGHTING, FALSE);
    dev->SetTexture(0, halfTex);
    dev->SetTransform(D3DTS_TEXTURE0, &texMat);
    dev->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0x20000u);     // D3DTSS_TCI_CAMERASPACEPOSITION
    dev->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, 259u); // D3DTTFF_COUNT3 | D3DTTFF_PROJECTED
    dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    dev->SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE);
    dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, projQuad, sizeof(PosColorVtx));
    dev->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0u);
    dev->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, 0u);
    dev->EndScene();

    uint32_t projPixel = readCenterPixel(refractSurf, 128, 128);
    if (((projPixel >> 8) & 0xFFu) < 200u)
    {
        std::printf("[FAIL] TestCombatBlackQuadRegressions: D3DTSS_TCI_CAMERASPACEPOSITION failed (0x%08X)\n",
                    projPixel);
        ok = false;
    }

    // 4. Dynamic VB DISCARD followed by partial Flags=0 Lock (sub_8CB900 pattern):
    IDirect3DVertexBuffer9 *dynVb = nullptr;
    if (SUCCEEDED(dev->CreateVertexBuffer(8 * sizeof(PosColorVtx), D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY,
                                          D3DFVF_XYZ | D3DFVF_DIFFUSE, D3DPOOL_DEFAULT, &dynVb, nullptr)) &&
        dynVb)
    {
        void *pData = nullptr;
        // Full DISCARD lock writing vertices 0..3 (red fullscreen quad)
        if (SUCCEEDED(dynVb->Lock(0, 0, &pData, D3DLOCK_DISCARD)) && pData)
        {
            const PosColorVtx firstFour[4] = {
                {-1.0f, 1.0f, 0.5f, 0xFFFF0000u},
                {1.0f, 1.0f, 0.5f, 0xFFFF0000u},
                {-1.0f, -1.0f, 0.5f, 0xFFFF0000u},
                {1.0f, -1.0f, 0.5f, 0xFFFF0000u},
            };
            std::memcpy(pData, firstFour, sizeof(firstFour));
            dynVb->Unlock();
        }
        // Partial Flags=0 lock writing vertices 4..7 (must NOT wipe vertices 0..3!)
        if (SUCCEEDED(dynVb->Lock(4 * sizeof(PosColorVtx), 4 * sizeof(PosColorVtx), &pData, 0)) && pData)
        {
            const PosColorVtx secondFour[4] = {
                {-0.5f, 0.5f, 0.5f, 0xFF0000FFu},
                {0.5f, 0.5f, 0.5f, 0xFF0000FFu},
                {-0.5f, -0.5f, 0.5f, 0xFF0000FFu},
                {0.5f, -0.5f, 0.5f, 0xFF0000FFu},
            };
            std::memcpy(pData, secondFour, sizeof(secondFour));
            dynVb->Unlock();
        }
        dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF000000u, 1.0f, 0);
        dev->BeginScene();
        dev->SetTexture(0, nullptr);
        dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
        dev->SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE);
        dev->SetStreamSource(0, dynVb, 0, sizeof(PosColorVtx));
        dev->DrawPrimitive(D3DPT_TRIANGLESTRIP, 0, 2); // Draw vertices 0..3
        dev->EndScene();

        uint32_t dynVbPixel = readCenterPixel(refractSurf, 128, 128);
        if (((dynVbPixel >> 16) & 0xFFu) < 200u)
        {
            std::printf("[FAIL] TestCombatBlackQuadRegressions: partial Flags=0 lock wiped Dynamic VB (0x%08X)\n",
                        dynVbPixel);
            ok = false;
        }
        dynVb->Release();
    }

    // 5. Glow-OFF (BboShasi=0) azirang same-size X8R8G8B8 StretchRect + vFraction/pFraction (D3DSIO_RCP + oC0.w=1.0)
    // AND Glow-ON Tornado RTV+SRV Hazard (sub_8B60E0 + sub_8B6600 + pFraction.sho):
    {
        const DWORD vsRefractTokens[] = {
            0xFFFE0200u, 0x0200001Fu, 0x80000000u, 0x900F0000u, // dcl_position v0
            0x0200001Fu, 0x80000005u, 0x900F0001u,              // dcl_texcoord v1
            0x02000001u, 0xC00F0000u, 0x90E40000u,              // mov oPos, v0
            0x02000006u, 0x80010000u, 0xA000000Du,              // rcp r0.x, c13.x
            0x02000006u, 0x80020000u, 0xA055000Du,              // rcp r0.y, c13.y
            0x02000006u, 0x80040000u, 0xA0AA000Du,              // rcp r0.z, c13.z (tests safe d3d_rcp(0.0f)!)
            0x03000005u, 0x80040000u, 0x80AA0000u, 0xA0AA000Du, // mul r0.z, r0.z, c13.z
            0x03000002u, 0x80010000u, 0x80000000u, 0x80AA0000u, // add r0.x, r0.x, r0.z
            0x03000005u, 0x80030001u, 0x90E40001u, 0x80E40000u, // mul r1.xy, v1.xy, r0.xy
            0x02000001u, 0xE00F0000u, 0x80E40001u,              // mov oT0, r1
            0x0000FFFFu};
        // ps_2_0: sample s0, add c0.z (NaN sanitized to 0), force alpha = 1.0
        const DWORD psRefractTokens[] = {
            0xFFFF0200u, 0x0200001Fu, 0x80000000u, 0xB0030000u,                           // dcl t0.xy
            0x0200001Fu, 0x90000000u, 0xA00F0800u,                                        // dcl_2d s0
            0x05000051u, 0xA00F0001u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3F800000u, // def c1, 0, 0, 0, 1.0
            0x03000042u, 0x800F0000u, 0xB0E40000u, 0xA0E40800u,                           // texld r0, t0, s0
            0x03000002u, 0x80070000u, 0x80E40000u, 0xA0AA0000u, // add r0.xyz, r0, c0.z (tests NaN sanitization!)
            0x02000001u, 0x80080000u, 0xA0FF0001u,              // mov r0.w, c1.w (= 1.0f like pFraction.sho!)
            0x02000001u, 0x800F0800u, 0x80E40000u,              // mov oC0, r0
            0x0000FFFFu};
        IDirect3DVertexShader9 *vsRefract = nullptr;
        IDirect3DPixelShader9 *psRefract = nullptr;
        dev->CreateVertexShader(vsRefractTokens, &vsRefract);
        dev->CreatePixelShader(psRefractTokens, &psRefract);

        const D3DVERTEXELEMENT9 refractDeclElems[] = {
            {0, 0, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
            {0, 16, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
            D3DDECL_END()};
        IDirect3DVertexDeclaration9 *refractDecl = nullptr;
        dev->CreateVertexDeclaration(refractDeclElems, &refractDecl);

        struct RefractVtx
        {
            float x, y, z, w, u, v;
        };
        const RefractVtx tornadoQuad[4] = {
            {-0.5f, 0.5f, 0.5f, 1.0f, 0.25f, 0.25f},
            {0.5f, 0.5f, 0.5f, 1.0f, 0.75f, 0.25f},
            {-0.5f, -0.5f, 0.5f, 1.0f, 0.25f, 0.75f},
            {0.5f, -0.5f, 0.5f, 1.0f, 0.75f, 0.75f},
        };

        const float vsC13[4] = {1.0f, 1.0f, nanVal, nanVal}; // uninitialized .zw like sub_8B6800 (nan -> 0)!
        const float psC0[4] = {0.0f, 0.0f, nanVal, 1.0f};    // uninitialized .z like sub_8C31A0!

        // 5a. Glow-OFF (BboShasi=0) backSurf (X8R8G8B8) -> sameSizeRefractSurf (X8R8G8B8) -> vFraction/pFraction quad
        // on backSurf
        dev->SetRenderTarget(0, sameSizeRefractSurf);
        dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF000000u, 1.0f, 0);
        dev->SetRenderTarget(0, backSurf);
        dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF20C0FFu, 1.0f, 0);
        if (FAILED(dev->StretchRect(backSurf, nullptr, sameSizeRefractSurf, nullptr, D3DTEXF_LINEAR)))
        {
            std::printf("[FAIL] TestCombatBlackQuadRegressions: Glow-OFF StretchRect failed\n");
            ok = false;
        }
        dev->BeginScene();
        dev->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        dev->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        dev->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        dev->SetTexture(0, sameSizeRefractTex);
        dev->SetVertexDeclaration(refractDecl);
        dev->SetVertexShader(vsRefract);
        dev->SetPixelShader(psRefract);
        dev->SetVertexShaderConstantF(13, vsC13, 1);
        dev->SetPixelShaderConstantF(0, psC0, 1);
        dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, tornadoQuad, sizeof(RefractVtx));
        dev->SetVertexShader(nullptr);
        dev->SetPixelShader(nullptr);
        dev->SetVertexDeclaration(nullptr);
        dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        dev->SetTexture(0, nullptr);
        dev->EndScene();

        uint32_t glowOffBackPixel = readCenterPixel(backSurf, 256, 256);
        if (((glowOffBackPixel >> 8) & 0xFFu) < 150u || (glowOffBackPixel & 0xFFu) < 200u)
        {
            std::printf("[FAIL] TestCombatBlackQuadRegressions: Glow-OFF azirang quad rendered black (0x%08X)\n",
                        glowOffBackPixel);
            ok = false;
        }

        // 5b. Glow-ON RTV+SRV hazard on refractSurf
        dev->SetRenderTarget(0, refractSurf);
        dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF20C0FFu, 1.0f, 0);
        // Self StretchRect (v10 == v9 == refractSurf) just like sub_8B6600 when Glow is ON!
        if (FAILED(dev->StretchRect(refractSurf, nullptr, refractSurf, nullptr, D3DTEXF_LINEAR)))
        {
            std::printf("[FAIL] TestCombatBlackQuadRegressions: self-StretchRect failed\n");
            ok = false;
        }

        dev->BeginScene();
        dev->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        dev->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        dev->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        dev->SetTexture(0, refractTex); // SAME texture as active RenderTarget[0]!
        dev->SetVertexDeclaration(refractDecl);
        dev->SetVertexShader(vsRefract);
        dev->SetPixelShader(psRefract);
        dev->SetVertexShaderConstantF(13, vsC13, 1);
        dev->SetPixelShaderConstantF(0, psC0, 1);
        dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, tornadoQuad, sizeof(RefractVtx));
        dev->SetVertexShader(nullptr);
        dev->SetPixelShader(nullptr);
        dev->SetVertexDeclaration(nullptr);
        dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        dev->SetTexture(0, nullptr);
        dev->EndScene();

        uint32_t tornadoPixel = readCenterPixel(refractSurf, 128, 128);
        if (((tornadoPixel >> 8) & 0xFFu) < 150u || (tornadoPixel & 0xFFu) < 200u)
        {
            std::printf(
                "[FAIL] TestCombatBlackQuadRegressions: Glow-ON Tornado RTV/SRV hazard rendered black (0x%08X)\n",
                tornadoPixel);
            ok = false;
        }

        if (refractDecl)
            refractDecl->Release();
        if (psRefract)
            psRefract->Release();
        if (vsRefract)
            vsRefract->Release();
    }

    dev->SetRenderTarget(0, backSurf);

    // 6. NativeFix::RefractionSurfaceLeak contract (sub_8B6390 / sub_8B6580 / sub_8B6600 / sub_8B6800):
    // Simulate sub_8B6600 calling GetSurfaceLevel(0) + GetRenderTarget(0) + StretchRect without releasing either COM
    // pointer. ReleaseIfLeaked must balance both refs so releasing the owner texture lets IDirect3DDevice9::Reset
    // succeed.
    if (halfTex)
        halfTex->Release();
    if (whiteTex)
        whiteTex->Release();
    if (sameSizeRefractSurf)
        sameSizeRefractSurf->Release();
    if (sameSizeRefractTex)
        sameSizeRefractTex->Release();
    if (refractSurf)
        refractSurf->Release();
    refractSurf = nullptr;
    {
        constexpr SIZE_T kMockImageSize = 0x4B7000;
        BYTE *mockMem =
            static_cast<BYTE *>(VirtualAlloc(nullptr, kMockImageSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!mockMem)
        {
            std::printf("[FAIL] TestCombatBlackQuadRegressions: VirtualAlloc mock image failed\n");
            ok = false;
        }
        else
        {
            const uintptr_t mockBase = reinterpret_cast<uintptr_t>(mockMem);
            for (const auto &site : NativeFix::RefractionSurfaceLeak::Sites)
            {
                std::memcpy(mockMem + site.fnRva, site.entry16.data(), site.entry16.size());
                std::memcpy(mockMem + site.callSeqRva, NativeFix::RefractionSurfaceLeak::StretchRectCallSeq.data(),
                            NativeFix::RefractionSurfaceLeak::StretchRectCallSeq.size());
            }
            NativeFix::RefractionSurfaceLeak::Policy leakPolicy;
            if (!leakPolicy.Prepare(mockBase))
            {
                std::printf("[FAIL] TestCombatBlackQuadRegressions: RefractionSurfaceLeak::Policy::Prepare failed\n");
                ok = false;
            }
            IDirect3DSurface9 *leakedDst = nullptr;
            IDirect3DSurface9 *leakedSrc = nullptr;
            if (FAILED(refractTex->GetSurfaceLevel(0, &leakedDst)) || !leakedDst ||
                FAILED(dev->GetRenderTarget(0, &leakedSrc)) || !leakedSrc)
            {
                std::printf("[FAIL] TestCombatBlackQuadRegressions: GetSurfaceLevel/GetRenderTarget setup failed\n");
                ok = false;
            }
            // Also verify 8B6390 releases dst only, and unknown caller is ignored.
            if (leakPolicy.ReleaseIfLeaked(mockBase + 0x1000u, leakedSrc, leakedDst))
            {
                std::printf("[FAIL] TestCombatBlackQuadRegressions: unexpected match for non-refraction caller\n");
                ok = false;
            }
            if (!leakPolicy.ReleaseIfLeaked(mockBase + NativeFix::RefractionSurfaceLeak::Sites[2].retRva, leakedSrc,
                                            leakedDst))
            {
                std::printf("[FAIL] TestCombatBlackQuadRegressions: sub_8B6600 retRva did not match\n");
                ok = false;
            }
            VirtualFree(mockMem, 0, MEM_RELEASE);
        }
    }
    if (backSurf)
        backSurf->Release();
    if (refractTex)
        refractTex->Release();

    // All D3DPOOL_DEFAULT user resources (refractTex + its leaked sub_8B6600 refs) are now balanced -> Reset must
    // succeed!
    D3DPRESENT_PARAMETERS resetPp = pp;
    resetPp.BackBufferWidth = 320;
    resetPp.BackBufferHeight = 240;
    if (FAILED(dev->Reset(&resetPp)))
    {
        std::printf("[FAIL] TestCombatBlackQuadRegressions: dev->Reset failed after RefractionSurfaceLeak cleanup\n");
        ok = false;
    }

    const bool okQueue = AssertInfoQueueClean(dev, "TestCombatBlackQuadRegressions");
    const ULONG rem = dev->Release();
    if (ok && okQueue && rem == 0)
    {
        std::printf("[PASS] TestCombatBlackQuadRegressions (BackBufferStretchRect + NaNMaterial + ProjectiveTCI + "
                    "DynamicVBPartialLock + RefractionLeakReset)\n");
    }
    return ok && okQueue && rem == 0;
}

bool TestControlledDeviceLossAndStartupFallback()
{
    // 1. Startup unavailable probe failure must return nullptr with clear diagnostics.
    {
        Synaptix::Client::Renderer::BridgeOptions failOpts{};
        failOpts.simulateProbeFailure = true;
        std::string diag;
        IDirect3D9 *failD3d = Synaptix::Client::Renderer::CreateDirect3D9(D3D_SDK_VERSION, failOpts, &diag);
        if (failD3d != nullptr || diag.find("d3d11-probe-failed") == std::string::npos)
        {
            if (failD3d)
                failD3d->Release();
            std::printf("[FAIL] TestControlledDeviceLossAndStartupFallback: startup failure contract violated (%s)\n",
                        diag.c_str());
            return false;
        }
    }

    // 2. Controlled device-lost -> TestCooperativeLevel -> blocked Reset -> RecreateDevice -> managed/shader recovery.
    TestWindow wndLost;
    if (!wndLost.Create(L"D3D9BridgeLostTest", 256, 256, L"SynaptixD3D9LostTestWnd"))
    {
        std::printf("[FAIL] TestControlledDeviceLossAndStartupFallback: window create failed\n");
        return false;
    }

    Synaptix::Client::Renderer::BridgeOptions opts{};
    opts.enableDebugLayer = true;
    opts.unimplementedLog = &OnUnimplementedSlot;
    opts.diagnosticsLog = &OnDiagLog;
    IDirect3D9 *d3dLost = Synaptix::Client::Renderer::CreateDirect3D9(D3D_SDK_VERSION, opts);
    if (!d3dLost)
    {
        std::printf("[FAIL] TestControlledDeviceLossAndStartupFallback: CreateDirect3D9 failed\n");
        return false;
    }

    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferWidth = 256;
    pp.BackBufferHeight = 256;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;
    pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    pp.hDeviceWindow = wndLost.hwnd;

    IDirect3DDevice9 *dev = nullptr;
    if (FAILED(
            d3dLost->CreateDevice(0, D3DDEVTYPE_HAL, wndLost.hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev)) ||
        !dev)
    {
        d3dLost->Release();
        std::printf("[FAIL] TestControlledDeviceLossAndStartupFallback: CreateDevice failed\n");
        return false;
    }

    bool ok = true;
    IDirect3DTexture9 *managedTex = nullptr;
    IDirect3DVertexBuffer9 *managedVb = nullptr;
    IDirect3DIndexBuffer9 *managedIb = nullptr;
    IDirect3DSurface9 *sysSurf = nullptr;
    IDirect3DTexture9 *defaultRtTex = nullptr;
    IDirect3DVertexShader9 *vs = nullptr;
    IDirect3DPixelShader9 *ps = nullptr;

    static const char *kLostVsHlsl =
        "struct Vin { float3 pos : POSITION; float4 col : COLOR0; float2 uv : TEXCOORD0; };\n"
        "struct Vout { float4 pos : POSITION; float4 col : COLOR0; float2 uv : TEXCOORD0; };\n"
        "Vout main(Vin v) { Vout o; o.pos = float4(v.pos, 1.0); o.col = v.col; o.uv = v.uv; return o; }\n";
    static const char *kLostPsHlsl =
        "sampler2D s0 : register(s0);\n"
        "float4 cTint : register(c0);\n"
        "float4 main(float4 col : COLOR0, float2 uv : TEXCOORD0) : COLOR0 { return tex2D(s0, uv) * cTint; }\n";

    std::vector<DWORD> vsTok, psTok;
    if (!CompileD3D9Bytecode(kLostVsHlsl, "vs_2_0", vsTok) || !CompileD3D9Bytecode(kLostPsHlsl, "ps_2_0", psTok) ||
        FAILED(dev->CreateVertexShader(vsTok.data(), &vs)) || FAILED(dev->CreatePixelShader(psTok.data(), &ps)))
    {
        ok = false;
    }

    if (ok &&
        (FAILED(dev->CreateTexture(16, 16, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &managedTex, nullptr)) ||
         FAILED(dev->CreateVertexBuffer(sizeof(Vertex3D) * 4, D3DUSAGE_WRITEONLY,
                                        D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1, D3DPOOL_MANAGED,
                                        &managedVb, nullptr)) ||
         FAILED(dev->CreateIndexBuffer(sizeof(uint16_t) * 6, D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_MANAGED,
                                       &managedIb, nullptr)) ||
         FAILED(dev->CreateOffscreenPlainSurface(16, 16, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &sysSurf, nullptr)) ||
         FAILED(dev->CreateTexture(64, 64, 1, D3DUSAGE_RENDERTARGET, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &defaultRtTex,
                                   nullptr))))
    {
        ok = false;
    }

    if (ok)
    {
        D3DLOCKED_RECT lr{};
        if (SUCCEEDED(managedTex->LockRect(0, &lr, nullptr, 0)))
        {
            for (int y = 0; y < 16; ++y)
            {
                uint32_t *row = reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(lr.pBits) + y * lr.Pitch);
                for (int x = 0; x < 16; ++x)
                    row[x] = 0xFF20E040u;
            }
            managedTex->UnlockRect(0);
        }
        if (SUCCEEDED(sysSurf->LockRect(&lr, nullptr, 0)))
        {
            for (int y = 0; y < 16; ++y)
            {
                uint32_t *row = reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(lr.pBits) + y * lr.Pitch);
                for (int x = 0; x < 16; ++x)
                    row[x] = 0xFF1040F0u;
            }
            sysSurf->UnlockRect();
        }
        Vertex3D *vp = nullptr;
        if (SUCCEEDED(managedVb->Lock(0, 0, reinterpret_cast<void **>(&vp), 0)))
        {
            vp[0] = {-1.0f, 1.0f, 0.5f, 0, 0, -1, 0xFFFFFFFFu, 0.0f, 0.0f};
            vp[1] = {1.0f, 1.0f, 0.5f, 0, 0, -1, 0xFFFFFFFFu, 1.0f, 0.0f};
            vp[2] = {-1.0f, -1.0f, 0.5f, 0, 0, -1, 0xFFFFFFFFu, 0.0f, 1.0f};
            vp[3] = {1.0f, -1.0f, 0.5f, 0, 0, -1, 0xFFFFFFFFu, 1.0f, 1.0f};
            managedVb->Unlock();
        }
        uint16_t *ip = nullptr;
        if (SUCCEEDED(managedIb->Lock(0, 0, reinterpret_cast<void **>(&ip), 0)))
        {
            ip[0] = 0;
            ip[1] = 1;
            ip[2] = 2;
            ip[3] = 1;
            ip[4] = 3;
            ip[5] = 2;
            managedIb->Unlock();
        }
    }

    auto drawManagedQuad = [&](float rTint, float gTint, float bTint, bool callPresent)
    {
        const float tint[4] = {rTint, gTint, bTint, 1.0f};
        dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF000000u, 1.0f, 0);
        dev->BeginScene();
        dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        dev->SetRenderState(D3DRS_ZENABLE, FALSE);
        dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        dev->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
        dev->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1);
        dev->SetStreamSource(0, managedVb, 0, sizeof(Vertex3D));
        dev->SetIndices(managedIb);
        dev->SetTexture(0, managedTex);
        dev->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
        dev->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
        dev->SetVertexShader(vs);
        dev->SetPixelShader(ps);
        dev->SetPixelShaderConstantF(0, tint, 1);
        dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, 4, 0, 2);
        dev->SetVertexShader(nullptr);
        dev->SetPixelShader(nullptr);
        dev->SetTexture(0, nullptr);
        dev->EndScene();
        if (callPresent)
        {
            dev->Present(nullptr, nullptr, nullptr, nullptr);
        }
    };

    if (ok)
    {
        drawManagedQuad(1.0f, 1.0f, 1.0f, true);
        if (!AssertInfoQueueClean(dev, "TestControlledDeviceLoss_PreLoss"))
            ok = false;
    }

    auto *fd = static_cast<Synaptix::Client::Renderer::FrontendDevice9 *>(dev);
    const uint64_t epochBefore = fd->Backend()->DeviceEpoch();

    if (ok)
    {
        // Simulate unrecoverable lost phase -> Present and TestCooperativeLevel report DEVICELOST.
        fd->Backend()->SimulateDeviceLost(false);
        if (dev->Present(nullptr, nullptr, nullptr, nullptr) != D3DERR_DEVICELOST ||
            dev->TestCooperativeLevel() != D3DERR_DEVICELOST)
        {
            std::printf("[FAIL] TestControlledDeviceLoss: expected D3DERR_DEVICELOST\n");
            ok = false;
        }
        // Device commands during loss must fail cleanly without touching a dead context.
        if (dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1.0f, 0) != D3DERR_INVALIDCALL)
        {
            ok = false;
        }

        // Transition to reset-ready -> TestCooperativeLevel reports DEVICENOTRESET; held DEFAULT RT must block Reset.
        fd->Backend()->SetDeviceResetReady(true);
        if (dev->TestCooperativeLevel() != D3DERR_DEVICENOTRESET || dev->Reset(&pp) != D3DERR_INVALIDCALL ||
            dev->TestCooperativeLevel() != D3DERR_DEVICENOTRESET)
        {
            std::printf("[FAIL] TestControlledDeviceLoss: DEVICENOTRESET / blocked Reset failed\n");
            ok = false;
        }
    }

    // Release D3DPOOL_DEFAULT resource, then Reset must recreate D3D11 device + bump epoch.
    if (defaultRtTex)
    {
        defaultRtTex->Release();
        defaultRtTex = nullptr;
    }
    if (ok)
    {
        if (FAILED(dev->Reset(&pp)) || dev->TestCooperativeLevel() != D3D_OK ||
            fd->Backend()->DeviceEpoch() != epochBefore + 1u)
        {
            std::printf("[FAIL] TestControlledDeviceLoss: Reset / RecreateDevice failed\n");
            ok = false;
        }
    }

    // Without re-locking MANAGED resources or recreating VS/PS, draw using surviving resources.
    // Note: read back default backbuffer before Present() because flip-model Present rotates/discards it.
    if (ok)
    {
        drawManagedQuad(1.0f, 1.0f, 1.0f, false);
        std::vector<uint8_t> px;
        uint32_t bw = 0, bh = 0;
        if (!ReadBackBridgeBackBuffer(dev, px, bw, bh) || bw != 256 || bh != 256)
        {
            ok = false;
        }
        else
        {
            const size_t idx = (128u * bw + 128u) * 4u;
            if (std::abs(static_cast<int>(px[idx + 0]) - 0x40) > 1 ||
                std::abs(static_cast<int>(px[idx + 1]) - 0xE0) > 1 ||
                std::abs(static_cast<int>(px[idx + 2]) - 0x20) > 1)
            {
                std::printf("[FAIL] TestControlledDeviceLoss: recovered managed/shader pixel mismatch B=%u G=%u R=%u\n",
                            px[idx + 0], px[idx + 1], px[idx + 2]);
                ok = false;
            }
        }
        if (FAILED(dev->Present(nullptr, nullptr, nullptr, nullptr)))
        {
            ok = false;
        }
    }

    // Verify surviving D3DPOOL_SYSTEMMEM offscreen surface can upload to a new D3DPOOL_DEFAULT RT on the new device.
    IDirect3DTexture9 *postRtTex = nullptr;
    IDirect3DSurface9 *postRtSurf = nullptr;
    IDirect3DSurface9 *postBbSurf = nullptr;
    if (ok &&
        SUCCEEDED(dev->CreateTexture(16, 16, 1, D3DUSAGE_RENDERTARGET, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &postRtTex,
                                     nullptr)) &&
        SUCCEEDED(postRtTex->GetSurfaceLevel(0, &postRtSurf)) &&
        SUCCEEDED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &postBbSurf)))
    {
        if (FAILED(dev->UpdateSurface(sysSurf, nullptr, postRtSurf, nullptr)) ||
            FAILED(dev->StretchRect(postRtSurf, nullptr, postBbSurf, nullptr, D3DTEXF_POINT)))
        {
            ok = false;
        }
        else
        {
            std::vector<uint8_t> px;
            uint32_t bw = 0, bh = 0;
            if (!ReadBackBridgeBackBuffer(dev, px, bw, bh))
            {
                ok = false;
            }
            else
            {
                const size_t idx = (128u * bw + 128u) * 4u;
                if (std::abs(static_cast<int>(px[idx + 0]) - 0xF0) > 1 ||
                    std::abs(static_cast<int>(px[idx + 1]) - 0x40) > 1 ||
                    std::abs(static_cast<int>(px[idx + 2]) - 0x10) > 1)
                {
                    std::printf("[FAIL] TestControlledDeviceLoss: UpdateSurface recovery mismatch B=%u G=%u R=%u\n",
                                px[idx + 0], px[idx + 1], px[idx + 2]);
                    ok = false;
                }
            }
        }
    }
    else if (ok)
    {
        ok = false;
    }

    const bool okQueue = AssertInfoQueueClean(dev, "TestControlledDeviceLossAndStartupFallback");
    if (postBbSurf)
        postBbSurf->Release();
    if (postRtSurf)
        postRtSurf->Release();
    if (postRtTex)
        postRtTex->Release();
    if (defaultRtTex)
        defaultRtTex->Release();
    if (sysSurf)
        sysSurf->Release();
    if (managedIb)
        managedIb->Release();
    if (managedVb)
        managedVb->Release();
    if (managedTex)
        managedTex->Release();
    if (ps)
        ps->Release();
    if (vs)
        vs->Release();

    const ULONG remDev = dev->Release();
    const ULONG remD3d = d3dLost->Release();
    if (ok && okQueue && remDev == 0 && remD3d == 0)
    {
        std::printf("[PASS] TestControlledDeviceLossAndStartupFallback (ProbeFailure + DeviceLost + ResetRecreate + "
                    "ManagedAndShaderRecovery)\n");
        return true;
    }
    std::printf("[FAIL] TestControlledDeviceLossAndStartupFallback (ok=%d okQueue=%d remDev=%lu remD3d=%lu)\n",
                ok ? 1 : 0, okQueue ? 1 : 0, remDev, remD3d);
    return false;
}

bool TestRefractionCoalescingAndQueries(IDirect3D9 *d3d, HWND hwnd)
{
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferWidth = 256;
    pp.BackBufferHeight = 256;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;
    pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    pp.hDeviceWindow = hwnd;

    IDirect3DDevice9 *dev = nullptr;
    if (FAILED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev)) || !dev)
    {
        std::printf("[FAIL] TestRefractionCoalescingAndQueries: CreateDevice failed\n");
        return false;
    }

    bool ok = true;

    // 1. D3D9 Query capability + timestamp / occlusion / event contracts
    if (dev->CreateQuery(D3DQUERYTYPE_EVENT, nullptr) != D3D_OK ||
        dev->CreateQuery(D3DQUERYTYPE_OCCLUSION, nullptr) != D3D_OK ||
        dev->CreateQuery(D3DQUERYTYPE_TIMESTAMP, nullptr) != D3D_OK ||
        dev->CreateQuery(D3DQUERYTYPE_TIMESTAMPDISJOINT, nullptr) != D3D_OK ||
        dev->CreateQuery(D3DQUERYTYPE_TIMESTAMPFREQ, nullptr) != D3D_OK ||
        dev->CreateQuery(D3DQUERYTYPE_VCACHE, nullptr) != D3DERR_NOTAVAILABLE)
    {
        std::printf("[FAIL] TestRefractionCoalescingAndQueries: CreateQuery capability check mismatch\n");
        ok = false;
    }

    IDirect3DQuery9 *qEvent = nullptr;
    IDirect3DQuery9 *qOcc = nullptr;
    IDirect3DQuery9 *qDisjoint = nullptr;
    IDirect3DQuery9 *qFreq = nullptr;
    IDirect3DQuery9 *qT0 = nullptr;
    IDirect3DQuery9 *qT1 = nullptr;
    if (FAILED(dev->CreateQuery(D3DQUERYTYPE_EVENT, &qEvent)) ||
        FAILED(dev->CreateQuery(D3DQUERYTYPE_OCCLUSION, &qOcc)) ||
        FAILED(dev->CreateQuery(D3DQUERYTYPE_TIMESTAMPDISJOINT, &qDisjoint)) ||
        FAILED(dev->CreateQuery(D3DQUERYTYPE_TIMESTAMPFREQ, &qFreq)) ||
        FAILED(dev->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &qT0)) ||
        FAILED(dev->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &qT1)))
    {
        std::printf("[FAIL] TestRefractionCoalescingAndQueries: CreateQuery instance creation failed\n");
        ok = false;
    }
    else
    {
        qDisjoint->Issue(D3DISSUE_BEGIN);
        qT0->Issue(D3DISSUE_END);
        qOcc->Issue(D3DISSUE_BEGIN);
        dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF1030C0u, 1.0f, 0);
        dev->BeginScene();
        dev->SetRenderState(D3DRS_ZENABLE, FALSE);
        dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        dev->SetTexture(0, nullptr);
        dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
        dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
        struct Sub8B4490Vtx
        {
            float x, y, z, w;
            DWORD col;
            float u, v;
        };
        const Sub8B4490Vtx fullVis[4] = {
            {0.0f, 0.0f, 0.5f, 1.0f, 0xFF208040u, 0.0f, 0.0f},
            {256.0f, 0.0f, 0.5f, 1.0f, 0xFF208040u, 1.0f, 0.0f},
            {0.0f, 256.0f, 0.5f, 1.0f, 0xFF208040u, 0.0f, 1.0f},
            {256.0f, 256.0f, 0.5f, 1.0f, 0xFF208040u, 1.0f, 1.0f},
        };
        dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, fullVis, sizeof(Sub8B4490Vtx));
        dev->EndScene();
        qOcc->Issue(D3DISSUE_END);
        qT1->Issue(D3DISSUE_END);
        qFreq->Issue(D3DISSUE_END);
        qDisjoint->Issue(D3DISSUE_END);
        qEvent->Issue(D3DISSUE_END);

        auto pollData = [](IDirect3DQuery9 *q, void *out, DWORD bytes) -> bool
        {
            for (int spin = 0; spin < 200; ++spin)
            {
                const HRESULT hr = q->GetData(out, bytes, D3DGETDATA_FLUSH);
                if (hr == S_OK)
                    return true;
                if (hr != S_FALSE)
                    return false;
                Sleep(1);
            }
            return false;
        };

        BOOL evDone = FALSE, dj = TRUE;
        DWORD occPx = 0;
        UINT64 freq = 0, t0 = 0, t1 = 0;
        if (!pollData(qEvent, &evDone, sizeof(evDone)) || !evDone || !pollData(qOcc, &occPx, sizeof(occPx)) ||
            occPx == 0 || !pollData(qDisjoint, &dj, sizeof(dj)) || !pollData(qFreq, &freq, sizeof(freq)) || freq == 0 ||
            !pollData(qT0, &t0, sizeof(t0)) || !pollData(qT1, &t1, sizeof(t1)) || t1 < t0)
        {
            std::printf("[FAIL] TestRefractionCoalescingAndQueries: query readout failed ev=%d occ=%lu dj=%d freq=%llu "
                        "t0=%llu t1=%llu\n",
                        evDone, occPx, dj, freq, t0, t1);
            ok = false;
        }
    }
    if (qT1)
        qT1->Release();
    if (qT0)
        qT0->Release();
    if (qFreq)
        qFreq->Release();
    if (qDisjoint)
        qDisjoint->Release();
    if (qOcc)
        qOcc->Release();
    if (qEvent)
        qEvent->Release();

    // 2. BboShasi=0 StretchRect refraction coalescing & invalidation (sub_8CEE60 -> sub_8B6600 -> sub_8B4490)
    static const char *kRefractVsHlsl =
        "struct Vin { float4 pos : POSITION; float4 col : COLOR0; float2 uv : TEXCOORD0; };\n"
        "struct Vout { float4 pos : POSITION; float4 col : COLOR0; float2 uv : TEXCOORD0; };\n"
        "Vout main(Vin v) { Vout o; o.pos = v.pos; o.col = v.col; o.uv = v.uv; return o; }\n";
    static const char *kRefractPsHlsl = "sampler2D s0 : register(s0);\n"
                                        "float4 main(float4 col : COLOR0, float2 uv : TEXCOORD0) : COLOR0 { float4 c = "
                                        "tex2D(s0, uv); c.a = 1.0; return c; }\n";

    std::vector<DWORD> vsTok, psTok;
    IDirect3DVertexShader9 *vs = nullptr;
    IDirect3DPixelShader9 *ps = nullptr;
    IDirect3DTexture9 *rtTex = nullptr;
    IDirect3DSurface9 *rtSurf0 = nullptr;
    IDirect3DSurface9 *backBuf = nullptr;
    if (!CompileD3D9Bytecode(kRefractVsHlsl, "vs_2_0", vsTok) ||
        !CompileD3D9Bytecode(kRefractPsHlsl, "ps_2_0", psTok) || FAILED(dev->CreateVertexShader(vsTok.data(), &vs)) ||
        FAILED(dev->CreatePixelShader(psTok.data(), &ps)) ||
        FAILED(dev->CreateTexture(256, 256, 1, D3DUSAGE_RENDERTARGET, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &rtTex,
                                  nullptr)) ||
        FAILED(rtTex->GetSurfaceLevel(0, &rtSurf0)) ||
        FAILED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &backBuf)))
    {
        std::printf("[FAIL] TestRefractionCoalescingAndQueries: shader/surface setup failed\n");
        ok = false;
    }

    struct Sub8B4490Vtx
    {
        float x, y, z, w;
        DWORD col;
        float u, v;
    };
    const Sub8B4490Vtx clipQuad[4] = {
        {-0.5f, 0.5f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.25f, 0.25f},
        {0.5f, 0.5f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.75f, 0.25f},
        {-0.5f, -0.5f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.25f, 0.75f},
        {0.5f, -0.5f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.75f, 0.75f},
    };
    const Sub8B4490Vtx redScreenQuad[4] = {
        {0.0f, 0.0f, 0.5f, 1.0f, 0xFFE01010u, 0.0f, 0.0f},
        {256.0f, 0.0f, 0.5f, 1.0f, 0xFFE01010u, 1.0f, 0.0f},
        {0.0f, 256.0f, 0.5f, 1.0f, 0xFFE01010u, 0.0f, 1.0f},
        {256.0f, 256.0f, 0.5f, 1.0f, 0xFFE01010u, 1.0f, 1.0f},
    };

    if (ok)
    {
        dev->SetRenderTarget(0, backBuf);
        dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF1030C0u, 1.0f, 0);
        Synaptix::Client::Renderer::ResetBridgePerfCounters(dev);

        dev->BeginScene();
        dev->SetRenderState(D3DRS_ZENABLE, FALSE);
        dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
        for (int slot = 0; slot < 40; ++slot)
        {
            dev->StretchRect(backBuf, nullptr, rtSurf0, nullptr, D3DTEXF_LINEAR);
            dev->SetVertexShader(vs);
            dev->SetPixelShader(ps);
            dev->SetTexture(0, rtTex);
            dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, clipQuad, sizeof(Sub8B4490Vtx));
            dev->SetVertexShader(nullptr);
            dev->SetPixelShader(nullptr);
        }
        dev->EndScene();

        Synaptix::Renderer::RendererPerfCounters c1{};
        Synaptix::Client::Renderer::QueryBridgePerfCounters(dev, c1);
        if (c1.stretchRectExecuted != 1 || c1.stretchRectCoalesced != 39)
        {
            std::printf("[FAIL] TestRefractionCoalescingAndQueries: BboShasi=0 expected exec=1 coal=39, got exec=%llu "
                        "coal=%llu\n",
                        c1.stretchRectExecuted, c1.stretchRectCoalesced);
            ok = false;
        }

        // Draw a non-refraction solid red quad onto backBuf -> MUST invalidate snapshot!
        dev->BeginScene();
        dev->SetTexture(0, nullptr);
        dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
        dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, redScreenQuad, sizeof(Sub8B4490Vtx));
        dev->EndScene();

        dev->StretchRect(backBuf, nullptr, rtSurf0, nullptr, D3DTEXF_LINEAR);
        Synaptix::Renderer::RendererPerfCounters c2{};
        Synaptix::Client::Renderer::QueryBridgePerfCounters(dev, c2);
        if (c2.stretchRectExecuted != 2 || c2.stretchRectCoalesced != 39)
        {
            std::printf("[FAIL] TestRefractionCoalescingAndQueries: invalidation expected exec=2 coal=39, got "
                        "exec=%llu coal=%llu\n",
                        c2.stretchRectExecuted, c2.stretchRectCoalesced);
            ok = false;
        }

        // Read back rtSurf0 to verify bright red pixels (0 stale blue snapshot)
        IDirect3DSurface9 *sysSurf = nullptr;
        if (SUCCEEDED(
                dev->CreateOffscreenPlainSurface(256, 256, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &sysSurf, nullptr)) &&
            SUCCEEDED(dev->GetRenderTargetData(rtSurf0, sysSurf)))
        {
            D3DLOCKED_RECT lr{};
            if (SUCCEEDED(sysSurf->LockRect(&lr, nullptr, D3DLOCK_READONLY)))
            {
                const uint8_t *px = static_cast<const uint8_t *>(lr.pBits) + 128 * lr.Pitch + 128 * 4;
                if (px[2] < 200 || px[0] > 40)
                {
                    std::printf("[FAIL] TestRefractionCoalescingAndQueries: stale snapshot B=%u G=%u R=%u\n", px[0],
                                px[1], px[2]);
                    ok = false;
                }
                sysSurf->UnlockRect();
            }
            sysSurf->Release();
        }
        else
        {
            ok = false;
        }
    }

    // 3. BboShasi=1 self-sampling RTV+SRV coalescing & invalidation
    if (ok)
    {
        dev->SetRenderTarget(0, rtSurf0);
        dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF10B020u, 1.0f, 0);
        Synaptix::Client::Renderer::ResetBridgePerfCounters(dev);

        dev->BeginScene();
        dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
        for (int slot = 0; slot < 30; ++slot)
        {
            dev->SetVertexShader(vs);
            dev->SetPixelShader(ps);
            dev->SetTexture(0, rtTex);
            dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, clipQuad, sizeof(Sub8B4490Vtx));
            dev->SetVertexShader(nullptr);
            dev->SetPixelShader(nullptr);
        }
        dev->EndScene();

        Synaptix::Renderer::RendererPerfCounters c3{};
        Synaptix::Client::Renderer::QueryBridgePerfCounters(dev, c3);
        if (c3.srvSnapshotExecuted != 1 || c3.srvSnapshotCoalesced != 29)
        {
            std::printf("[FAIL] TestRefractionCoalescingAndQueries: BboShasi=1 expected snapExec=1 snapCoal=29, got "
                        "%llu/%llu\n",
                        c3.srvSnapshotExecuted, c3.srvSnapshotCoalesced);
            ok = false;
        }

        // Draw non-refraction quad onto rtSurf0, then self-sample again -> must take fresh snapshot (+1)
        dev->BeginScene();
        dev->SetTexture(0, nullptr);
        dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, redScreenQuad, sizeof(Sub8B4490Vtx));
        dev->SetVertexShader(vs);
        dev->SetPixelShader(ps);
        dev->SetTexture(0, rtTex);
        dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, clipQuad, sizeof(Sub8B4490Vtx));
        dev->SetVertexShader(nullptr);
        dev->SetPixelShader(nullptr);
        dev->SetTexture(0, nullptr);
        dev->EndScene();

        Synaptix::Renderer::RendererPerfCounters c4{};
        Synaptix::Client::Renderer::QueryBridgePerfCounters(dev, c4);
        if (c4.srvSnapshotExecuted != 2)
        {
            std::printf(
                "[FAIL] TestRefractionCoalescingAndQueries: BboShasi=1 invalidation expected snapExec=2, got %llu\n",
                c4.srvSnapshotExecuted);
            ok = false;
        }
        dev->SetRenderTarget(0, backBuf);
    }

    const bool okQueue = AssertInfoQueueClean(dev, "TestRefractionCoalescingAndQueries");
    if (backBuf)
        backBuf->Release();
    if (rtSurf0)
        rtSurf0->Release();
    if (rtTex)
        rtTex->Release();
    if (ps)
        ps->Release();
    if (vs)
        vs->Release();
    const ULONG rem = dev->Release();
    if (ok && okQueue && rem == 0)
    {
        std::printf("[PASS] TestRefractionCoalescingAndQueries (Queries + StretchRectCoalescing 1/39 + "
                    "SrvSnapshotCoalescing 1/29 + Invalidation)\n");
        return true;
    }
    std::printf("[FAIL] TestRefractionCoalescingAndQueries (ok=%d okQueue=%d rem=%lu)\n", ok ? 1 : 0, okQueue ? 1 : 0,
                rem);
    return false;
}

bool TestDrawPrimitiveUPBatchingAndOrdering(IDirect3D9 *d3d, HWND hwnd)
{
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferWidth = 256;
    pp.BackBufferHeight = 256;
    pp.EnableAutoDepthStencil = FALSE;
    pp.hDeviceWindow = hwnd;

    IDirect3DDevice9 *dev = nullptr;
    if (FAILED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev)) || !dev)
    {
        std::printf("[FAIL] TestDrawPrimitiveUPBatchingAndOrdering: CreateDevice failed\n");
        return false;
    }

    auto createSolidTex = [&](D3DCOLOR argb) -> IDirect3DTexture9 *
    {
        IDirect3DTexture9 *tex = nullptr;
        if (FAILED(dev->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex, nullptr)) || !tex)
            return nullptr;
        D3DLOCKED_RECT lr{};
        if (SUCCEEDED(tex->LockRect(0, &lr, nullptr, 0)))
        {
            for (int y = 0; y < 4; ++y)
            {
                auto *row = reinterpret_cast<DWORD *>(static_cast<uint8_t *>(lr.pBits) + y * lr.Pitch);
                for (int x = 0; x < 4; ++x)
                    row[x] = argb;
            }
            tex->UnlockRect(0);
        }
        return tex;
    };

    IDirect3DTexture9 *texCyan = createSolidTex(D3DCOLOR_ARGB(255, 0, 255, 255));
    IDirect3DTexture9 *texMagenta = createSolidTex(D3DCOLOR_ARGB(255, 255, 0, 255));
    IDirect3DSurface9 *offSurf = nullptr;
    dev->CreateRenderTarget(64, 64, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &offSurf, nullptr);
    IDirect3DSurface9 *backBuf = nullptr;
    dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &backBuf);

    bool ok = (texCyan != nullptr && texMagenta != nullptr && offSurf != nullptr && backBuf != nullptr);
    struct UpVtx
    {
        float x, y, z, rhw;
        DWORD col;
        float u, v;
    };
    auto makeListQuad = [](float x0, float y0, float x1, float y1, DWORD col, UpVtx out[6])
    {
        out[0] = {x0, y0, 0.5f, 1.0f, col, 0.0f, 0.0f};
        out[1] = {x1, y0, 0.5f, 1.0f, col, 1.0f, 0.0f};
        out[2] = {x1, y1, 0.5f, 1.0f, col, 1.0f, 1.0f};
        out[3] = {x0, y0, 0.5f, 1.0f, col, 0.0f, 0.0f};
        out[4] = {x1, y1, 0.5f, 1.0f, col, 1.0f, 1.0f};
        out[5] = {x0, y1, 0.5f, 1.0f, col, 0.0f, 1.0f};
    };

    if (ok)
    {
        dev->SetVertexShader(nullptr);
        dev->SetPixelShader(nullptr);
        dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
        dev->SetRenderState(D3DRS_ZENABLE, FALSE);
        dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
        dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        dev->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);

        // Part 1: Consecutive TriangleList, TriangleFan, TriangleStrip batching
        Synaptix::Client::Renderer::ResetBridgePerfCounters(dev);
        dev->Clear(0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_ARGB(255, 0, 0, 0), 1.0f, 0);
        dev->BeginScene();
        dev->SetTexture(0, nullptr);

        for (int i = 0; i < 4; ++i)
        {
            UpVtx q[6]{};
            const float x0 = 8.0f + i * 32.0f;
            makeListQuad(x0, 8.0f, x0 + 24.0f, 32.0f, D3DCOLOR_ARGB(255, 200, 40, 20), q);
            dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, q, sizeof(UpVtx));
        }
        for (int i = 0; i < 3; ++i)
        {
            const float x0 = 8.0f + i * 32.0f;
            const UpVtx fan[4] = {
                {x0, 48.0f, 0.5f, 1.0f, D3DCOLOR_ARGB(255, 20, 220, 40), 0.0f, 0.0f},
                {x0 + 24.0f, 48.0f, 0.5f, 1.0f, D3DCOLOR_ARGB(255, 20, 220, 40), 1.0f, 0.0f},
                {x0 + 24.0f, 72.0f, 0.5f, 1.0f, D3DCOLOR_ARGB(255, 20, 220, 40), 1.0f, 1.0f},
                {x0, 72.0f, 0.5f, 1.0f, D3DCOLOR_ARGB(255, 20, 220, 40), 0.0f, 1.0f},
            };
            dev->DrawPrimitiveUP(D3DPT_TRIANGLEFAN, 2, fan, sizeof(UpVtx));
        }
        for (int i = 0; i < 3; ++i)
        {
            const float x0 = 8.0f + i * 32.0f;
            const UpVtx strip[4] = {
                {x0, 88.0f, 0.5f, 1.0f, D3DCOLOR_ARGB(255, 30, 80, 240), 0.0f, 0.0f},
                {x0 + 24.0f, 88.0f, 0.5f, 1.0f, D3DCOLOR_ARGB(255, 30, 80, 240), 1.0f, 0.0f},
                {x0, 112.0f, 0.5f, 1.0f, D3DCOLOR_ARGB(255, 30, 80, 240), 0.0f, 1.0f},
                {x0 + 24.0f, 112.0f, 0.5f, 1.0f, D3DCOLOR_ARGB(255, 30, 80, 240), 1.0f, 1.0f},
            };
            dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, strip, sizeof(UpVtx));
        }
        dev->EndScene();

        Synaptix::Renderer::RendererPerfCounters cBatch{};
        Synaptix::Client::Renderer::QueryBridgePerfCounters(dev, cBatch);
        if (cBatch.dpupBatchedDraws == 0 || cBatch.dpupBatchFlushes > 4)
        {
            std::printf("[FAIL] TestDrawPrimitiveUPBatchingAndOrdering: batched=%llu flushes=%llu\n",
                        cBatch.dpupBatchedDraws, cBatch.dpupBatchFlushes);
            ok = false;
        }

        std::vector<uint8_t> px;
        uint32_t w = 0, h = 0;
        if (!ReadBackBridgeBackBuffer(dev, px, w, h) || w != 256 || h != 256)
        {
            ok = false;
        }
        else
        {
            auto checkPx = [&](int x, int y, uint8_t r, uint8_t g, uint8_t b, const char *label)
            {
                const size_t idx = (static_cast<size_t>(y) * w + static_cast<size_t>(x)) * 4u;
                if (px[idx + 2] != r || px[idx + 1] != g || px[idx + 0] != b)
                {
                    std::printf("[FAIL] TestDrawPrimitiveUPBatchingAndOrdering (%s @ %d,%d): got RGB=(%u,%u,%u) "
                                "expected (%u,%u,%u)\n",
                                label, x, y, px[idx + 2], px[idx + 1], px[idx + 0], r, g, b);
                    ok = false;
                }
            };
            checkPx(20, 20, 200, 40, 20, "TriangleList[0]");
            checkPx(116, 20, 200, 40, 20, "TriangleList[3]");
            checkPx(20, 60, 20, 220, 40, "TriangleFan[0]");
            checkPx(84, 60, 20, 220, 40, "TriangleFan[2]");
            checkPx(20, 100, 30, 80, 240, "TriangleStrip[0]");
            checkPx(84, 100, 30, 80, 240, "TriangleStrip[2]");
        }
        dev->Present(nullptr, nullptr, nullptr, nullptr);

        // Part 2: Flush ordering across Texture, RenderState, Clear, StretchRect, EndScene, Present
        dev->Clear(0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_ARGB(255, 0, 0, 0), 1.0f, 0);
        dev->BeginScene();
        UpVtx qTexA[6]{}, qTexB[6]{}, qBlend[6]{}, qBeforeClear[6]{}, qAfterClear[6]{};
        makeListQuad(8.0f, 8.0f, 40.0f, 40.0f, D3DCOLOR_ARGB(255, 255, 255, 255), qTexA);
        makeListQuad(48.0f, 8.0f, 80.0f, 40.0f, D3DCOLOR_ARGB(255, 255, 255, 255), qTexB);
        makeListQuad(88.0f, 8.0f, 120.0f, 40.0f, D3DCOLOR_ARGB(128, 255, 255, 255), qBlend);
        makeListQuad(8.0f, 128.0f, 56.0f, 176.0f, D3DCOLOR_ARGB(255, 255, 0, 0), qBeforeClear);
        makeListQuad(64.0f, 128.0f, 112.0f, 176.0f, D3DCOLOR_ARGB(255, 0, 255, 0), qAfterClear);

        // Texture switch flush
        dev->SetTexture(0, texCyan);
        dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, qTexA, sizeof(UpVtx));
        dev->SetTexture(0, texMagenta);
        dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, qTexB, sizeof(UpVtx));

        // State switch flush (alpha blend on -> 50% white over black = ~128)
        dev->SetTexture(0, nullptr);
        dev->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        dev->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        dev->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, qBlend, sizeof(UpVtx));
        dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);

        // Draw red, then Clear whole target to blue, then draw green
        dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, qBeforeClear, sizeof(UpVtx));
        const RECT srcRect{0, 0, 64, 64};
        dev->StretchRect(backBuf, &srcRect, offSurf, nullptr, D3DTEXF_POINT);
        dev->Clear(0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_ARGB(255, 0, 0, 128), 1.0f, 0);
        dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, qAfterClear, sizeof(UpVtx));
        dev->EndScene();

        if (!ReadBackBridgeBackBuffer(dev, px, w, h) || w != 256 || h != 256)
        {
            ok = false;
        }
        else
        {
            const size_t idxRedCleared = (static_cast<size_t>(150) * w + 30u) * 4u;
            const size_t idxGreen = (static_cast<size_t>(150) * w + 88u) * 4u;
            if (px[idxRedCleared + 2] != 0 || px[idxRedCleared + 1] != 0 || px[idxRedCleared + 0] != 128)
            {
                std::printf(
                    "[FAIL] TestDrawPrimitiveUPBatchingAndOrdering: Clear did not flush prior DPUP (got %u,%u,%u)\n",
                    px[idxRedCleared + 2], px[idxRedCleared + 1], px[idxRedCleared + 0]);
                ok = false;
            }
            if (px[idxGreen + 2] != 0 || px[idxGreen + 1] != 255 || px[idxGreen + 0] != 0)
            {
                std::printf("[FAIL] TestDrawPrimitiveUPBatchingAndOrdering: post-Clear DPUP mismatch (got %u,%u,%u)\n",
                            px[idxGreen + 2], px[idxGreen + 1], px[idxGreen + 0]);
                ok = false;
            }
        }
        dev->Present(nullptr, nullptr, nullptr, nullptr);
    }

    const bool okQueue = AssertInfoQueueClean(dev, "TestDrawPrimitiveUPBatchingAndOrdering");
    if (backBuf)
        backBuf->Release();
    if (offSurf)
        offSurf->Release();
    if (texMagenta)
        texMagenta->Release();
    if (texCyan)
        texCyan->Release();
    const ULONG rem = dev->Release();
    if (ok && okQueue && rem == 0)
    {
        std::printf("[PASS] TestDrawPrimitiveUPBatchingAndOrdering\n");
        return true;
    }
    return false;
}

bool TestFFWorldPassSplitAndSpecializedVS(IDirect3D9 *d3d, HWND hwnd)
{
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferWidth = 256;
    pp.BackBufferHeight = 256;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;
    pp.hDeviceWindow = hwnd;

    IDirect3DDevice9 *dev = nullptr;
    if (FAILED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev)) || !dev)
    {
        std::printf("[FAIL] TestFFWorldPassSplitAndSpecializedVS: CreateDevice failed\n");
        return false;
    }

    auto createSolidTex = [&](D3DCOLOR argb) -> IDirect3DTexture9 *
    {
        IDirect3DTexture9 *tex = nullptr;
        if (FAILED(dev->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex, nullptr)) || !tex)
            return nullptr;
        D3DLOCKED_RECT lr{};
        if (SUCCEEDED(tex->LockRect(0, &lr, nullptr, 0)))
        {
            for (int y = 0; y < 4; ++y)
            {
                auto *row = reinterpret_cast<DWORD *>(static_cast<uint8_t *>(lr.pBits) + y * lr.Pitch);
                for (int x = 0; x < 4; ++x)
                    row[x] = argb;
            }
            tex->UnlockRect(0);
        }
        return tex;
    };

    IDirect3DTexture9 *tex0 = createSolidTex(D3DCOLOR_ARGB(255, 100, 120, 40));
    IDirect3DTexture9 *tex1 = createSolidTex(D3DCOLOR_ARGB(255, 50, 60, 80));
    bool ok = (tex0 != nullptr && tex1 != nullptr);

    if (ok)
    {
        const D3DMATRIX id = Synaptix::Client::Renderer::MakeIdentityD3DMatrix();
        D3DMATRIX w1 = id;
        w1._41 = -0.35f;
        D3DMATRIX w2 = id;
        w2._41 = 0.35f;

        dev->SetVertexShader(nullptr);
        dev->SetPixelShader(nullptr);
        dev->SetTransform(D3DTS_VIEW, &id);
        dev->SetTransform(D3DTS_PROJECTION, &id);
        dev->SetRenderState(D3DRS_ZENABLE, FALSE);
        dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);

        // 1. Unlit 3D: SetTransform(WORLD) twice without changing VIEW/PROJECTION
        // Use a vertex buffer so DrawPrimitive tests ffWorldCb vs ffPassCb split without UP world-baking coalescing.
        struct UnlitVtx
        {
            float x, y, z;
            DWORD col;
        };
        const UnlitVtx tri[3] = {
            {-0.2f, -0.2f, 0.5f, D3DCOLOR_ARGB(255, 220, 40, 40)},
            {0.2f, -0.2f, 0.5f, D3DCOLOR_ARGB(255, 220, 40, 40)},
            {0.0f, 0.2f, 0.5f, D3DCOLOR_ARGB(255, 220, 40, 40)},
        };
        IDirect3DVertexBuffer9 *vbSplit = nullptr;
        void *vbData = nullptr;
        if (FAILED(dev->CreateVertexBuffer(sizeof(tri), 0, D3DFVF_XYZ | D3DFVF_DIFFUSE, D3DPOOL_MANAGED, &vbSplit,
                                           nullptr)) ||
            !vbSplit || FAILED(vbSplit->Lock(0, sizeof(tri), &vbData, 0)))
        {
            std::printf("[FAIL] TestFFWorldPassSplitAndSpecializedVS: CreateVertexBuffer/Lock failed\n");
            if (vbSplit)
                vbSplit->Release();
            ok = false;
        }
        else
        {
            std::memcpy(vbData, tri, sizeof(tri));
            vbSplit->Unlock();

            dev->SetRenderState(D3DRS_LIGHTING, FALSE);
            dev->SetRenderState(D3DRS_FOGENABLE, FALSE);
            dev->SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE);
            dev->SetTexture(0, nullptr);
            dev->SetTexture(1, nullptr);
            dev->SetStreamSource(0, vbSplit, 0, sizeof(UnlitVtx));

            Synaptix::Client::Renderer::ResetBridgePerfCounters(dev);
            dev->Clear(0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_ARGB(255, 0, 0, 0), 1.0f, 0);
            dev->BeginScene();
            dev->SetTransform(D3DTS_WORLD, &w1);
            dev->DrawPrimitive(D3DPT_TRIANGLELIST, 0, 1);
            dev->SetTransform(D3DTS_WORLD, &w2);
            dev->DrawPrimitive(D3DPT_TRIANGLELIST, 0, 1);
            dev->EndScene();
            dev->SetStreamSource(0, nullptr, 0, 0);
            vbSplit->Release();

            Synaptix::Renderer::RendererPerfCounters cSplit{};
            Synaptix::Client::Renderer::QueryBridgePerfCounters(dev, cSplit);
            if (cSplit.ffWorldCbMaps < 2 || cSplit.ffPassCbMaps != 1)
            {
                std::printf("[FAIL] TestFFWorldPassSplitAndSpecializedVS: expected ffWorldCbMaps>=2, ffPassCbMaps==1, "
                            "got world=%llu pass=%llu\n",
                            cSplit.ffWorldCbMaps, cSplit.ffPassCbMaps);
                ok = false;
            }
            dev->Present(nullptr, nullptr, nullptr, nullptr);
        }

        // 2. Lit + Fogged + Transformed + Multi-stage specialized FFDynamicVS paths
        D3DLIGHT9 light{};
        light.Type = D3DLIGHT_DIRECTIONAL;
        light.Diffuse = {1.0f, 1.0f, 1.0f, 1.0f};
        light.Direction = {0.0f, 0.0f, 1.0f};
        dev->SetLight(0, &light);
        dev->LightEnable(0, TRUE);
        D3DMATERIAL9 mat{};
        mat.Diffuse = {1.0f, 1.0f, 1.0f, 1.0f};
        dev->SetMaterial(&mat);

        const Vertex3D litTri[3] = {
            {-0.3f, -0.3f, 0.5f, 0.0f, 0.0f, -1.0f, D3DCOLOR_ARGB(255, 255, 255, 255), 0.0f, 0.0f},
            {0.3f, -0.3f, 0.5f, 0.0f, 0.0f, -1.0f, D3DCOLOR_ARGB(255, 255, 255, 255), 1.0f, 0.0f},
            {0.0f, 0.3f, 0.5f, 0.0f, 0.0f, -1.0f, D3DCOLOR_ARGB(255, 255, 255, 255), 0.5f, 1.0f},
        };

        dev->Clear(0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_ARGB(255, 0, 0, 0), 1.0f, 0);
        dev->BeginScene();
        dev->SetTransform(D3DTS_WORLD, &id);
        dev->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1);
        dev->SetRenderState(D3DRS_LIGHTING, TRUE);
        dev->SetRenderState(D3DRS_FOGENABLE, TRUE);
        dev->SetRenderState(D3DRS_FOGVERTEXMODE, D3DFOG_LINEAR);
        const float fogStart = 0.0f, fogEnd = 2.0f;
        dev->SetRenderState(D3DRS_FOGSTART, *reinterpret_cast<const DWORD *>(&fogStart));
        dev->SetRenderState(D3DRS_FOGEND, *reinterpret_cast<const DWORD *>(&fogEnd));
        dev->SetRenderState(D3DRS_FOGCOLOR, D3DCOLOR_ARGB(255, 16, 32, 64));
        dev->SetTexture(0, tex0);
        dev->SetTexture(1, tex1);
        dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
        dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        dev->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
        dev->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_ADD);
        dev->SetTextureStageState(1, D3DTSS_COLORARG1, D3DTA_CURRENT);
        dev->SetTextureStageState(1, D3DTSS_COLORARG2, D3DTA_TEXTURE);
        dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, litTri, sizeof(Vertex3D));

        // Transformed PositionT
        const Vertex2D ptQuad[4] = {
            {10.0f, 10.0f, 0.5f, 1.0f, D3DCOLOR_ARGB(255, 255, 255, 255), 0.0f, 0.0f},
            {42.0f, 10.0f, 0.5f, 1.0f, D3DCOLOR_ARGB(255, 255, 255, 255), 1.0f, 0.0f},
            {42.0f, 42.0f, 0.5f, 1.0f, D3DCOLOR_ARGB(255, 255, 255, 255), 1.0f, 1.0f},
            {10.0f, 42.0f, 0.5f, 1.0f, D3DCOLOR_ARGB(255, 255, 255, 255), 0.0f, 1.0f},
        };
        dev->SetRenderState(D3DRS_LIGHTING, FALSE);
        dev->SetRenderState(D3DRS_FOGENABLE, FALSE);
        dev->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        dev->SetTexture(1, nullptr);
        dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
        dev->DrawPrimitiveUP(D3DPT_TRIANGLEFAN, 2, ptQuad, sizeof(Vertex2D));
        dev->EndScene();

        std::vector<uint8_t> px;
        uint32_t w = 0, h = 0;
        if (!ReadBackBridgeBackBuffer(dev, px, w, h) || w != 256 || h != 256)
        {
            ok = false;
        }
        else
        {
            const size_t idxPt = (static_cast<size_t>(26) * w + 26u) * 4u;
            if (px[idxPt + 2] != 100 || px[idxPt + 1] != 120 || px[idxPt + 0] != 40)
            {
                std::printf("[FAIL] TestFFWorldPassSplitAndSpecializedVS: PositionT pixel mismatch (%u,%u,%u)\n",
                            px[idxPt + 2], px[idxPt + 1], px[idxPt + 0]);
                ok = false;
            }
        }
        dev->Present(nullptr, nullptr, nullptr, nullptr);
    }

    const bool okQueue = AssertInfoQueueClean(dev, "TestFFWorldPassSplitAndSpecializedVS");
    if (tex1)
        tex1->Release();
    if (tex0)
        tex0->Release();
    const ULONG rem = dev->Release();
    if (ok && okQueue && rem == 0)
    {
        std::printf("[PASS] TestFFWorldPassSplitAndSpecializedVS\n");
        return true;
    }
    return false;
}

bool TestDynamicVBLockPaths(IDirect3D9 *d3d, HWND hwnd)
{
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferWidth = 256;
    pp.BackBufferHeight = 256;
    pp.EnableAutoDepthStencil = FALSE;
    pp.hDeviceWindow = hwnd;

    IDirect3DDevice9 *dev = nullptr;
    if (FAILED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev)) || !dev)
    {
        std::printf("[FAIL] TestDynamicVBLockPaths: CreateDevice failed\n");
        return false;
    }

    struct Vtx
    {
        float x, y, z, rhw;
        DWORD col;
    };
    IDirect3DVertexBuffer9 *vb = nullptr;
    bool ok = SUCCEEDED(dev->CreateVertexBuffer(sizeof(Vtx) * 16, D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY,
                                                D3DFVF_XYZRHW | D3DFVF_DIFFUSE, D3DPOOL_DEFAULT, &vb, nullptr)) &&
              vb != nullptr;
    if (ok)
    {
        Synaptix::Client::Renderer::ResetBridgePerfCounters(dev);

        void *ptr = nullptr;
        if (SUCCEEDED(vb->Lock(0, sizeof(Vtx) * 3, &ptr, D3DLOCK_DISCARD)) && ptr)
        {
            auto *v = static_cast<Vtx *>(ptr);
            v[0] = {10.0f, 10.0f, 0.5f, 1.0f, D3DCOLOR_ARGB(255, 255, 40, 40)};
            v[1] = {90.0f, 10.0f, 0.5f, 1.0f, D3DCOLOR_ARGB(255, 255, 40, 40)};
            v[2] = {10.0f, 90.0f, 0.5f, 1.0f, D3DCOLOR_ARGB(255, 255, 40, 40)};
            vb->Unlock();
        }
        else
        {
            ok = false;
        }

        if (SUCCEEDED(vb->Lock(sizeof(Vtx) * 3, sizeof(Vtx) * 3, &ptr, D3DLOCK_NOOVERWRITE)) && ptr)
        {
            auto *v = static_cast<Vtx *>(ptr);
            v[0] = {120.0f, 120.0f, 0.5f, 1.0f, D3DCOLOR_ARGB(255, 40, 255, 40)};
            v[1] = {200.0f, 120.0f, 0.5f, 1.0f, D3DCOLOR_ARGB(255, 40, 255, 40)};
            v[2] = {120.0f, 200.0f, 0.5f, 1.0f, D3DCOLOR_ARGB(255, 40, 255, 40)};
            vb->Unlock();
        }
        else
        {
            ok = false;
        }

        dev->SetVertexShader(nullptr);
        dev->SetPixelShader(nullptr);
        dev->SetTexture(0, nullptr);
        dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
        dev->SetRenderState(D3DRS_ZENABLE, FALSE);
        dev->SetStreamSource(0, vb, 0, sizeof(Vtx));

        dev->Clear(0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_ARGB(255, 0, 0, 0), 1.0f, 0);
        dev->BeginScene();
        dev->DrawPrimitive(D3DPT_TRIANGLELIST, 0, 1);
        dev->DrawPrimitive(D3DPT_TRIANGLELIST, 3, 1);
        dev->EndScene();

        Synaptix::Renderer::RendererPerfCounters cLock{};
        Synaptix::Client::Renderer::QueryBridgePerfCounters(dev, cLock);
        if (cLock.dynamicVbDirectMaps < 2 || cLock.shadowBufferLocks != 0)
        {
            std::printf("[FAIL] TestDynamicVBLockPaths: dynamicVbDirectMaps=%llu shadowBufferLocks=%llu\n",
                        cLock.dynamicVbDirectMaps, cLock.shadowBufferLocks);
            ok = false;
        }

        std::vector<uint8_t> px;
        uint32_t w = 0, h = 0;
        if (!ReadBackBridgeBackBuffer(dev, px, w, h) || w != 256 || h != 256)
        {
            ok = false;
        }
        else
        {
            const size_t idx0 = (static_cast<size_t>(25) * w + 25u) * 4u;
            const size_t idx1 = (static_cast<size_t>(135) * w + 135u) * 4u;
            if (px[idx0 + 2] != 255 || px[idx0 + 1] != 40 || px[idx0 + 0] != 40 || px[idx1 + 2] != 40 ||
                px[idx1 + 1] != 255 || px[idx1 + 0] != 40)
            {
                std::printf("[FAIL] TestDynamicVBLockPaths: pixel mismatch\n");
                ok = false;
            }
        }
        dev->Present(nullptr, nullptr, nullptr, nullptr);
    }

    const bool okQueue = AssertInfoQueueClean(dev, "TestDynamicVBLockPaths");
    if (vb)
        vb->Release();
    const ULONG rem = dev->Release();
    if (ok && okQueue && rem == 0)
    {
        std::printf("[PASS] TestDynamicVBLockPaths\n");
        return true;
    }
    return false;
}

bool BenchmarkState20Throughput(IDirect3D9 *d3d, HWND hwnd)
{
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferWidth = 512;
    pp.BackBufferHeight = 512;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;
    pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    pp.hDeviceWindow = hwnd;

    IDirect3DDevice9 *dev = nullptr;
    if (FAILED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev)) || !dev)
    {
        return false;
    }

    // Create 4 textures, offscreen RT, static VB/IB, and programmable VS+PS
    IDirect3DTexture9 *tex[4]{};
    for (int i = 0; i < 4; ++i)
    {
        if (FAILED(dev->CreateTexture(32, 32, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex[i], nullptr)))
        {
            dev->Release();
            return false;
        }
        D3DLOCKED_RECT lr{};
        if (SUCCEEDED(tex[i]->LockRect(0, &lr, nullptr, 0)))
        {
            std::memset(lr.pBits, 0x80 + i * 20, lr.Pitch * 32);
            tex[i]->UnlockRect(0);
        }
    }

    IDirect3DSurface9 *offscreenRt = nullptr;
    dev->CreateRenderTarget(256, 256, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &offscreenRt, nullptr);

    struct BenchVtx
    {
        float x, y, z, nx, ny, nz, u, v;
    };
    struct BenchUpVtx
    {
        float x, y, z, rhw;
        DWORD col;
        float u, v;
    };
    IDirect3DVertexBuffer9 *vb = nullptr;
    IDirect3DIndexBuffer9 *ib = nullptr;
    dev->CreateVertexBuffer(sizeof(BenchVtx) * 32, D3DUSAGE_WRITEONLY, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1,
                            D3DPOOL_DEFAULT, &vb, nullptr);
    dev->CreateIndexBuffer(sizeof(uint16_t) * 12, D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_DEFAULT, &ib, nullptr);
    void *ptr = nullptr;
    if (SUCCEEDED(vb->Lock(0, 0, &ptr, 0)))
    {
        std::memset(ptr, 0, sizeof(BenchVtx) * 32);
        vb->Unlock();
    }
    if (SUCCEEDED(ib->Lock(0, 0, &ptr, 0)))
    {
        uint16_t *idx = static_cast<uint16_t *>(ptr);
        for (uint16_t i = 0; i < 12; ++i)
            idx[i] = i % 4;
        ib->Unlock();
    }

    // Minimal SM 2.0 VS (oPos = m4x4(v0, c0), oT0 = v1) + PS 2.0 (texld r0, t0, s0; mul r0, r0, c0)
    const DWORD vsTokens[] = {0xFFFE0200u, 0x0200001Fu, 0x80000000u, 0x900F0000u, // dcl_position v0
                              0x0200001Fu, 0x80000005u, 0x900F0001u,              // dcl_texcoord v1
                              0x03000014u, 0xC00F0000u, 0x90E40000u, 0xA0E40000u, // m4x4 oPos, v0, c0
                              0x02000001u, 0xE00F0000u, 0x90E40001u,              // mov oT0, v1
                              0x0000FFFFu};
    const DWORD psTokens[] = {0xFFFF0200u, 0x0200001Fu, 0x80000000u, 0xB0030000u, // dcl t0.xy
                              0x0200001Fu, 0x90000000u, 0xA00F0800u,              // dcl_2d s0
                              0x03000042u, 0x800F0000u, 0xB0E40000u, 0xA0E40800u, // texld r0, t0, s0
                              0x03000005u, 0x800F0000u, 0x80E40000u, 0xA0E40000u, // mul r0, r0, c0
                              0x02000001u, 0x800F0800u, 0x80E40000u,              // mov oC0, r0
                              0x0000FFFFu};
    IDirect3DVertexShader9 *vs = nullptr;
    IDirect3DPixelShader9 *ps = nullptr;
    dev->CreateVertexShader(vsTokens, &vs);
    dev->CreatePixelShader(psTokens, &ps);

    const BenchUpVtx upQuad[4] = {
        {0.0f, 0.0f, 0.0f, 1.0f, 0xFFFFFFFFu, 0.0f, 0.0f},
        {32.0f, 0.0f, 0.0f, 1.0f, 0xFFFFFFFFu, 1.0f, 0.0f},
        {32.0f, 32.0f, 0.0f, 1.0f, 0xFFFFFFFFu, 1.0f, 1.0f},
        {0.0f, 32.0f, 0.0f, 1.0f, 0xFFFFFFFFu, 0.0f, 1.0f},
    };
    D3DMATRIX mat = Synaptix::Client::Renderer::MakeIdentityD3DMatrix();
    float constMat[64]{};
    constMat[0] = constMat[5] = constMat[10] = constMat[15] = 1.0f;
    float psTint[4] = {1.0f, 1.0f, 1.0f, 1.0f};

    double tOff = 0.0, tFf = 0.0, tPs = 0.0, tUp = 0.0, tSb = 0.0, tPres = 0.0;
    double oRt1 = 0.0, oClr = 0.0, oDip = 0.0, oRt2 = 0.0;
    auto runFrame = [&](bool measurePhases)
    {
        LARGE_INTEGER p0{}, p1{}, p2{}, p3{}, p4{}, p5{}, p6{};
        LARGE_INTEGER q1{}, q2{}, q3{};
        if (measurePhases)
            QueryPerformanceCounter(&p0);
        IDirect3DSurface9 *mainRt = nullptr;
        dev->GetRenderTarget(0, &mainRt);
        if (offscreenRt)
        {
            dev->SetRenderTarget(0, offscreenRt);
            if (measurePhases)
                QueryPerformanceCounter(&q1);
            dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF000000u, 1.0f, 0);
            if (measurePhases)
                QueryPerformanceCounter(&q2);
            dev->BeginScene();
            dev->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
            dev->SetStreamSource(0, vb, 0, sizeof(BenchVtx));
            dev->SetIndices(ib);
            dev->SetTexture(0, tex[0]);
            for (int d = 0; d < 100; ++d)
            {
                dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, 4, 0, 2);
            }
            dev->EndScene();
            if (measurePhases)
                QueryPerformanceCounter(&q3);
            dev->SetRenderTarget(0, mainRt);
        }
        if (mainRt)
            mainRt->Release();
        if (measurePhases)
        {
            QueryPerformanceCounter(&p1);
            oRt1 += static_cast<double>(q1.QuadPart - p0.QuadPart);
            oClr += static_cast<double>(q2.QuadPart - q1.QuadPart);
            oDip += static_cast<double>(q3.QuadPart - q2.QuadPart);
            oRt2 += static_cast<double>(p1.QuadPart - q3.QuadPart);
        }

        dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF101018u, 1.0f, 0);
        dev->BeginScene();
        dev->SetTransform(D3DTS_VIEW, &mat);
        dev->SetTransform(D3DTS_PROJECTION, &mat);
        dev->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
        dev->SetStreamSource(0, vb, 0, sizeof(BenchVtx));
        dev->SetIndices(ib);
        for (int d = 0; d < 1200; ++d)
        {
            if ((d % 3) == 0)
            {
                mat._41 = static_cast<float>(d & 15) * 0.01f;
                dev->SetTransform(D3DTS_WORLD, &mat);
                dev->SetTexture(0, tex[d & 3]);
            }
            dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, 4, 0, 2);
        }
        dev->EndScene();
        if (measurePhases)
            QueryPerformanceCounter(&p2);

        dev->BeginScene();
        if (vs && ps)
        {
            dev->SetVertexShader(vs);
            dev->SetPixelShader(ps);
            dev->SetPixelShaderConstantF(0, psTint, 1);
            for (int d = 0; d < 600; ++d)
            {
                if ((d % 2) == 0)
                {
                    constMat[3] = static_cast<float>(d & 7) * 0.01f;
                    dev->SetVertexShaderConstantF(0, constMat, 16);
                    dev->SetTexture(0, tex[d & 3]);
                }
                dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, 4, 0, 2);
            }
            dev->SetVertexShader(nullptr);
            dev->SetPixelShader(nullptr);
        }
        dev->EndScene();
        if (measurePhases)
            QueryPerformanceCounter(&p3);

        dev->BeginScene();
        dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
        for (int u = 0; u < 400; ++u)
        {
            if ((u % 4) == 0)
                dev->SetTexture(0, tex[u & 3]);
            dev->DrawPrimitiveUP(D3DPT_TRIANGLEFAN, 2, upQuad, sizeof(BenchUpVtx));
        }
        if (measurePhases)
            QueryPerformanceCounter(&p4);
        for (int sbIdx = 0; sbIdx < 25; ++sbIdx)
        {
            IDirect3DStateBlock9 *sb = nullptr;
            if (SUCCEEDED(dev->CreateStateBlock(D3DSBT_ALL, &sb)) && sb)
            {
                sb->Capture();
                dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
                dev->SetTexture(0, tex[sbIdx & 3]);
                dev->DrawPrimitiveUP(D3DPT_TRIANGLEFAN, 2, upQuad, sizeof(BenchUpVtx));
                sb->Apply();
                sb->Release();
            }
        }
        dev->EndScene();
        if (measurePhases)
            QueryPerformanceCounter(&p5);
        dev->Present(nullptr, nullptr, nullptr, nullptr);
        if (measurePhases)
        {
            QueryPerformanceCounter(&p6);
            tOff += static_cast<double>(p1.QuadPart - p0.QuadPart);
            tFf += static_cast<double>(p2.QuadPart - p1.QuadPart);
            tPs += static_cast<double>(p3.QuadPart - p2.QuadPart);
            tUp += static_cast<double>(p4.QuadPart - p3.QuadPart);
            tSb += static_cast<double>(p5.QuadPart - p4.QuadPart);
            tPres += static_cast<double>(p6.QuadPart - p5.QuadPart);
        }
    };

    runFrame(false); // warmup shader compilation
    LARGE_INTEGER freq{}, t0{}, t1{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);
    constexpr int kFrames = 20;
    for (int f = 0; f < kFrames; ++f)
    {
        runFrame(true);
    }
    QueryPerformanceCounter(&t1);
    const double totalMs = static_cast<double>(t1.QuadPart - t0.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart);
    const double perFrameMs = totalMs / kFrames;
    const double toPerFrameMs = 1000.0 / (static_cast<double>(freq.QuadPart) * kFrames);
    std::printf("[BENCH] BenchmarkState20Throughput (%d frames): %.2f ms/frame (%.1f FPS) "
                "[off=%.2f(rt1=%.2f,clr=%.2f,dip=%.2f,rt2=%.2f) ff=%.2f ps=%.2f up=%.2f sb=%.2f pres=%.2f]\n",
                kFrames, perFrameMs, perFrameMs > 0.0 ? 1000.0 / perFrameMs : 0.0, tOff * toPerFrameMs,
                oRt1 * toPerFrameMs, oClr * toPerFrameMs, oDip * toPerFrameMs, oRt2 * toPerFrameMs, tFf * toPerFrameMs,
                tPs * toPerFrameMs, tUp * toPerFrameMs, tSb * toPerFrameMs, tPres * toPerFrameMs);

    const bool okQueue = AssertInfoQueueClean(dev, "BenchmarkState20Throughput");
    if (vs)
        vs->Release();
    if (ps)
        ps->Release();
    if (offscreenRt)
        offscreenRt->Release();
    ib->Release();
    vb->Release();
    for (int i = 0; i < 4; ++i)
        tex[i]->Release();
    const ULONG rem = dev->Release();
    return okQueue && rem == 0;
}

bool RunReleaseMicrobenchmarks()
{
    TestWindow wndRel;
    if (!wndRel.Create(L"D3D9BridgeBenchRel", 1366, 768, L"SynaptixD3D9BenchRelWnd"))
    {
        return false;
    }
    Synaptix::Client::Renderer::BridgeOptions opts{};
    opts.enableDebugLayer = false;
    opts.forcePresentInterval = 0;
    IDirect3D9 *d3dRel = Synaptix::Client::Renderer::CreateDirect3D9(D3D_SDK_VERSION, opts);
    if (!d3dRel)
    {
        return false;
    }

    bool ok = true;

    // A. Release-mode State=20 general throughput (2,325 draws/frame @ 512x512, matching BenchmarkState20Throughput)
    if (!BenchmarkState20Throughput(d3dRel, wndRel.hwnd))
    {
        ok = false;
    }

    // B. Release-mode 100-slot azirang_* StretchRect + pFraction simulation at 1366x768 (BboShasi=0)
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferWidth = 1366;
    pp.BackBufferHeight = 768;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;
    pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    pp.hDeviceWindow = wndRel.hwnd;

    IDirect3DDevice9 *dev = nullptr;
    if (FAILED(d3dRel->CreateDevice(0, D3DDEVTYPE_HAL, wndRel.hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev)) ||
        !dev)
    {
        d3dRel->Release();
        return false;
    }

    static const char *kBenchVsHlsl =
        "struct Vin { float4 pos : POSITION; float4 col : COLOR0; float2 uv : TEXCOORD0; };\n"
        "struct Vout { float4 pos : POSITION; float4 col : COLOR0; float2 uv : TEXCOORD0; };\n"
        "Vout main(Vin v) { Vout o; o.pos = v.pos; o.col = v.col; o.uv = v.uv; return o; }\n";
    static const char *kBenchPsHlsl = "sampler2D s0 : register(s0);\n"
                                      "float4 main(float4 col : COLOR0, float2 uv : TEXCOORD0) : COLOR0 { float4 c = "
                                      "tex2D(s0, uv); c.a = 1.0; return c; }\n";
    std::vector<DWORD> vsTok, psTok;
    IDirect3DVertexShader9 *vs = nullptr;
    IDirect3DPixelShader9 *ps = nullptr;
    IDirect3DTexture9 *rtTex = nullptr;
    IDirect3DSurface9 *rtSurf0 = nullptr;
    IDirect3DSurface9 *backBuf = nullptr;
    if (!CompileD3D9Bytecode(kBenchVsHlsl, "vs_2_0", vsTok) || !CompileD3D9Bytecode(kBenchPsHlsl, "ps_2_0", psTok) ||
        FAILED(dev->CreateVertexShader(vsTok.data(), &vs)) || FAILED(dev->CreatePixelShader(psTok.data(), &ps)) ||
        FAILED(dev->CreateTexture(1366, 768, 1, D3DUSAGE_RENDERTARGET, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &rtTex,
                                  nullptr)) ||
        FAILED(rtTex->GetSurfaceLevel(0, &rtSurf0)) ||
        FAILED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &backBuf)))
    {
        ok = false;
    }
    else
    {
        struct BenchRefractVtx
        {
            float x, y, z, w;
            DWORD col;
            float u, v;
        };
        const BenchRefractVtx slotQuad[4] = {
            {-0.2f, 0.2f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.4f, 0.4f},
            {0.2f, 0.2f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.6f, 0.4f},
            {-0.2f, -0.2f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.4f, 0.6f},
            {0.2f, -0.2f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.6f, 0.6f},
        };
        auto runRefractFrame = [&]()
        {
            dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF182838u, 1.0f, 0);
            dev->BeginScene();
            dev->SetRenderState(D3DRS_ZENABLE, FALSE);
            dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
            dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
            for (int slot = 0; slot < 100; ++slot)
            {
                dev->StretchRect(backBuf, nullptr, rtSurf0, nullptr, D3DTEXF_LINEAR);
                dev->SetVertexShader(vs);
                dev->SetPixelShader(ps);
                dev->SetTexture(0, rtTex);
                dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, slotQuad, sizeof(BenchRefractVtx));
                dev->SetVertexShader(nullptr);
                dev->SetPixelShader(nullptr);
            }
            dev->EndScene();
            dev->Present(nullptr, nullptr, nullptr, nullptr);
        };

        runRefractFrame();
        runRefractFrame();
        Synaptix::Client::Renderer::ResetBridgePerfCounters(dev);

        LARGE_INTEGER freq{}, t0{}, t1{};
        QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&t0);
        constexpr int kFrames = 20;
        for (int f = 0; f < kFrames; ++f)
        {
            runRefractFrame();
        }
        QueryPerformanceCounter(&t1);

        Synaptix::Renderer::RendererPerfCounters c{};
        Synaptix::Client::Renderer::QueryBridgePerfCounters(dev, c);
        const double totalMs =
            static_cast<double>(t1.QuadPart - t0.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart);
        const double perFrameMs = totalMs / kFrames;
        std::printf("[BENCH-RELEASE] BenchmarkRefraction100Slots (%d frames, 1366x768, 100 azirang slots/frame): %.2f "
                    "ms/frame (%.1f FPS, stretchExec=%llu, stretchCoal=%llu)\n",
                    kFrames, perFrameMs, perFrameMs > 0.0 ? 1000.0 / perFrameMs : 0.0, c.stretchRectExecuted,
                    c.stretchRectCoalesced);
        if (c.stretchRectExecuted != 20 || c.stretchRectCoalesced != 1980)
        {
            ok = false;
        }

        // C. Interleaved 10-emitter combat simulation (10x [billboard draw + StretchRect + 10 azirang slots]):
        // simulates combat where distinct particle emitters invalidate backbuffer epoch once each.
        // Note: billboardQuad uses fixed-function D3DFVF_XYZRHW screen pixels (0..128), while sampleQuad
        // uses kBenchVsHlsl passthrough clip-space (-0.25..+0.25) centered on the 1366x768 backbuffer.
        const BenchRefractVtx billboardQuad[4] = {
            {0.0f, 0.0f, 0.5f, 1.0f, 0xFF2060C0u, 0.0f, 0.0f},
            {128.0f, 0.0f, 0.5f, 1.0f, 0xFF2060C0u, 1.0f, 0.0f},
            {0.0f, 128.0f, 0.5f, 1.0f, 0xFF2060C0u, 0.0f, 1.0f},
            {128.0f, 128.0f, 0.5f, 1.0f, 0xFF2060C0u, 1.0f, 1.0f},
        };
        const BenchRefractVtx sampleQuad[4] = {
            {-0.25f, 0.25f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.02f, 0.02f},
            {0.25f, 0.25f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.06f, 0.02f},
            {-0.25f, -0.25f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.02f, 0.06f},
            {0.25f, -0.25f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.06f, 0.06f},
        };
        auto runInterleavedFrame = [&]()
        {
            dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0x00182838u, 1.0f, 0);
            dev->BeginScene();
            dev->SetRenderState(D3DRS_ZENABLE, FALSE);
            dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
            dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
            dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
            for (int e = 0; e < 10; ++e)
            {
                dev->SetVertexShader(nullptr);
                dev->SetPixelShader(nullptr);
                dev->SetTexture(0, nullptr);
                dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, billboardQuad, sizeof(BenchRefractVtx));
                for (int slot = 0; slot < 10; ++slot)
                {
                    dev->StretchRect(backBuf, nullptr, rtSurf0, nullptr, D3DTEXF_LINEAR);
                    dev->SetVertexShader(vs);
                    dev->SetPixelShader(ps);
                    dev->SetTexture(0, rtTex);
                    dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, sampleQuad, sizeof(BenchRefractVtx));
                    dev->SetVertexShader(nullptr);
                    dev->SetPixelShader(nullptr);
                }
            }
            dev->EndScene();
        };

        runInterleavedFrame();
        dev->Present(nullptr, nullptr, nullptr, nullptr);
        Synaptix::Client::Renderer::ResetBridgePerfCounters(dev);

        QueryPerformanceCounter(&t0);
        for (int f = 0; f < kFrames; ++f)
        {
            runInterleavedFrame();
            dev->Present(nullptr, nullptr, nullptr, nullptr);
        }
        QueryPerformanceCounter(&t1);

        Synaptix::Renderer::RendererPerfCounters cInter{};
        Synaptix::Client::Renderer::QueryBridgePerfCounters(dev, cInter);
        const double totalInterMs =
            static_cast<double>(t1.QuadPart - t0.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart);
        const double perInterMs = totalInterMs / kFrames;
        std::printf("[BENCH-RELEASE] BenchmarkInterleavedRefraction10Emitters (%d frames, 1366x768, 10 emitters x 10 "
                    "slots): %.2f ms/frame (%.1f FPS, stretchExec=%llu, stretchCoal=%llu)\n",
                    kFrames, perInterMs, perInterMs > 0.0 ? 1000.0 / perInterMs : 0.0, cInter.stretchRectExecuted,
                    cInter.stretchRectCoalesced);
        if (cInter.stretchRectExecuted != 200 || cInter.stretchRectCoalesced != 1800)
        {
            ok = false;
        }

        // Verify hardware CopySubresourceRegion StretchRect accurately captured billboard color (0xFF2060C0 -> B=0xC0,
        // G=0x60, R=0x20)
        runInterleavedFrame();
        std::vector<uint8_t> interPx;
        uint32_t iw = 0, ih = 0;
        ReadBackBridgeBackBuffer(dev, interPx, iw, ih);
        if (iw != 1366 || ih != 768 || interPx.size() < 1366u * 768u * 4u)
        {
            ok = false;
        }
        else
        {
            const size_t idx = (static_cast<size_t>(384) * iw + 683u) * 4u;
            const uint8_t b = interPx[idx + 0];
            const uint8_t g = interPx[idx + 1];
            const uint8_t r = interPx[idx + 2];
            if (b != 0xC0u || g != 0x60u || r != 0x20u)
            {
                std::printf("[FAIL] BenchmarkInterleavedRefraction10Emitters: pixel mismatch got B=0x%02X G=0x%02X "
                            "R=0x%02X (expected C0/60/20)\n",
                            b, g, r);
                ok = false;
            }
        }
        dev->Present(nullptr, nullptr, nullptr, nullptr);
    }

    // D. 500 consecutive DrawPrimitiveUP TriangleList quads (nameplate batching benchmark, 20 frames @ 1366x768)
    {
        struct NameplateVtx
        {
            float x, y, z, rhw;
            DWORD col;
            float u, v;
        };
        const int kFrames = 20;
        const int kQuads = 500;
        std::vector<NameplateVtx> quads(static_cast<size_t>(kQuads) * 6u);
        for (int q = 0; q < kQuads; ++q)
        {
            const float x0 = static_cast<float>((q % 25) * 50);
            const float y0 = static_cast<float>((q / 25) * 30);
            const float x1 = x0 + 40.0f;
            const float y1 = y0 + 20.0f;
            const DWORD col = D3DCOLOR_ARGB(255, (q * 7) & 0xFF, (q * 13) & 0xFF, 200);
            const size_t base = static_cast<size_t>(q) * 6u;
            quads[base + 0] = {x0, y0, 0.5f, 1.0f, col, 0.0f, 0.0f};
            quads[base + 1] = {x1, y0, 0.5f, 1.0f, col, 1.0f, 0.0f};
            quads[base + 2] = {x1, y1, 0.5f, 1.0f, col, 1.0f, 1.0f};
            quads[base + 3] = {x0, y0, 0.5f, 1.0f, col, 0.0f, 0.0f};
            quads[base + 4] = {x1, y1, 0.5f, 1.0f, col, 1.0f, 1.0f};
            quads[base + 5] = {x0, y1, 0.5f, 1.0f, col, 0.0f, 1.0f};
        }

        dev->SetVertexShader(nullptr);
        dev->SetPixelShader(nullptr);
        dev->SetTexture(0, nullptr);
        dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
        dev->SetRenderState(D3DRS_ZENABLE, FALSE);
        dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);

        auto runNameplateFrame = [&]()
        {
            dev->Clear(0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_ARGB(255, 0, 0, 0), 1.0f, 0);
            dev->BeginScene();
            for (int q = 0; q < kQuads; ++q)
            {
                dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, &quads[static_cast<size_t>(q) * 6u], sizeof(NameplateVtx));
            }
            dev->EndScene();
            dev->Present(nullptr, nullptr, nullptr, nullptr);
        };

        // Warmup
        runNameplateFrame();
        runNameplateFrame();
        Synaptix::Client::Renderer::ResetBridgePerfCounters(dev);

        LARGE_INTEGER freqNp{}, t0Np{}, t1Np{};
        QueryPerformanceFrequency(&freqNp);
        QueryPerformanceCounter(&t0Np);
        for (int f = 0; f < kFrames; ++f)
        {
            runNameplateFrame();
        }
        QueryPerformanceCounter(&t1Np);

        Synaptix::Renderer::RendererPerfCounters cNp{};
        Synaptix::Client::Renderer::QueryBridgePerfCounters(dev, cNp);
        const double totalNpMs =
            static_cast<double>(t1Np.QuadPart - t0Np.QuadPart) * 1000.0 / static_cast<double>(freqNp.QuadPart);
        const double perNpMs = totalNpMs / kFrames;
        std::printf("[BENCH-RELEASE] BenchmarkBatchedNameplates500UP (%d frames, 1366x768, 500 quads/frame): %.2f "
                    "ms/frame (%.1f FPS, dpupBatchedDraws=%llu, dpupBatchFlushes=%llu)\n",
                    kFrames, perNpMs, perNpMs > 0.0 ? 1000.0 / perNpMs : 0.0, cNp.dpupBatchedDraws,
                    cNp.dpupBatchFlushes);
        if (cNp.dpupBatchedDraws == 0 || cNp.dpupBatchFlushes > static_cast<uint64_t>(kFrames * 2))
        {
            std::printf(
                "[FAIL] BenchmarkBatchedNameplates500UP: unexpected batch counters (batched=%llu, flushes=%llu)\n",
                cNp.dpupBatchedDraws, cNp.dpupBatchFlushes);
            ok = false;
        }
        if (!AssertInfoQueueClean(dev, "BenchmarkBatchedNameplates500UP"))
        {
            ok = false;
        }
    }

    if (backBuf)
        backBuf->Release();
    if (rtSurf0)
        rtSurf0->Release();
    if (rtTex)
        rtTex->Release();
    if (ps)
        ps->Release();
    if (vs)
        vs->Release();
    if (dev->Release() != 0)
        ok = false;
    if (d3dRel->Release() != 0)
        ok = false;
    return ok;
}

// Run beside a staged item/Mount/Tex directory to exercise the actual DDS
// upload, both vertex paths and restoration of application-owned sampler slots.
bool TestMantaMaterial(IDirect3D9 *d3d, HWND hwnd)
{
    using Microsoft::WRL::ComPtr;
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_A8R8G8B8;
    pp.BackBufferWidth = pp.BackBufferHeight = 128;
    pp.hDeviceWindow = hwnd;
    ComPtr<IDirect3DDevice9> dev;
    if (FAILED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev)))
        return false;
    auto *backend = static_cast<Synaptix::Client::Renderer::FrontendDevice9 *>(dev.Get())->Backend();
    ComPtr<IDirect3DTexture9> atlas, ordinary;
    if (FAILED(dev->CreateTexture(2048, 2048, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &atlas, nullptr)) ||
        FAILED(dev->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &ordinary, nullptr)))
        return false;
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::ifstream dds(std::filesystem::path(exe).parent_path() / L"item/Mount/Tex/Synaptix_Manta_01.dds",
                      std::ios::binary);
    if (!dds.seekg(128))
        return false;
    D3DLOCKED_RECT lock{};
    if (FAILED(atlas->LockRect(0, &lock, nullptr, 0)))
        return false;
    for (size_t y = 0; y < 2048; ++y)
        dds.read(static_cast<char *>(lock.pBits) + y * lock.Pitch, 8192);
    if (FAILED(atlas->UnlockRect(0)) || !dds)
        return false;
    std::vector<DWORD> tokens;
    ComPtr<IDirect3DVertexShader9> gameVS;
    if (!CompileD3D9Bytecode("float4 main(float4 p:POSITION):POSITION{return p;}", "vs_2_0", tokens) ||
        FAILED(dev->CreateVertexShader(tokens.data(), &gameVS)))
        return false;
    struct Vertex
    {
        float pos[3], padding[5], normal[3], uv[2], tangent[3];
    };
    Vertex triangle[] = {{{-.9f, -.9f, .5f}, {}, {0, 0, -1}, {.55f, .55f}, {1, 0, 0}},
                         {{0, .9f, .5f}, {}, {0, 0, -1}, {.72f, .92f}, {1, 0, 0}},
                         {{.9f, -.9f, .5f}, {}, {0, 0, -1}, {.91f, .55f}, {1, 0, 0}}};
    const D3DVERTEXELEMENT9 elems[] = {{0, 0, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_POSITION, 0},
                                       {0, 32, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_NORMAL, 0},
                                       {0, 44, D3DDECLTYPE_FLOAT2, 0, D3DDECLUSAGE_TEXCOORD, 0},
                                       {0, 52, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_TANGENT, 0},
                                       D3DDECL_END()};
    ComPtr<IDirect3DVertexDeclaration9> declaration;
    if (FAILED(dev->CreateVertexDeclaration(elems, &declaration)))
        return false;
    dev->SetVertexDeclaration(declaration.Get());
    dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    dev->SetRenderState(D3DRS_ZENABLE, FALSE);
    dev->SetTexture(2, ordinary.Get());
    auto *original = static_cast<Synaptix::Client::Renderer::FrontendTexture9 *>(ordinary.Get())->BackingRaw()->SRV();
    for (int pass = 0; pass < 3; ++pass)
    {
        dev->SetTexture(0, pass == 2 ? ordinary.Get() : atlas.Get());
        dev->SetVertexShader(pass == 1 ? gameVS.Get() : nullptr);
        dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xff000000, 1, 0);
        dev->BeginScene();
        HRESULT hr = dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, triangle, sizeof(Vertex));
        dev->EndScene();
        backend->FlushPendingBatch();
        ComPtr<ID3D11ShaderResourceView> normal, surface;
        backend->Context()->PSGetShaderResources(2, 1, &normal);
        backend->Context()->PSGetShaderResources(3, 1, &surface);
        if (FAILED(hr))
            return false;
        if (pass == 2)
            return normal.Get() == original && !surface && AssertInfoQueueClean(dev.Get(), "MantaMaterial");
        if (!normal || !surface || normal.Get() == original)
            return false;
        std::vector<uint8_t> pixels;
        uint32_t w = 0, h = 0;
        if (!backend->ReadbackSurfaceBGRA(backend->DefaultBackBuffer(), pixels, w, h))
            return false;
        const size_t center = (h / 2 * w + w / 2) * 4;
        if (pixels[center] + pixels[center + 1] + pixels[center + 2] < 12)
            return false;
    }
    return false;
}

bool TestSceneRenderScaleUpscaleAndNativeUi(IDirect3D9 *d3d, HWND hwnd)
{
    using Microsoft::WRL::ComPtr;
    const UINT w = 256, h = 256;
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_A8R8G8B8;
    pp.BackBufferWidth = w;
    pp.BackBufferHeight = h;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;
    pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    pp.hDeviceWindow = hwnd;

    IDirect3DDevice9 *dev = nullptr;
    if (FAILED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev)) || !dev)
    {
        std::printf("[FAIL] TestSceneRenderScaleUpscaleAndNativeUi: CreateDevice failed\n");
        return false;
    }

    auto drawSolidQuad = [&](float x0, float y0, float x1, float y1, D3DCOLOR color)
    {
        const Vertex2D quad[4] = {
            {x0 - 0.5f, y0 - 0.5f, 0.5f, 1.0f, color, 0.0f, 0.0f},
            {x1 - 0.5f, y0 - 0.5f, 0.5f, 1.0f, color, 1.0f, 0.0f},
            {x0 - 0.5f, y1 - 0.5f, 0.5f, 1.0f, color, 0.0f, 1.0f},
            {x1 - 0.5f, y1 - 0.5f, 0.5f, 1.0f, color, 1.0f, 1.0f},
        };
        dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(Vertex2D));
    };

    dev->SetRenderState(D3DRS_ZENABLE, FALSE);
    dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    dev->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    dev->SetRenderState(D3DRS_LIGHTING, FALSE);
    dev->SetRenderState(D3DRS_FOGENABLE, FALSE);
    dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    dev->SetTexture(0, nullptr);
    dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    dev->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);

    // 1. Render 3D scene pass at 0.75x (192x192) -> clear 0xFF102030 + solid green left half [0..128)
    Synaptix::Client::Renderer::BeginBridge3DSceneScale(dev, 0.75f);
    dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF102030u, 1.0f, 0);
    dev->BeginScene();
    drawSolidQuad(0.0f, 0.0f, 128.0f, 256.0f, 0xFF00FF00u);
    dev->EndScene();

    // 2. Resolve/upscale onto native 256x256 backbuffer, then draw crisp red 2D UI quad [160..220, 64..192]
    Synaptix::Client::Renderer::ResolveBridge3DSceneScale(dev);
    dev->BeginScene();
    drawSolidQuad(160.0f, 64.0f, 220.0f, 192.0f, 0xFFFF0000u);
    dev->EndScene();

    std::vector<uint8_t> px;
    uint32_t rw = 0, rh = 0;
    const bool rbOk = ReadBackBridgeBackBuffer(dev, px, rw, rh);
    if (!rbOk || rw != w || rh != h || px.size() < static_cast<size_t>(w) * h * 4u)
    {
        std::printf("[FAIL] TestSceneRenderScaleUpscaleAndNativeUi: readback failed (%ux%u)\n", rw, rh);
        dev->Release();
        return false;
    }

    auto pxAt = [&](uint32_t x, uint32_t y, uint8_t &b, uint8_t &g, uint8_t &r)
    {
        const size_t idx = (static_cast<size_t>(y) * rw + x) * 4u;
        b = px[idx + 0];
        g = px[idx + 1];
        r = px[idx + 2];
    };
    uint8_t gb = 0, gg = 0, gr = 0;
    uint8_t ub = 0, ug = 0, ur = 0;
    uint8_t cb = 0, cg = 0, cr = 0;
    pxAt(64, 128, gb, gg, gr);   // Scaled green 3D half
    pxAt(190, 128, ub, ug, ur);  // Native red UI quad
    pxAt(240, 128, cb, cg, cr);  // Native-upscaled background clear (0x102030 -> R=16,G=32,B=48)
    if (gg < 250 || gb > 5 || gr > 5 ||
        ur < 250 || ug > 5 || ub > 5 ||
        std::abs(static_cast<int>(cr) - 0x10) > 2 ||
        std::abs(static_cast<int>(cg) - 0x20) > 2 ||
        std::abs(static_cast<int>(cb) - 0x30) > 2)
    {
        std::printf("[FAIL] TestSceneRenderScaleUpscaleAndNativeUi: pixel check failed "
                    "(green=%u,%u,%u red=%u,%u,%u clear=%u,%u,%u)\n",
                    gr, gg, gb, ur, ug, ub, cr, cg, cb);
        dev->Release();
        return false;
    }

    // 3. Re-arm 0.75x and exercise Reset() + post-reset draw + clean DebugLayer & 0-leak release
    Synaptix::Client::Renderer::BeginBridge3DSceneScale(dev, 0.75f);
    dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF102030u, 1.0f, 0);
    if (FAILED(dev->Reset(&pp)))
    {
        std::printf("[FAIL] TestSceneRenderScaleUpscaleAndNativeUi: Reset failed\n");
        dev->Release();
        return false;
    }
    dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF102030u, 1.0f, 0);
    dev->BeginScene();
    dev->SetRenderState(D3DRS_ZENABLE, FALSE);
    dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
    drawSolidQuad(32.0f, 32.0f, 96.0f, 96.0f, 0xFF00FF00u);
    dev->EndScene();

    const bool okQueue = AssertInfoQueueClean(dev, "TestSceneRenderScaleUpscaleAndNativeUi");
    const ULONG rem = dev->Release();
    if (!okQueue || rem != 0)
    {
        std::printf("[FAIL] TestSceneRenderScaleUpscaleAndNativeUi: cleanup okQueue=%d rem=%lu\n", okQueue ? 1 : 0, rem);
        return false;
    }
    std::printf("[PASS] TestSceneRenderScaleUpscaleAndNativeUi (0.75x 3D -> native UI + Reset zero-leak)\n");
    return true;
}

bool TestFlatStateCachesAndAniso16x(IDirect3D9 *d3d, HWND hwnd)
{
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferWidth = 256;
    pp.BackBufferHeight = 256;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;

    IDirect3DDevice9 *dev = nullptr;
    if (FAILED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev)) || !dev)
    {
        std::printf("[FAIL] TestFlatStateCachesAndAniso16x: CreateDevice failed\n");
        return false;
    }

    auto *fd = static_cast<Synaptix::Client::Renderer::FrontendDevice9 *>(dev);
    auto *backend = fd->Backend();
    if (!backend || !backend->Device() || !backend->Context())
    {
        dev->Release();
        return false;
    }

    bool ok = true;
    {
        Synaptix::Renderer::D3D11StateCache cache;
        Synaptix::Renderer::RendererPerfCounters counters{};
        cache.Init(backend->Device(), &counters);

        // Fill >64 distinct sampler, raster, depth, and blend entries to exercise 64-slot flat cache + LRU eviction.
        for (uint32_t i = 0; i < 96u; ++i)
        {
            Synaptix::Renderer::RasterStateDesc rs{};
            rs.fillMode = (i & 1u) ? Synaptix::Renderer::FillMode::Wireframe : Synaptix::Renderer::FillMode::Solid;
            rs.cullMode = static_cast<Synaptix::Renderer::CullMode>(1u + (i % 3u));
            rs.scissorEnable = (i & 2u) != 0;
            rs.depthBias = static_cast<int32_t>(i);
            cache.ApplyRasterState(backend->Context(), rs);

            Synaptix::Renderer::DepthStencilStateDesc ds{};
            ds.depthEnable = (i & 1u) != 0;
            ds.depthWriteEnable = (i & 2u) != 0;
            ds.stencilRef = static_cast<uint8_t>(i);
            ds.depthFunc = static_cast<Synaptix::Renderer::CompareFunc>(1u + (i % 8u));
            cache.ApplyDepthStencilState(backend->Context(), ds);

            Synaptix::Renderer::BlendStateDesc bs{};
            bs.blendEnable = (i & 1u) != 0;
            bs.colorWriteMask = static_cast<uint8_t>(i & 0x0Fu);
            bs.blendFactorArgb = 0xFF000000u | (i * 0x010101u);
            bs.srcBlend = (i & 4u) ? Synaptix::Renderer::BlendFactor::SrcAlpha : Synaptix::Renderer::BlendFactor::One;
            cache.ApplyBlendState(backend->Context(), bs);

            Synaptix::Renderer::SamplerStateDesc ss{};
            ss.minFilter = (i & 1u) ? Synaptix::Renderer::TextureFilter::Point : Synaptix::Renderer::TextureFilter::Linear;
            ss.magFilter = ss.minFilter;
            ss.mipLodBias = static_cast<float>(i) * 0.125f;
            ss.maxAnisotropy = 1u + (i % 8u);
            cache.ApplySamplerStates(backend->Context(), 0, 1, &ss, 0x1u);
        }

        const uint32_t cap = Synaptix::Renderer::D3D11StateCache::kFlatCacheCapacity;
        if (cache.RasterCacheCount() > cap || cache.DepthCacheCount() > cap || cache.BlendCacheCount() > cap ||
            cache.SamplerCacheCount() > cap)
        {
            std::printf("[FAIL] TestFlatStateCachesAndAniso16x: flat cache overflow r=%u d=%u b=%u s=%u (cap=%u)\n",
                        cache.RasterCacheCount(), cache.DepthCacheCount(), cache.BlendCacheCount(),
                        cache.SamplerCacheCount(), cap);
            ok = false;
        }

        // Switching between recently used cached entries must hit cache without evicting/exceeding capacity.
        const uint64_t beforeSamplerChanges = counters.samplerStateChanges;
        Synaptix::Renderer::SamplerStateDesc repeatSs{};
        repeatSs.minFilter = Synaptix::Renderer::TextureFilter::Point;
        repeatSs.magFilter = Synaptix::Renderer::TextureFilter::Point;
        repeatSs.mipLodBias = 94.0f * 0.125f;
        repeatSs.maxAnisotropy = 1u + (94u % 8u);
        cache.ApplySamplerStates(backend->Context(), 0, 1, &repeatSs, 0x1u);
        repeatSs.mipLodBias = 95.0f * 0.125f;
        repeatSs.minFilter = Synaptix::Renderer::TextureFilter::Linear;
        repeatSs.magFilter = Synaptix::Renderer::TextureFilter::Linear;
        repeatSs.maxAnisotropy = 1u + (95u % 8u);
        cache.ApplySamplerStates(backend->Context(), 0, 1, &repeatSs, 0x1u);
        if (counters.samplerStateChanges != beforeSamplerChanges + 2u)
        {
            std::printf("[FAIL] TestFlatStateCachesAndAniso16x: unexpected sampler count diff\n");
            ok = false;
        }

        // Verify Force 16x Anisotropic toggle produces D3D11_FILTER_ANISOTROPIC with MaxAnisotropy == 16.
        cache.SetForceAnisotropic16x(true);
        if (!cache.ForceAnisotropic16x())
        {
            ok = false;
        }
        Synaptix::Renderer::SamplerStateDesc linearSs{};
        linearSs.minFilter = Synaptix::Renderer::TextureFilter::Linear;
        linearSs.magFilter = Synaptix::Renderer::TextureFilter::Linear;
        linearSs.mipFilter = Synaptix::Renderer::TextureFilter::Linear;
        linearSs.maxAnisotropy = 1;
        cache.ApplySamplerStates(backend->Context(), 0, 1, &linearSs, 0x1u);

        ID3D11SamplerState *boundSmp = nullptr;
        backend->Context()->PSGetSamplers(0, 1, &boundSmp);
        if (!boundSmp)
        {
            std::printf("[FAIL] TestFlatStateCachesAndAniso16x: bound sampler null\n");
            ok = false;
        }
        else
        {
            D3D11_SAMPLER_DESC sdesc{};
            boundSmp->GetDesc(&sdesc);
            boundSmp->Release();
            if (sdesc.Filter != D3D11_FILTER_ANISOTROPIC || sdesc.MaxAnisotropy != 16u)
            {
                std::printf("[FAIL] TestFlatStateCachesAndAniso16x: expected ANISOTROPIC 16x, got filter=%d aniso=%u\n",
                            static_cast<int>(sdesc.Filter), sdesc.MaxAnisotropy);
                ok = false;
            }
        }
        cache.Shutdown();
        backend->Context()->ClearState();
    }

    Synaptix::Client::Renderer::SetBridgeForceAnisotropic16x(dev, true);
    Synaptix::Client::Renderer::SetBridgeForceAnisotropic16x(dev, false);

    const bool okQueue = AssertInfoQueueClean(dev, "TestFlatStateCachesAndAniso16x");
    const ULONG rem = dev->Release();
    if (!ok || !okQueue || rem != 0)
    {
        std::printf("[FAIL] TestFlatStateCachesAndAniso16x (ok=%d okQueue=%d rem=%lu)\n", ok ? 1 : 0, okQueue ? 1 : 0, rem);
        return false;
    }
    std::printf("[PASS] TestFlatStateCachesAndAniso16x (64-slot flat LRU + Force16xAniso)\n");
    return true;
}

bool TestScratchTexturePoolLruAndCap(IDirect3D9 *d3d, HWND hwnd)
{
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferWidth = 256;
    pp.BackBufferHeight = 256;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;

    IDirect3DDevice9 *dev = nullptr;
    if (FAILED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev)) || !dev)
    {
        std::printf("[FAIL] TestScratchTexturePoolLruAndCap: CreateDevice failed\n");
        return false;
    }
    auto *fd = static_cast<Synaptix::Client::Renderer::FrontendDevice9 *>(dev);
    auto *backend = fd->Backend();
    bool ok = true;
    {
        Synaptix::Renderer::D3D11ScratchTexturePool pool(
            Synaptix::Renderer::D3D11ScratchTexturePool::kDefaultMaxPoolBytes, 120u);

        ID3D11Texture2D *t1 = pool.AcquireStaging(backend->Device(), 512, 512, DXGI_FORMAT_B8G8R8A8_UNORM,
                                                  D3D11_CPU_ACCESS_READ, 10);
        if (!t1 || pool.EntryCount() != 1u)
        {
            ok = false;
        }
        pool.ReleaseStaging(t1, 10);
        ID3D11Texture2D *t2 = pool.AcquireStaging(backend->Device(), 512, 512, DXGI_FORMAT_B8G8R8A8_UNORM,
                                                  D3D11_CPU_ACCESS_READ, 15);
        if (t2 != t1 || pool.EntryCount() != 1u)
        {
            std::printf("[FAIL] TestScratchTexturePoolLruAndCap: failed to reuse released staging texture\n");
            ok = false;
        }
        pool.ReleaseStaging(t2, 15);

        // 120-frame LRU eviction: frame 135 has delta == 120 (keep), frame 136 has delta == 121 (evict).
        pool.EvictExpired(135);
        if (pool.EntryCount() != 1u)
        {
            std::printf("[FAIL] TestScratchTexturePoolLruAndCap: evicted too early at frame 135\n");
            ok = false;
        }
        pool.EvictExpired(136);
        if (pool.EntryCount() != 0u || pool.TotalBytes() != 0ull)
        {
            std::printf("[FAIL] TestScratchTexturePoolLruAndCap: failed to evict after 120 idle frames\n");
            ok = false;
        }

        // Test temp SRV pooling + source coalescing.
        bool coalesced = false;
        ID3D11Texture2D *srvTex = nullptr;
        ID3D11ShaderResourceView *srv = nullptr;
        if (!pool.AcquireTempSrv(backend->Device(), 256, 256, 1, DXGI_FORMAT_B8G8R8A8_UNORM,
                                 DXGI_FORMAT_B8G8R8A8_UNORM, 140, 77, 1, coalesced, srvTex, srv) ||
            coalesced || !srvTex || !srv)
        {
            ok = false;
        }
        pool.UpdateTempSrvSource(srvTex, 77, 1);
        if (!pool.AcquireTempSrv(backend->Device(), 256, 256, 1, DXGI_FORMAT_B8G8R8A8_UNORM,
                                 DXGI_FORMAT_B8G8R8A8_UNORM, 140, 77, 1, coalesced, srvTex, srv) ||
            !coalesced)
        {
            std::printf("[FAIL] TestScratchTexturePoolLruAndCap: temp SRV did not coalesce matching epoch\n");
            ok = false;
        }
        pool.Clear();

        // Enforce <= 128 MB VRAM pool cap with 10x 16 MB textures (160 MB cumulative).
        for (uint32_t i = 0; i < 10u; ++i)
        {
            ID3D11Texture2D *big = pool.AcquireStaging(backend->Device(), 2048u, 2048u - i, DXGI_FORMAT_B8G8R8A8_UNORM,
                                                       D3D11_CPU_ACCESS_WRITE, 200u + i);
            if (!big)
            {
                ok = false;
                break;
            }
            pool.ReleaseStaging(big, 200u + i);
        }
        if (pool.TotalBytes() > Synaptix::Renderer::D3D11ScratchTexturePool::kDefaultMaxPoolBytes)
        {
            std::printf("[FAIL] TestScratchTexturePoolLruAndCap: exceeded 128MB cap (%llu bytes)\n",
                        static_cast<unsigned long long>(pool.TotalBytes()));
            ok = false;
        }
        pool.Clear();
    }

    const bool okQueue = AssertInfoQueueClean(dev, "TestScratchTexturePoolLruAndCap");
    const ULONG rem = dev->Release();
    if (!ok || !okQueue || rem != 0)
    {
        std::printf("[FAIL] TestScratchTexturePoolLruAndCap (ok=%d okQueue=%d rem=%lu)\n", ok ? 1 : 0, okQueue ? 1 : 0, rem);
        return false;
    }
    std::printf("[PASS] TestScratchTexturePoolLruAndCap (Staging/TempSrv Reuse + 120f LRU + 128MB Cap)\n");
    return true;
}

bool TestCpuShadowReleaseAndHookedRefraction4K(IDirect3D9 *d3d, HWND hwnd)
{
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferWidth = 256;
    pp.BackBufferHeight = 256;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;

    IDirect3DDevice9 *dev = nullptr;
    if (FAILED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev)) || !dev)
    {
        std::printf("[FAIL] TestCpuShadowReleaseAndHookedRefraction4K: CreateDevice failed\n");
        return false;
    }

    bool ok = true;
    // 1. Static MANAGED / DEFAULT textures release cpuShadow on UnlockRect, SYSTEMMEM retains it.
    IDirect3DTexture9 *managedTex = nullptr;
    IDirect3DTexture9 *sysTex = nullptr;
    if (FAILED(dev->CreateTexture(64, 64, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &managedTex, nullptr)) ||
        FAILED(dev->CreateTexture(64, 64, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &sysTex, nullptr)))
    {
        dev->Release();
        return false;
    }
    D3DLOCKED_RECT lr{};
    if (SUCCEEDED(managedTex->LockRect(0, &lr, nullptr, 0)))
    {
        std::memset(lr.pBits, 0x7F, static_cast<size_t>(lr.Pitch) * 64u);
        managedTex->UnlockRect(0);
    }
    if (SUCCEEDED(sysTex->LockRect(0, &lr, nullptr, 0)))
    {
        std::memset(lr.pBits, 0x55, static_cast<size_t>(lr.Pitch) * 64u);
        sysTex->UnlockRect(0);
    }
    auto *ftManaged = static_cast<Synaptix::Client::Renderer::FrontendTexture9 *>(managedTex);
    auto *ftSys = static_cast<Synaptix::Client::Renderer::FrontendTexture9 *>(sysTex);
    if (ftManaged->BackingRaw()->CpuShadowBytes() != 0 || ftSys->BackingRaw()->CpuShadowBytes() == 0)
    {
        std::printf("[FAIL] TestCpuShadowReleaseAndHookedRefraction4K: tex shadow bytes managed=%zu sys=%zu\n",
                    ftManaged->BackingRaw()->CpuShadowBytes(), ftSys->BackingRaw()->CpuShadowBytes());
        ok = false;
    }
    managedTex->Release();
    sysTex->Release();

    // 2. Static DEFAULT VB/IB release cpuShadow after Unlock; SYSTEMMEM VB retains cpuShadow.
    IDirect3DVertexBuffer9 *staticVb = nullptr;
    IDirect3DVertexBuffer9 *sysVb = nullptr;
    IDirect3DIndexBuffer9 *staticIb = nullptr;
    if (FAILED(dev->CreateVertexBuffer(1024, 0, D3DFVF_XYZ, D3DPOOL_DEFAULT, &staticVb, nullptr)) ||
        FAILED(dev->CreateVertexBuffer(1024, 0, D3DFVF_XYZ, D3DPOOL_SYSTEMMEM, &sysVb, nullptr)) ||
        FAILED(dev->CreateIndexBuffer(512, 0, D3DFMT_INDEX16, D3DPOOL_DEFAULT, &staticIb, nullptr)))
    {
        ok = false;
    }
    else
    {
        void *ptr = nullptr;
        if (SUCCEEDED(staticVb->Lock(0, 1024, &ptr, 0)))
        {
            std::memset(ptr, 0, 1024);
            staticVb->Unlock();
        }
        if (SUCCEEDED(sysVb->Lock(0, 1024, &ptr, 0)))
        {
            std::memset(ptr, 0, 1024);
            sysVb->Unlock();
        }
        if (SUCCEEDED(staticIb->Lock(0, 512, &ptr, 0)))
        {
            std::memset(ptr, 0, 512);
            staticIb->Unlock();
        }
        auto *fvbStatic = static_cast<Synaptix::Client::Renderer::FrontendVertexBuffer9 *>(staticVb);
        auto *fvbSys = static_cast<Synaptix::Client::Renderer::FrontendVertexBuffer9 *>(sysVb);
        auto *fibStatic = static_cast<Synaptix::Client::Renderer::FrontendIndexBuffer9 *>(staticIb);
        if (fvbStatic->BackingRaw()->CpuShadowBytes() != 0 || fibStatic->BackingRaw()->CpuShadowBytes() != 0 ||
            fvbSys->BackingRaw()->CpuShadowBytes() == 0)
        {
            std::printf("[FAIL] TestCpuShadowReleaseAndHookedRefraction4K: buf shadow vb=%zu ib=%zu sys=%zu\n",
                        fvbStatic->BackingRaw()->CpuShadowBytes(), fibStatic->BackingRaw()->CpuShadowBytes(),
                        fvbSys->BackingRaw()->CpuShadowBytes());
            ok = false;
        }
        staticVb->Release();
        sysVb->Release();
        staticIb->Release();
    }

    // 3. Verify RefractionSurfaceLeak survives MinHook 5-byte E9 JMP prologue on sub_8B6600 (0x4B6600) + 4K RT StretchRect.
    uint8_t *mockMem = static_cast<uint8_t *>(VirtualAlloc(nullptr, 0x500000u, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!mockMem)
    {
        ok = false;
    }
    else
    {
        const uintptr_t mockBase = reinterpret_cast<uintptr_t>(mockMem);
        for (size_t i = 0; i < NativeFix::RefractionSurfaceLeak::Sites.size(); ++i)
        {
            const auto &site = NativeFix::RefractionSurfaceLeak::Sites[i];
            std::memcpy(mockMem + site.fnRva, site.entry16.data(), site.entry16.size());
            std::memcpy(mockMem + site.callSeqRva, NativeFix::RefractionSurfaceLeak::StretchRectCallSeq.data(),
                        NativeFix::RefractionSurfaceLeak::StretchRectCallSeq.size());
        }
        // Overwrite sub_8B6600 bytes [0..4] with MinHook E9 <rel32> detour!
        mockMem[NativeFix::RefractionSurfaceLeak::Sites[2].fnRva + 0] = 0xE9;
        mockMem[NativeFix::RefractionSurfaceLeak::Sites[2].fnRva + 1] = 0x12;
        mockMem[NativeFix::RefractionSurfaceLeak::Sites[2].fnRva + 2] = 0x34;
        mockMem[NativeFix::RefractionSurfaceLeak::Sites[2].fnRva + 3] = 0x56;
        mockMem[NativeFix::RefractionSurfaceLeak::Sites[2].fnRva + 4] = 0x00;

        NativeFix::RefractionSurfaceLeak::Policy leakPolicy;
        if (!leakPolicy.Prepare(mockBase) || !leakPolicy.IsSiteArmed(2))
        {
            std::printf("[FAIL] TestCpuShadowReleaseAndHookedRefraction4K: Policy::Prepare rejected E9-hooked 0x4B6600\n");
            ok = false;
        }

        IDirect3DTexture9 *rt4kSrc = nullptr;
        IDirect3DTexture9 *rt4kDst = nullptr;
        if (SUCCEEDED(dev->CreateTexture(3840, 2160, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT,
                                         &rt4kSrc, nullptr)) &&
            SUCCEEDED(dev->CreateTexture(3840, 2160, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT,
                                         &rt4kDst, nullptr)))
        {
            IDirect3DSurface9 *sSrc = nullptr;
            IDirect3DSurface9 *sDst = nullptr;
            if (SUCCEEDED(rt4kSrc->GetSurfaceLevel(0, &sSrc)) && SUCCEEDED(rt4kDst->GetSurfaceLevel(0, &sDst)))
            {
                dev->SetRenderTarget(0, sSrc);
                dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF102030u, 1.0f, 0);
                if (FAILED(dev->StretchRect(sSrc, nullptr, sDst, nullptr, D3DTEXF_LINEAR)))
                {
                    ok = false;
                }
                // Simulate sub_8B6600 extra COM ref acquisitions and Policy cleanup.
                sSrc->AddRef();
                sDst->AddRef();
                if (!leakPolicy.ReleaseIfLeaked(mockBase + NativeFix::RefractionSurfaceLeak::Sites[2].retRva, sSrc, sDst))
                {
                    ok = false;
                }
            }
            if (sSrc)
                sSrc->Release();
            if (sDst)
                sDst->Release();
        }
        else
        {
            ok = false;
        }
        if (rt4kSrc)
            rt4kSrc->Release();
        if (rt4kDst)
            rt4kDst->Release();
        VirtualFree(mockMem, 0, MEM_RELEASE);
    }

    if (FAILED(dev->Reset(&pp)))
    {
        std::printf("[FAIL] TestCpuShadowReleaseAndHookedRefraction4K: Reset failed after 4K refraction test\n");
        ok = false;
    }

    const bool okQueue = AssertInfoQueueClean(dev, "TestCpuShadowReleaseAndHookedRefraction4K");
    const ULONG rem = dev->Release();
    if (!ok || !okQueue || rem != 0)
    {
        std::printf("[FAIL] TestCpuShadowReleaseAndHookedRefraction4K (ok=%d okQueue=%d rem=%lu)\n", ok ? 1 : 0,
                    okQueue ? 1 : 0, rem);
        return false;
    }
    std::printf("[PASS] TestCpuShadowReleaseAndHookedRefraction4K (cpuShadow + Hooked0x4B6600 + 3840x2160 RT)\n");
    return true;
}

bool TestShaderDiskCacheRoundTrip()
{
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path tempDir = fs::temp_directory_path(ec);
    if (ec)
        return false;
    const fs::path cachePath = tempDir / L"SynaptixTest_ShaderCache_v1.bin";
    fs::remove(cachePath, ec);

    const char *kVsSrc =
        "float4 main(float3 pos : POSITION) : SV_POSITION { return float4(pos, 1.0f); }\n";
    const char *kPsSrc =
        "float4 main() : SV_Target { return float4(0.25f, 0.5f, 0.75f, 1.0f); }\n";

    Synaptix::Renderer::D3D11FixedFunction::SetDiskCachePath(cachePath.c_str());
    Synaptix::Renderer::D3D11FixedFunction::ClearDiskCacheMemory();

    bool ok = true;
    {
        Microsoft::WRL::ComPtr<ID3DBlob> vsBlob, psBlob;
        std::string err;
        if (!Synaptix::Renderer::D3D11FixedFunction::CompileHlsl(kVsSrc, std::strlen(kVsSrc), "TestVS", "main", "vs_4_0",
                                                                 &vsBlob, &err) ||
            !Synaptix::Renderer::D3D11FixedFunction::CompileHlsl(kPsSrc, std::strlen(kPsSrc), "TestPS", "main", "ps_4_0",
                                                                 &psBlob, &err))
        {
            std::printf("[FAIL] TestShaderDiskCacheRoundTrip: CompileHlsl failed (%s)\n", err.c_str());
            ok = false;
        }
        if (Synaptix::Renderer::D3D11FixedFunction::DiskCacheMisses() < 2u ||
            Synaptix::Renderer::D3D11FixedFunction::DiskCacheEntryCount() < 2u)
        {
            ok = false;
        }
        if (!Synaptix::Renderer::D3D11FixedFunction::FlushDiskCache() || !fs::exists(cachePath, ec))
        {
            std::printf("[FAIL] TestShaderDiskCacheRoundTrip: FlushDiskCache failed\n");
            ok = false;
        }
    }

    // Reload cold from disk and verify 100% cache hits with 0 new misses.
    Synaptix::Renderer::D3D11FixedFunction::ClearDiskCacheMemory();
    if (!Synaptix::Renderer::D3D11FixedFunction::LoadDiskCache() ||
        Synaptix::Renderer::D3D11FixedFunction::DiskCacheEntryCount() < 2u)
    {
        std::printf("[FAIL] TestShaderDiskCacheRoundTrip: LoadDiskCache failed\n");
        ok = false;
    }
    const uint64_t missesBefore = Synaptix::Renderer::D3D11FixedFunction::DiskCacheMisses();
    const uint64_t hitsBefore = Synaptix::Renderer::D3D11FixedFunction::DiskCacheHits();
    {
        Microsoft::WRL::ComPtr<ID3DBlob> vsBlob, psBlob;
        std::string err;
        if (!Synaptix::Renderer::D3D11FixedFunction::CompileHlsl(kVsSrc, std::strlen(kVsSrc), "TestVS", "main", "vs_4_0",
                                                                 &vsBlob, &err) ||
            !Synaptix::Renderer::D3D11FixedFunction::CompileHlsl(kPsSrc, std::strlen(kPsSrc), "TestPS", "main", "ps_4_0",
                                                                 &psBlob, &err))
        {
            ok = false;
        }
    }
    if (Synaptix::Renderer::D3D11FixedFunction::DiskCacheHits() != hitsBefore + 2u ||
        Synaptix::Renderer::D3D11FixedFunction::DiskCacheMisses() != missesBefore)
    {
        std::printf("[FAIL] TestShaderDiskCacheRoundTrip: expected 2 hits / 0 misses on reload\n");
        ok = false;
    }

    // Corrupt file tolerance check.
    {
        std::ofstream bad(cachePath, std::ios::binary | std::ios::trunc);
        const char junk[8] = {'B', 'A', 'D', '!', 1, 2, 3, 4};
        bad.write(junk, sizeof(junk));
    }
    Synaptix::Renderer::D3D11FixedFunction::ClearDiskCacheMemory();
    if (Synaptix::Renderer::D3D11FixedFunction::LoadDiskCache())
    {
        std::printf("[FAIL] TestShaderDiskCacheRoundTrip: corrupt cache should fail gracefully\n");
        ok = false;
    }

    Synaptix::Renderer::D3D11FixedFunction::SetDiskCachePath(nullptr);
    Synaptix::Renderer::D3D11FixedFunction::ClearDiskCacheMemory();
    fs::remove(cachePath, ec);
    if (!ok)
        return false;
    std::printf("[PASS] TestShaderDiskCacheRoundTrip (Write + Reload + Hit + CorruptGuard)\n");
    return true;
}

bool TestCommandRingImGuiAndCrowdBatch(IDirect3D9 *d3d, HWND hwnd)
{
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferWidth = 256;
    pp.BackBufferHeight = 256;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;

    IDirect3DDevice9 *dev = nullptr;
    if (FAILED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev)) || !dev)
    {
        std::printf("[FAIL] TestCommandRingImGuiAndCrowdBatch: CreateDevice failed\n");
        return false;
    }

    bool ok = true;
    const Vertex2D quad[4] = {
        {32.0f, 32.0f, 0.5f, 1.0f, 0xFF3399CCu, 0.0f, 0.0f},
        {224.0f, 32.0f, 0.5f, 1.0f, 0xFF3399CCu, 1.0f, 0.0f},
        {32.0f, 224.0f, 0.5f, 1.0f, 0xFF3399CCu, 0.0f, 1.0f},
        {224.0f, 224.0f, 0.5f, 1.0f, 0xFF3399CCu, 1.0f, 1.0f},
    };

    auto renderSyncQuad = [&]() -> bool {
        dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF101010u, 1.0f, 0);
        dev->BeginScene();
        dev->SetRenderState(D3DRS_LIGHTING, FALSE);
        dev->SetRenderState(D3DRS_ZENABLE, FALSE);
        dev->SetTexture(0, nullptr);
        dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
        dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
        dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(Vertex2D));
        dev->EndScene();
        return true;
    };

    renderSyncQuad();
    std::vector<uint8_t> syncPixels;
    uint32_t w = 0, h = 0;
    if (!ReadBackBridgeBackBuffer(dev, syncPixels, w, h))
        ok = false;

    // Enable double-buffered CommandRing + Render Thread and render identical pass + ImGui pass hooks.
    Synaptix::Client::Renderer::SetBridgeCommandRingEnabled(dev, true);
    if (!Synaptix::Client::Renderer::IsBridgeCommandRingEnabled(dev))
    {
        std::printf("[FAIL] TestCommandRingImGuiAndCrowdBatch: SetBridgeCommandRingEnabled failed\n");
        ok = false;
    }

    renderSyncQuad();
    Synaptix::Client::Renderer::BeginBridgeImGuiDX11Pass(dev);
    ID3D11Device *d11Dev = nullptr;
    ID3D11DeviceContext *d11Ctx = nullptr;
    ID3D11RenderTargetView *d11Rtv = nullptr;
    if (!Synaptix::Client::Renderer::QueryBridgeD3D11Handles(dev, &d11Dev, &d11Ctx, &d11Rtv) || !d11Dev || !d11Ctx ||
        !d11Rtv)
    {
        std::printf("[FAIL] TestCommandRingImGuiAndCrowdBatch: QueryBridgeD3D11Handles failed\n");
        ok = false;
    }
    Synaptix::Client::Renderer::EndBridgeImGuiDX11Pass(dev);
    Synaptix::Client::Renderer::DrainBridgeCommandRing(dev);

    std::vector<uint8_t> ringPixels;
    uint32_t rw = 0, rh = 0;
    if (!ReadBackBridgeBackBuffer(dev, ringPixels, rw, rh) || rw != w || rh != h)
    {
        ok = false;
    }
    else
    {
        int maxDiff = 0;
        double meanDiff = 0.0;
        uint32_t diffPx = 0;
        CompareImages(syncPixels, ringPixels, w, h, maxDiff, meanDiff, diffPx);
        if (maxDiff != 0)
        {
            std::printf("[FAIL] TestCommandRingImGuiAndCrowdBatch: CommandRing pixel mismatch maxDiff=%d\n", maxDiff);
            ok = false;
        }
    }
    dev->Present(nullptr, nullptr, nullptr, nullptr);
    Synaptix::Client::Renderer::DrainBridgeCommandRing(dev);

    // Test P5 CrowdBatch hardware-instanced rendering inside CommandRing + sync drain.
    struct CrowdVtx
    {
        float x, y, z;
        D3DCOLOR diffuse;
        float u, v;
    };
    IDirect3DVertexBuffer9 *crowdVb = nullptr;
    IDirect3DIndexBuffer9 *crowdIb = nullptr;
    if (FAILED(dev->CreateVertexBuffer(sizeof(CrowdVtx) * 4u, 0, D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1,
                                         D3DPOOL_DEFAULT, &crowdVb, nullptr)) ||
        FAILED(dev->CreateIndexBuffer(sizeof(uint16_t) * 6u, 0, D3DFMT_INDEX16, D3DPOOL_DEFAULT, &crowdIb, nullptr)))
    {
        ok = false;
    }
    else
    {
        CrowdVtx verts[4] = {
            {-0.3f, -0.3f, 0.5f, 0xFF40FF60u, 0.0f, 0.0f},
            { 0.3f, -0.3f, 0.5f, 0xFF40FF60u, 1.0f, 0.0f},
            { 0.3f,  0.3f, 0.5f, 0xFF40FF60u, 1.0f, 1.0f},
            {-0.3f,  0.3f, 0.5f, 0xFF40FF60u, 0.0f, 1.0f},
        };
        const uint16_t indices[6] = {0, 1, 2, 0, 2, 3};
        void *mapped = nullptr;
        if (SUCCEEDED(crowdVb->Lock(0, sizeof(verts), &mapped, 0)))
        {
            std::memcpy(mapped, verts, sizeof(verts));
            crowdVb->Unlock();
        }
        if (SUCCEEDED(crowdIb->Lock(0, sizeof(indices), &mapped, 0)))
        {
            std::memcpy(mapped, indices, sizeof(indices));
            crowdIb->Unlock();
        }

        Synaptix::Client::Renderer::ResetBridgeCrowdBones(dev);
        D3DMATRIX boneMats[2] = {
            Synaptix::Client::Renderer::MakeIdentityD3DMatrix(),
            Synaptix::Client::Renderer::MakeIdentityD3DMatrix(),
        };
        const uint32_t boneBase = Synaptix::Client::Renderer::UploadBridgeCrowdBones(dev, boneMats, 2u);
        if (boneBase == UINT32_MAX)
        {
            ok = false;
        }

        D3DMATRIX ident = Synaptix::Client::Renderer::MakeIdentityD3DMatrix();
        dev->SetTransform(D3DTS_VIEW, &ident);
        dev->SetTransform(D3DTS_PROJECTION, &ident);
        dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF000000u, 1.0f, 0);
        dev->BeginScene();

        Synaptix::Client::Renderer::BridgeCrowdMeshPacket pkt{};
        pkt.vertexBuffer = crowdVb;
        pkt.indexBuffer = crowdIb;
        pkt.vertexStride = sizeof(CrowdVtx);
        pkt.primCount = 2u;
        pkt.fvf = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;

        Synaptix::Client::Renderer::BridgeCrowdInstance inst[3]{};
        for (uint32_t i = 0; i < 3u; ++i)
        {
            inst[i].world = ident;
            inst[i].world._41 = (static_cast<float>(i) - 1.0f) * 0.5f;
            inst[i].boneOffset = boneBase;
            inst[i].boneCount = 2u;
            inst[i].tintArgb = 0xFFFFFFFFu;
        }
        if (!Synaptix::Client::Renderer::SubmitBridgeCrowdBatch(dev, pkt, inst, 3u))
        {
            std::printf("[FAIL] TestCommandRingImGuiAndCrowdBatch: SubmitBridgeCrowdBatch returned false\n");
            ok = false;
        }
        dev->EndScene();
        Synaptix::Client::Renderer::DrainBridgeCommandRing(dev);

        Synaptix::Renderer::RendererPerfCounters counters{};
        Synaptix::Client::Renderer::QueryBridgePerfCounters(dev, counters);
        if (counters.instancedCrowdDraws < 1u || counters.instancedCrowdInstances < 3u)
        {
            std::printf("[FAIL] TestCommandRingImGuiAndCrowdBatch: crowd counters draws=%llu inst=%llu\n",
                        static_cast<unsigned long long>(counters.instancedCrowdDraws),
                        static_cast<unsigned long long>(counters.instancedCrowdInstances));
            ok = false;
        }
        crowdVb->Release();
        crowdIb->Release();
    }

    // Drain + Reset + disable CommandRing transition must succeed with zero leaks.
    if (FAILED(dev->Reset(&pp)))
    {
        std::printf("[FAIL] TestCommandRingImGuiAndCrowdBatch: Reset failed while CommandRing active\n");
        ok = false;
    }
    Synaptix::Client::Renderer::SetBridgeCommandRingEnabled(dev, false);

    const bool okQueue = AssertInfoQueueClean(dev, "TestCommandRingImGuiAndCrowdBatch");
    const ULONG rem = dev->Release();
    if (!ok || !okQueue || rem != 0)
    {
        std::printf("[FAIL] TestCommandRingImGuiAndCrowdBatch (ok=%d okQueue=%d rem=%lu)\n", ok ? 1 : 0, okQueue ? 1 : 0,
                    rem);
        return false;
    }
    std::printf("[PASS] TestCommandRingImGuiAndCrowdBatch (RingParity + ImGuiDX11 + CrowdInstancing + ResetDrain)\n");
    return true;
}

bool Test4KSceneScaleAndDisplayModes(IDirect3D9 *d3d, HWND hwnd)
{
    bool has1440p = false;
    bool has4k = false;
    bool duplicateMode = false;
    const UINT modeCount = d3d->GetAdapterModeCount(0, D3DFMT_X8R8G8B8);
    std::vector<std::pair<UINT, UINT>> seen;
    for (UINT i = 0; i < modeCount; ++i)
    {
        D3DDISPLAYMODE m{};
        if (FAILED(d3d->EnumAdapterModes(0, D3DFMT_X8R8G8B8, i, &m)))
            return false;
        if (m.Width == 2560 && m.Height == 1440)
            has1440p = true;
        if (m.Width == 3840 && m.Height == 2160)
            has4k = true;
        for (const auto &s : seen)
        {
            if (s.first == m.Width && s.second == m.Height)
                duplicateMode = true;
        }
        seen.emplace_back(m.Width, m.Height);
    }
    if (!has1440p || !has4k || duplicateMode)
    {
        std::printf("[FAIL] Test4KSceneScaleAndDisplayModes: has1440p=%d has4k=%d dup=%d\n", has1440p ? 1 : 0,
                    has4k ? 1 : 0, duplicateMode ? 1 : 0);
        return false;
    }

    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferWidth = 1920;
    pp.BackBufferHeight = 1080;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;

    IDirect3DDevice9 *dev = nullptr;
    if (FAILED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev)) || !dev)
    {
        std::printf("[FAIL] Test4KSceneScaleAndDisplayModes: CreateDevice failed\n");
        return false;
    }

    bool ok = true;
    uint32_t bbW = 0, bbH = 0;
    if (!Synaptix::Client::Renderer::GetBridgeBackBufferSize(dev, bbW, bbH) || bbW != 1920u || bbH != 1080u)
    {
        ok = false;
    }

    // Exercise 2.0x supersampling (1920x1080 * 2.0 == 3840x2160) + Resolve + Prewarm.
    std::error_code ec;
    const auto prewarmCachePath = std::filesystem::temp_directory_path(ec) / L"SynaptixTest_PrewarmCache_v1.bin";
    Synaptix::Renderer::D3D11FixedFunction::SetDiskCachePath(prewarmCachePath.c_str());
    Synaptix::Client::Renderer::PrewarmBridgeShaders(dev);
    Synaptix::Renderer::D3D11FixedFunction::SetDiskCachePath(nullptr);
    Synaptix::Renderer::D3D11FixedFunction::ClearDiskCacheMemory();
    std::filesystem::remove(prewarmCachePath, ec);
    Synaptix::Client::Renderer::BeginBridge3DSceneScale(dev, 2.0f);
    if (std::abs(Synaptix::Client::Renderer::GetBridge3DSceneScale(dev) - 2.0f) > 0.01f)
    {
        ok = false;
    }
    dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF203040u, 1.0f, 0);
    dev->BeginScene();
    const Vertex2D tri[3] = {
        {1920.0f, 200.0f, 0.5f, 1.0f, 0xFFFF8040u, 0.0f, 0.0f},
        {2800.0f, 1800.0f, 0.5f, 1.0f, 0xFFFF8040u, 1.0f, 0.0f},
        {1040.0f, 1800.0f, 0.5f, 1.0f, 0xFFFF8040u, 0.0f, 1.0f},
    };
    dev->SetRenderState(D3DRS_LIGHTING, FALSE);
    dev->SetRenderState(D3DRS_ZENABLE, FALSE);
    dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
    dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, tri, sizeof(Vertex2D));
    Synaptix::Client::Renderer::ResolveBridge3DSceneScale(dev);
    dev->EndScene();
    dev->Present(nullptr, nullptr, nullptr, nullptr);

    if (FAILED(dev->Reset(&pp)))
    {
        std::printf("[FAIL] Test4KSceneScaleAndDisplayModes: Reset failed after 2.0x 4K scale\n");
        ok = false;
    }

    const bool okQueue = AssertInfoQueueClean(dev, "Test4KSceneScaleAndDisplayModes");
    const ULONG rem = dev->Release();
    if (!ok || !okQueue || rem != 0)
    {
        std::printf("[FAIL] Test4KSceneScaleAndDisplayModes (ok=%d okQueue=%d rem=%lu)\n", ok ? 1 : 0, okQueue ? 1 : 0,
                    rem);
        return false;
    }
    std::printf("[PASS] Test4KSceneScaleAndDisplayModes (2560x1440/3840x2160 Modes + 2.0x 4K SceneScale + Prewarm)\n");
    return true;
}

int main(int argc, char **argv)
{
    g_diagLogs.clear();
    Synaptix::Client::Renderer::BridgeOptions opts{};
    opts.enableDebugLayer = true;
    opts.unimplementedLog = &OnUnimplementedSlot;
    opts.diagnosticsLog = &OnDiagLog;

    IDirect3D9 *d3d = Synaptix::Client::Renderer::CreateDirect3D9(D3D_SDK_VERSION, opts);
    if (!d3d)
    {
        std::printf("[FAIL] CreateDirect3D9 returned nullptr (D3D11 FL10_0 hardware required)\n");
        return 1;
    }

    TestWindow wndBridge, wndRef;
    if (!wndBridge.Create(L"D3D9BridgeTest", 256, 256) || !wndRef.Create(L"D3D9RefTest", 256, 256))
    {
        d3d->Release();
        return 1;
    }

    if (argc == 2 && std::strcmp(argv[1], "--manta") == 0)
    {
        bool ok = TestMantaMaterial(d3d, wndBridge.hwnd);
        for (const auto &hit : g_unimplementedHits)
            std::printf("[DIAG] %s\n", hit.c_str());
        d3d->Release();
        std::printf("%s Manta material, fixed and translated draws, texture-slot restoration\n", ok ? "PASS" : "FAIL");
        return ok ? 0 : 1;
    }
    bool ok = true;
    ok = ok && TestFactoryAndCaps(d3d);
    ok = ok && TestLifecycleAndResetContracts(d3d, wndBridge.hwnd);
    ok = ok && TestFormatsOffscreenTargetAndStretchRect(d3d, wndBridge.hwnd);
    ok = ok && TestD3D9ExParity3DAndUI(d3d, wndBridge.hwnd, wndRef.hwnd);
    ok = ok && TestVertexDeclMultiStageFogAlphaAndSubViewport(d3d, wndBridge.hwnd, wndRef.hwnd);
    ok = ok && TestProgrammableShadersAndSkinnedMeshParity(d3d, wndBridge.hwnd, wndRef.hwnd);
    ok = ok && TestCacheCoherencyAndMismatchGuard(d3d, wndBridge.hwnd);
    ok = ok && TestCombatBlackQuadRegressions(d3d, wndBridge.hwnd);
    ok = ok && TestControlledDeviceLossAndStartupFallback();
    ok = ok && TestRefractionCoalescingAndQueries(d3d, wndBridge.hwnd);
    ok = ok && TestDrawPrimitiveUPBatchingAndOrdering(d3d, wndBridge.hwnd);
    ok = ok && TestFFWorldPassSplitAndSpecializedVS(d3d, wndBridge.hwnd);
    ok = ok && TestDynamicVBLockPaths(d3d, wndBridge.hwnd);
    ok = ok && TestSceneRenderScaleUpscaleAndNativeUi(d3d, wndBridge.hwnd);
    ok = ok && TestFlatStateCachesAndAniso16x(d3d, wndBridge.hwnd);
    ok = ok && TestScratchTexturePoolLruAndCap(d3d, wndBridge.hwnd);
    ok = ok && TestCpuShadowReleaseAndHookedRefraction4K(d3d, wndBridge.hwnd);
    ok = ok && TestShaderDiskCacheRoundTrip();
    ok = ok && TestCommandRingImGuiAndCrowdBatch(d3d, wndBridge.hwnd);
    ok = ok && Test4KSceneScaleAndDisplayModes(d3d, wndBridge.hwnd);
    ok = ok && BenchmarkState20Throughput(d3d, wndBridge.hwnd);
    ok = ok && RunReleaseMicrobenchmarks();

    const ULONG finalRef = d3d->Release();
    if (finalRef != 0)
    {
        std::printf("[FAIL] IDirect3D9 leaked refs: %lu\n", finalRef);
        ok = false;
    }

    for (const auto &msg : g_diagLogs)
    {
        std::printf("[DIAG] %s\n", msg.c_str());
    }

    std::printf(ok ? "ALL D3D9BridgeTests PASSED\n" : "SOME D3D9BridgeTests FAILED\n");
    return ok ? 0 : 1;
}
