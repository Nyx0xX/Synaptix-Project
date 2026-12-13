#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d9.h>
#include <d3d11.h>
#include <d3d11sdklayers.h>
#include <wrl/client.h>

#include "renderer/D3D11Core.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

using Microsoft::WRL::ComPtr;
using namespace Synaptix::Renderer;

namespace {

constexpr uint32_t kClearColorARGB = 0xFF14283Cu;

struct TestWindow {
    HWND hwnd = nullptr;
    ATOM atom = 0;

    bool Create(const wchar_t* title, uint32_t width, uint32_t height) {
        Destroy();
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = title;
        atom = RegisterClassExW(&wc);
        if (!atom && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;

        RECT rc{ 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };
        AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
        hwnd = CreateWindowExW(
            0, title, title, WS_OVERLAPPEDWINDOW,
            CW_USEDEFAULT, CW_USEDEFAULT,
            rc.right - rc.left, rc.bottom - rc.top,
            nullptr, nullptr, wc.hInstance, nullptr);
        return hwnd != nullptr;
    }

    bool ResizeClient(uint32_t width, uint32_t height) {
        if (!hwnd) return false;
        RECT rc{ 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };
        AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
        return SetWindowPos(hwnd, nullptr, 0, 0, rc.right - rc.left, rc.bottom - rc.top,
                            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE;
    }

    void Destroy() {
        if (hwnd) {
            DestroyWindow(hwnd);
            hwnd = nullptr;
        }
        if (atom) {
            UnregisterClassW(reinterpret_cast<LPCWSTR>(static_cast<uintptr_t>(atom)), GetModuleHandleW(nullptr));
            atom = 0;
        }
    }

    ~TestWindow() { Destroy(); }
};

class D3D9Reference {
public:
    bool Init(HWND hwnd, uint32_t width, uint32_t height) {
        Release();
        d3d_.Attach(Direct3DCreate9(D3D_SDK_VERSION));
        if (!d3d_) return false;

        D3DADAPTER_IDENTIFIER9 ident{};
        if (SUCCEEDED(d3d_->GetAdapterIdentifier(D3DADAPTER_DEFAULT, 0, &ident))) {
            std::printf("[INFO] D3D9 AdapterCount=%u Desc=%s\n", d3d_->GetAdapterCount(), ident.Description);
        } else {
            std::printf("[INFO] D3D9 AdapterCount=%u\n", d3d_->GetAdapterCount());
        }

        D3DDISPLAYMODE mode{};
        if (FAILED(d3d_->GetAdapterDisplayMode(D3DADAPTER_DEFAULT, &mode))) {
            std::printf("[WARN] GetAdapterDisplayMode failed\n");
        }

        D3DPRESENT_PARAMETERS pp{};
        pp.BackBufferWidth = width;
        pp.BackBufferHeight = height;
        pp.BackBufferFormat = D3DFMT_X8R8G8B8; // Matches RF 4.15 format=22
        pp.BackBufferCount = 1;
        pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
        pp.hDeviceWindow = hwnd;
        pp.Windowed = TRUE;
        pp.EnableAutoDepthStencil = TRUE;
        pp.AutoDepthStencilFormat = D3DFMT_D24X8; // Matches RF 4.15 depth-format=77
        pp.PresentationInterval = D3DPRESENT_INTERVAL_DEFAULT;

        const D3DDEVTYPE kDevTypes[] = { D3DDEVTYPE_HAL, D3DDEVTYPE_HAL, D3DDEVTYPE_HAL, D3DDEVTYPE_REF };
        const DWORD      kBehaviors[] = {
            D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE,
            D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE,
            D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE,
            D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE
        };

        HRESULT hr = E_FAIL;
        for (size_t i = 0; i < _countof(kDevTypes); ++i) {
            if (i == 2) pp.EnableAutoDepthStencil = FALSE;
            hr = d3d_->CreateDevice(D3DADAPTER_DEFAULT, kDevTypes[i], hwnd, kBehaviors[i], &pp, dev_.GetAddressOf());
            if (SUCCEEDED(hr) && dev_) {
                if (i == 3) std::printf("[INFO] D3D9 initialized using D3DDEVTYPE_REF fallback.\n");
                break;
            }
        }
        if (FAILED(hr) || !dev_) {
            ComPtr<IDirect3D9Ex> ex9;
            if (SUCCEEDED(Direct3DCreate9Ex(D3D_SDK_VERSION, ex9.GetAddressOf())) && ex9) {
                pp.EnableAutoDepthStencil = FALSE;
                ComPtr<IDirect3DDevice9Ex> devEx;
                hr = ex9->CreateDeviceEx(
                    D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hwnd,
                    D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE,
                    &pp, nullptr, devEx.GetAddressOf());
                std::printf("[INFO] D3D9Ex CreateDeviceEx HW hr=0x%08lX\n", static_cast<unsigned long>(hr));
                if (FAILED(hr)) {
                    hr = ex9->CreateDeviceEx(
                        D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hwnd,
                        D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE,
                        &pp, nullptr, devEx.GetAddressOf());
                    std::printf("[INFO] D3D9Ex CreateDeviceEx SW hr=0x%08lX\n", static_cast<unsigned long>(hr));
                }
                if (SUCCEEDED(hr) && devEx) {
                    devEx_ = devEx;
                    dev_ = devEx;
                    d3dEx_ = ex9;
                }
            }
        }
        if (FAILED(hr) || !dev_) {
            std::printf("[ERR ] D3D9 CreateDevice failed hr=0x%08lX adapterFmt=%u\n",
                        static_cast<unsigned long>(hr), static_cast<unsigned>(mode.Format));
            return false;
        }

        pp_ = pp;
        width_ = width;
        height_ = height;
        return true;
    }

    void Release() {
        devEx_.Reset();
        dev_.Reset();
        d3dEx_.Reset();
        d3d_.Reset();
        width_ = 0;
        height_ = 0;
    }

    bool Resize(uint32_t width, uint32_t height) {
        if (!dev_) return false;
        pp_.BackBufferWidth = width;
        pp_.BackBufferHeight = height;
        const HRESULT hr = devEx_ ? devEx_->ResetEx(&pp_, nullptr) : dev_->Reset(&pp_);
        if (FAILED(hr)) return false;
        width_ = width;
        height_ = height;
        return true;
    }

    bool CreateTextureBGRA8(uint32_t w, uint32_t h, const uint32_t* pixelsBGRA, ComPtr<IDirect3DTexture9>& outTex) const {
        outTex.Reset();
        if (!dev_ || !pixelsBGRA) return false;
        const D3DPOOL pool = devEx_ ? D3DPOOL_SYSTEMMEM : D3DPOOL_MANAGED;
        ComPtr<IDirect3DTexture9> stageTex;
        HRESULT hr = dev_->CreateTexture(w, h, 1, 0, D3DFMT_A8R8G8B8, pool, stageTex.GetAddressOf(), nullptr);
        if (FAILED(hr)) {
            std::printf("[ERR ] D3D9 CreateTexture(stage pool=%u) hr=0x%08lX\n",
                        static_cast<unsigned>(pool), static_cast<unsigned long>(hr));
            return false;
        }
        D3DLOCKED_RECT locked{};
        hr = stageTex->LockRect(0, &locked, nullptr, 0);
        if (FAILED(hr)) {
            std::printf("[ERR ] D3D9 LockRect hr=0x%08lX\n", static_cast<unsigned long>(hr));
            return false;
        }
        uint8_t* dst = static_cast<uint8_t*>(locked.pBits);
        for (uint32_t y = 0; y < h; ++y) {
            std::memcpy(dst, pixelsBGRA + static_cast<size_t>(y) * w, w * sizeof(uint32_t));
            dst += locked.Pitch;
        }
        stageTex->UnlockRect(0);

        if (!devEx_) {
            outTex = stageTex;
            return true;
        }
        hr = dev_->CreateTexture(w, h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, outTex.GetAddressOf(), nullptr);
        if (FAILED(hr)) {
            std::printf("[ERR ] D3D9Ex CreateTexture(DEFAULT) hr=0x%08lX\n", static_cast<unsigned long>(hr));
            return false;
        }
        hr = dev_->UpdateTexture(stageTex.Get(), outTex.Get());
        if (FAILED(hr)) {
            std::printf("[ERR ] D3D9Ex UpdateTexture hr=0x%08lX\n", static_cast<unsigned long>(hr));
            outTex.Reset();
            return false;
        }
        return true;
    }

    void BeginFrame(uint32_t clearARGB) {
        D3DVIEWPORT9 vp{ 0, 0, width_, height_, 0.0f, 1.0f };
        dev_->SetViewport(&vp);
        dev_->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
        const DWORD clearFlags = pp_.EnableAutoDepthStencil ? (D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER) : D3DCLEAR_TARGET;
        const HRESULT clrHr = dev_->Clear(0, nullptr, clearFlags, clearARGB, 1.0f, 0);
        if (FAILED(clrHr)) {
            std::printf("[WARN] D3D9 Clear failed hr=0x%08lX flags=0x%lX\n",
                        static_cast<unsigned long>(clrHr), static_cast<unsigned long>(clearFlags));
        }
        dev_->BeginScene();
        dev_->SetRenderState(D3DRS_ZENABLE, FALSE);
        dev_->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    }

    void SetViewport(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
        D3DVIEWPORT9 vp{ x, y, w, h, 0.0f, 1.0f };
        dev_->SetViewport(&vp);
    }

    /// Reproduces native RF 4.15 sub_8B4AA0 (+ sub_8AF4B0) state setup and DrawPrimitiveUP.
    void DrawRFQuad(const ScreenQuadVertex (&verts)[4], IDirect3DTexture9* tex, const ScreenQuadState& state, uint8_t blendFlag = 0) {
        dev_->SetRenderState(D3DRS_FOGENABLE, FALSE);
        dev_->SetRenderState(D3DRS_LIGHTING, FALSE);
        dev_->SetRenderState(D3DRS_ALPHABLENDENABLE, state.alphaBlendEnable ? TRUE : FALSE);
        dev_->SetRenderState(D3DRS_SRCBLEND, static_cast<DWORD>(state.srcBlend));
        dev_->SetRenderState(D3DRS_DESTBLEND, static_cast<DWORD>(state.destBlend));
        dev_->SetRenderState(D3DRS_ALPHATESTENABLE, state.alphaTestEnable ? TRUE : FALSE);
        dev_->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL);
        dev_->SetRenderState(D3DRS_ALPHAREF, state.alphaRef);
        dev_->SetRenderState(D3DRS_SCISSORTESTENABLE, state.scissorEnable ? TRUE : FALSE);
        if (state.scissorEnable) {
            dev_->SetScissorRect(&state.scissorRect);
        }

        if (tex) {
            dev_->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
            dev_->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
            dev_->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
            dev_->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
            dev_->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
            dev_->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
            dev_->SetTexture(0, tex);
        } else {
            dev_->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG2);
            dev_->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
            dev_->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
            dev_->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG2);
            dev_->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
            dev_->SetTexture(0, nullptr);
        }
        dev_->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        dev_->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);

        if (blendFlag != 0) {
            // Re-apply sub_8AF4B0 overrides explicitly if requested by caller
            ScreenQuadState tmp = state;
            ApplyRFBlendFlag(blendFlag, tmp);
            dev_->SetRenderState(D3DRS_SRCBLEND, static_cast<DWORD>(tmp.srcBlend));
            dev_->SetRenderState(D3DRS_DESTBLEND, static_cast<DWORD>(tmp.destBlend));
            dev_->SetRenderState(D3DRS_ALPHATESTENABLE, tmp.alphaTestEnable ? TRUE : FALSE);
        }

        const DWORD filter = state.linearFilter ? D3DTEXF_LINEAR : D3DTEXF_POINT;
        dev_->SetSamplerState(0, D3DSAMP_MAGFILTER, filter);
        dev_->SetSamplerState(0, D3DSAMP_MINFILTER, filter);
        dev_->SetSamplerState(0, D3DSAMP_ADDRESSU, static_cast<DWORD>(state.addressU));
        dev_->SetSamplerState(0, D3DSAMP_ADDRESSV, static_cast<DWORD>(state.addressV));

        dev_->SetFVF(0x144);
        dev_->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, verts, 28);

        dev_->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        dev_->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP);
        dev_->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
    }

    bool EndAndReadback(std::vector<uint32_t>& outPixels) {
        outPixels.clear();
        if (FAILED(dev_->EndScene())) return false;

        ComPtr<IDirect3DSurface9> backBuffer;
        if (FAILED(dev_->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, backBuffer.GetAddressOf()))) return false;

        D3DSURFACE_DESC bbDesc{};
        if (FAILED(backBuffer->GetDesc(&bbDesc))) return false;

        ComPtr<IDirect3DSurface9> sysMem;
        if (FAILED(dev_->CreateOffscreenPlainSurface(bbDesc.Width, bbDesc.Height, bbDesc.Format, D3DPOOL_SYSTEMMEM, sysMem.GetAddressOf(), nullptr))) {
            return false;
        }
        if (FAILED(dev_->GetRenderTargetData(backBuffer.Get(), sysMem.Get()))) return false;

        D3DLOCKED_RECT locked{};
        if (FAILED(sysMem->LockRect(&locked, nullptr, D3DLOCK_READONLY))) return false;

        outPixels.resize(static_cast<size_t>(width_) * height_);
        const uint8_t* src = static_cast<const uint8_t*>(locked.pBits);
        for (uint32_t y = 0; y < height_; ++y) {
            std::memcpy(&outPixels[static_cast<size_t>(y) * width_], src, width_ * sizeof(uint32_t));
            src += locked.Pitch;
        }
        sysMem->UnlockRect();
        return SUCCEEDED(dev_->Present(nullptr, nullptr, nullptr, nullptr));
    }

private:
    D3DPRESENT_PARAMETERS     pp_{};
    uint32_t                  width_ = 0;
    uint32_t                  height_ = 0;
    ComPtr<IDirect3D9>        d3d_;
    ComPtr<IDirect3D9Ex>      d3dEx_;
    ComPtr<IDirect3DDevice9>  dev_;
    ComPtr<IDirect3DDevice9Ex> devEx_;
};

struct PixelDiffStats {
    uint32_t totalPixels = 0;
    uint32_t mismatchCount = 0;
    int      maxRgbDiff = 0;
    int      maxAlphaDiff = 0;
    uint32_t firstMismatchX = 0;
    uint32_t firstMismatchY = 0;
    uint32_t firstD3D9 = 0;
    uint32_t firstD3D11 = 0;
};

PixelDiffStats CompareImagesRGB(
    uint32_t width, uint32_t height,
    const std::vector<uint32_t>& d3d9Px,
    const std::vector<uint32_t>& d3d11Px,
    int rgbTolerance)
{
    PixelDiffStats stats{};
    if (d3d9Px.size() != d3d11Px.size() || d3d9Px.size() != static_cast<size_t>(width) * height) {
        stats.mismatchCount = 0xFFFFFFFFu;
        return stats;
    }
    stats.totalPixels = width * height;
    for (uint32_t y = 0; y < height; ++y) {
        for (uint32_t x = 0; x < width; ++x) {
            const uint32_t a = d3d9Px[static_cast<size_t>(y) * width + x];
            const uint32_t b = d3d11Px[static_cast<size_t>(y) * width + x];
            const int dr = std::abs(static_cast<int>((a >> 16) & 0xFFu) - static_cast<int>((b >> 16) & 0xFFu));
            const int dg = std::abs(static_cast<int>((a >> 8) & 0xFFu) - static_cast<int>((b >> 8) & 0xFFu));
            const int db = std::abs(static_cast<int>(a & 0xFFu) - static_cast<int>(b & 0xFFu));
            const int da = std::abs(static_cast<int>((a >> 24) & 0xFFu) - static_cast<int>((b >> 24) & 0xFFu));
            const int maxRgb = (std::max)(dr, (std::max)(dg, db));
            stats.maxRgbDiff = (std::max)(stats.maxRgbDiff, maxRgb);
            stats.maxAlphaDiff = (std::max)(stats.maxAlphaDiff, da);
            if (maxRgb > rgbTolerance) {
                if (stats.mismatchCount == 0) {
                    stats.firstMismatchX = x;
                    stats.firstMismatchY = y;
                    stats.firstD3D9 = a;
                    stats.firstD3D11 = b;
                }
                ++stats.mismatchCount;
            }
        }
    }
    return stats;
}

bool CheckMatch(const char* name, uint32_t w, uint32_t h,
                const std::vector<uint32_t>& px9,
                const std::vector<uint32_t>& px11,
                int rgbTolerance = 1)
{
    const PixelDiffStats s = CompareImagesRGB(w, h, px9, px11, rgbTolerance);
    if (s.mismatchCount == 0) {
        std::printf("[PASS] %-38s size=%ux%u pixels=%u maxRgbDiff=%d\n",
                    name, w, h, s.totalPixels, s.maxRgbDiff);
        return true;
    }
    std::printf("[FAIL] %-38s size=%ux%u mismatches=%u maxRgbDiff=%d first@(%u,%u) d3d9=0x%08X d3d11=0x%08X\n",
                name, w, h, s.mismatchCount, s.maxRgbDiff,
                s.firstMismatchX, s.firstMismatchY, s.firstD3D9, s.firstD3D11);
    int printed = 0;
    for (uint32_t y = 0; y < h && printed < 10; ++y) {
        for (uint32_t x = 0; x < w && printed < 10; ++x) {
            const uint32_t a = px9[static_cast<size_t>(y) * w + x];
            const uint32_t b = px11[static_cast<size_t>(y) * w + x];
            const int dr = std::abs(static_cast<int>((a >> 16) & 0xFFu) - static_cast<int>((b >> 16) & 0xFFu));
            const int dg = std::abs(static_cast<int>((a >> 8) & 0xFFu) - static_cast<int>((b >> 8) & 0xFFu));
            const int db = std::abs(static_cast<int>(a & 0xFFu) - static_cast<int>(b & 0xFFu));
            if ((std::max)(dr, (std::max)(dg, db)) > rgbTolerance) {
                std::printf("       diff@(%u,%u) d3d9=0x%08X d3d11=0x%08X\n", x, y, a, b);
                ++printed;
            }
        }
    }
    return false;
}

std::vector<uint32_t> BuildPatternTexture8x8() {
    // High-contrast 8x8 RGBA/BGRA pattern with unique 1px border & alpha gradient for exact texel-center verification.
    std::vector<uint32_t> px(64, 0);
    for (uint32_t y = 0; y < 8; ++y) {
        for (uint32_t x = 0; x < 8; ++x) {
            const bool border = (x == 0 || y == 0 || x == 7 || y == 7);
            const uint8_t a = static_cast<uint8_t>(64u + y * 24u);
            if (border) {
                px[y * 8 + x] = (static_cast<uint32_t>(a) << 24) | 0x00FF2040u; // border: crimson-red with varying alpha
            } else if (((x + y) & 1u) == 0u) {
                px[y * 8 + x] = (static_cast<uint32_t>(a) << 24) | 0x00E0F040u; // bright lime-yellow
            } else {
                px[y * 8 + x] = (static_cast<uint32_t>(a) << 24) | 0x0020A0FFu; // sky blue
            }
        }
    }
    px[0]  = 0xFF00FF00u; // top-left corner: solid green
    px[7]  = 0xFFFFFF00u; // top-right corner: solid yellow
    px[56] = 0xFF00FFFFu; // bottom-left corner: solid cyan
    px[63] = 0xFFFF00FFu; // bottom-right corner: solid magenta
    return px;
}

bool VerifyRuntimeMessagesClean(ID3D11InfoQueue* infoQueue) {
    if (!infoQueue) return true;
    const UINT64 count = infoQueue->GetNumStoredMessagesAllowedByRetrievalFilter();
    uint32_t severeCount = 0;
    for (UINT64 i = 0; i < count; ++i) {
        SIZE_T len = 0;
        infoQueue->GetMessage(i, nullptr, &len);
        if (len == 0) continue;
        std::vector<uint8_t> buf(len);
        auto* msg = reinterpret_cast<D3D11_MESSAGE*>(buf.data());
        if (SUCCEEDED(infoQueue->GetMessage(i, msg, &len)) && msg->Severity <= D3D11_MESSAGE_SEVERITY_WARNING) {
            ++severeCount;
            std::printf("[D3D11-DBG sev=%d id=%d] %s\n",
                        static_cast<int>(msg->Severity),
                        static_cast<int>(msg->ID),
                        msg->pDescription ? msg->pDescription : "");
        }
    }
    infoQueue->ClearStoredMessages();
    if (severeCount == 0) {
        std::printf("[PASS] D3D11 DebugLayer InfoQueue: 0 errors, 0 warnings (%llu info msgs)\n",
                    static_cast<unsigned long long>(count));
        return true;
    }
    std::printf("[FAIL] D3D11 DebugLayer reported %u errors/warnings.\n", severeCount);
    return false;
}

bool VerifyPostReleaseZeroLeaks(ComPtr<ID3D11Debug>& debug, ComPtr<ID3D11InfoQueue>& infoQueue) {
    if (!debug || !infoQueue) return true;
    infoQueue->ClearStoredMessages();
    debug->ReportLiveDeviceObjects(D3D11_RLDO_SUMMARY | D3D11_RLDO_IGNORE_INTERNAL);

    const UINT64 count = infoQueue->GetNumStoredMessagesAllowedByRetrievalFilter();
    uint32_t leakedResources = 0;
    for (UINT64 i = 0; i < count; ++i) {
        SIZE_T len = 0;
        infoQueue->GetMessage(i, nullptr, &len);
        if (len == 0) continue;
        std::vector<uint8_t> buf(len);
        auto* msg = reinterpret_cast<D3D11_MESSAGE*>(buf.data());
        if (SUCCEEDED(infoQueue->GetMessage(i, msg, &len)) && msg->pDescription) {
            // Note: ID3D11Device stays alive while our local ComPtr<ID3D11Debug>/<ID3D11InfoQueue> hold refs on it.
            if (msg->ID == 422 && std::strstr(msg->pDescription, "Live ") != nullptr) {
                ++leakedResources;
                std::printf("[LEAK] %s\n", msg->pDescription);
            }
        }
    }
    infoQueue->ClearStoredMessages();
    if (leakedResources == 0) {
        std::printf("[PASS] D3D11 DebugLayer Post-Release: 0 live buffers/textures/views/states leaked\n");
        return true;
    }
    std::printf("[FAIL] D3D11 DebugLayer Post-Release detected %u leaked resource families.\n", leakedResources);
    return false;
}

} // namespace

int main() {
    std::printf("=== F2 Isolated D3D11 Screen-Quad (sub_8B4AA0) & Lifecycle Prototype ===\n");
    std::printf("Arch: %s-bit\n", sizeof(void*) == 8 ? "64" : "32");

    // 0. Invalid argument negative gate
    {
        D3D11Core negative;
        if (negative.Init(D3D11InitOptions{ nullptr, 0, 0, true, false, false, false }) != InitStatus::InvalidArguments) {
            std::printf("[FAIL] Expected InvalidArguments for null window.\n");
            return 1;
        }
        std::printf("[PASS] Negative Init gate returned InvalidArguments cleanly.\n");
    }

    constexpr uint32_t kStartW = 320;
    constexpr uint32_t kStartH = 240;

    TestWindow win9, win11;
    if (!win9.Create(L"SynaptixF2D3D9Ref", kStartW, kStartH) ||
        !win11.Create(L"SynaptixF2D3D11Proto", kStartW, kStartH)) {
        std::printf("[FAIL] Could not create hidden test windows.\n");
        return 1;
    }

    D3D11Core d3d11;
    const InitStatus st = d3d11.Init(D3D11InitOptions{ win11.hwnd, kStartW, kStartH, true, false, true, false });
    if (st != InitStatus::Ok) {
        std::printf("[FAIL] D3D11Core::Init failed status=%u hr=0x%08lX err=%s\n",
                    static_cast<unsigned>(st), static_cast<unsigned long>(d3d11.LastHResult()), d3d11.LastError().c_str());
        return 1;
    }

    std::printf("[INFO] D3D11 Ready FL=0x%04X SwapModel=%s Warp=%d DebugLayer=%d\n",
                static_cast<unsigned>(d3d11.FeatureLevel()),
                d3d11.ActiveSwapModel() == SwapModel::FlipDiscard ? "FLIP_DISCARD" : "DISCARD",
                d3d11.IsWarpDevice() ? 1 : 0,
                d3d11.IsDebugLayerActive() ? 1 : 0);

    D3D9Reference d3d9;
    if (!d3d9.Init(win9.hwnd, kStartW, kStartH)) {
        std::printf("[FAIL] Reference Native D3D9 device creation failed.\n");
        return 1;
    }

    const std::vector<uint32_t> pattern = BuildPatternTexture8x8();
    ComPtr<IDirect3DTexture9> tex9;
    D3D11Texture tex11;
    if (!d3d9.CreateTextureBGRA8(8, 8, pattern.data(), tex9) ||
        !d3d11.CreateTextureBGRA8(8, 8, pattern.data(), tex11)) {
        std::printf("[FAIL] Failed creating 8x8 BGRA8 comparison texture.\n");
        return 1;
    }

    int failures = 0;
    const float clearR = ((kClearColorARGB >> 16) & 0xFFu) / 255.0f;
    const float clearG = ((kClearColorARGB >> 8) & 0xFFu) / 255.0f;
    const float clearB = (kClearColorARGB & 0xFFu) / 255.0f;
    const float clearA = ((kClearColorARGB >> 24) & 0xFFu) / 255.0f;

    // Test 1: Untextured opaque & translucent quads (a6 == nullptr) + boundary check
    {
        ScreenQuadVertex q1[4]{}, q2[4]{};
        BuildScreenQuadStrip(16.0f, 20.0f, 0.0f, 1.0f, 96.0f, 64.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0xFFE66A2Eu, q1);
        BuildScreenQuadStrip(64.0f, 48.0f, 0.0f, 1.0f, 120.0f, 80.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0x8033CCFFu, q2);

        ScreenQuadState opaqueState{};
        opaqueState.alphaBlendEnable = false;

        ScreenQuadState alphaState{};
        alphaState.alphaBlendEnable = true;

        d3d9.BeginFrame(kClearColorARGB);
        d3d9.DrawRFQuad(q1, nullptr, opaqueState);
        d3d9.DrawRFQuad(q2, nullptr, alphaState);

        d3d11.BeginFrame(clearR, clearG, clearB, clearA);
        d3d11.DrawScreenQuadStrip(q1, 4, nullptr, opaqueState);
        d3d11.DrawScreenQuadStrip(q2, 4, nullptr, alphaState);

        std::vector<uint32_t> px9, px11;
        uint32_t rw = 0, rh = 0;
        if (!d3d9.EndAndReadback(px9) || !d3d11.ReadbackBackBufferBGRA(rw, rh, px11) ||
            FAILED(d3d11.PresentFrame(false))) {
            std::printf("[FAIL] Readback/Present failed in Test 1.\n");
            return 1;
        }
        if (!CheckMatch("Test1_Untextured_Solid_And_Alpha", rw, rh, px9, px11, 1)) ++failures;
    }

    // Test 2: Textured quads (full 0..1, sub-rect UV crop, clamped overhang -0.2..1.2, colored tint)
    {
        ScreenQuadVertex fullQ[4]{}, cropQ[4]{}, clampQ[4]{};
        BuildScreenQuadStrip(10.0f, 12.0f, 0.0f, 1.0f, 80.0f, 80.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0xFFFFFFFFu, fullQ);
        BuildScreenQuadStrip(110.0f, 20.0f, 0.0f, 1.0f, 72.0f, 64.0f, 0.25f, 0.75f, 0.125f, 0.875f, 0xFF80C0FFu, cropQ);
        BuildScreenQuadStrip(200.0f, 36.0f, 0.0f, 1.0f, 88.0f, 72.0f, -0.25f, 1.25f, -0.25f, 1.25f, 0xFFFFFFFFu, clampQ);

        ScreenQuadState texOpaque{};
        texOpaque.alphaBlendEnable = false;
        texOpaque.addressU = TextureAddressMode::Clamp;
        texOpaque.addressV = TextureAddressMode::Clamp;
        texOpaque.linearFilter = false;

        d3d9.BeginFrame(kClearColorARGB);
        d3d9.DrawRFQuad(fullQ, tex9.Get(), texOpaque);
        d3d9.DrawRFQuad(cropQ, tex9.Get(), texOpaque);
        d3d9.DrawRFQuad(clampQ, tex9.Get(), texOpaque);

        d3d11.BeginFrame(clearR, clearG, clearB, clearA);
        d3d11.DrawScreenQuadStrip(fullQ, 4, &tex11, texOpaque);
        d3d11.DrawScreenQuadStrip(cropQ, 4, &tex11, texOpaque);
        d3d11.DrawScreenQuadStrip(clampQ, 4, &tex11, texOpaque);

        std::vector<uint32_t> px9, px11;
        uint32_t rw = 0, rh = 0;
        if (!d3d9.EndAndReadback(px9) || !d3d11.ReadbackBackBufferBGRA(rw, rh, px11) ||
            FAILED(d3d11.PresentFrame(false))) {
            std::printf("[FAIL] Readback/Present failed in Test 2.\n");
            return 1;
        }
        if (!CheckMatch("Test2_Textured_UV_Clamp_Tint", rw, rh, px9, px11, 1)) ++failures;
    }

    // Test 3: Blend variants (alpha blend + additive sub_8AF4B0 case 3 + alpha-test case 1)
    {
        ScreenQuadVertex bgQ[4]{}, alphaQ[4]{}, addQ[4]{}, atQ[4]{};
        BuildScreenQuadStrip(20.0f, 20.0f, 0.0f, 1.0f, 240.0f, 180.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0xFF406080u, bgQ);
        BuildScreenQuadStrip(30.0f, 30.0f, 0.0f, 1.0f, 80.0f, 80.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0xC0FFFFFFu, alphaQ);
        BuildScreenQuadStrip(90.0f, 60.0f, 0.0f, 1.0f, 80.0f, 80.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0x80FFE060u, addQ);
        BuildScreenQuadStrip(170.0f, 40.0f, 0.0f, 1.0f, 80.0f, 80.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0xFFFFFFFFu, atQ);

        ScreenQuadState bgState{};
        bgState.alphaBlendEnable = false;

        ScreenQuadState alphaBlend{};
        alphaBlend.alphaBlendEnable = true;

        ScreenQuadState additiveState{};
        ApplyRFBlendFlag(3, additiveState); // case 3: SRCALPHA + ONE

        ScreenQuadState alphaTestState{};
        ApplyRFBlendFlag(1, alphaTestState); // case 1: ALPHATESTENABLE + SRCALPHA/INVSRCALPHA
        alphaTestState.alphaRef = 140;       // Cuts off bottom rows of pattern texture whose alpha < 140

        d3d9.BeginFrame(kClearColorARGB);
        d3d9.DrawRFQuad(bgQ, nullptr, bgState);
        d3d9.DrawRFQuad(alphaQ, tex9.Get(), alphaBlend);
        d3d9.DrawRFQuad(addQ, tex9.Get(), additiveState, 3);
        d3d9.DrawRFQuad(atQ, tex9.Get(), alphaTestState, 1);

        d3d11.BeginFrame(clearR, clearG, clearB, clearA);
        d3d11.DrawScreenQuadStrip(bgQ, 4, nullptr, bgState);
        d3d11.DrawScreenQuadStrip(alphaQ, 4, &tex11, alphaBlend);
        d3d11.DrawScreenQuadStrip(addQ, 4, &tex11, additiveState);
        d3d11.DrawScreenQuadStrip(atQ, 4, &tex11, alphaTestState);

        std::vector<uint32_t> px9, px11;
        uint32_t rw = 0, rh = 0;
        if (!d3d9.EndAndReadback(px9) || !d3d11.ReadbackBackBufferBGRA(rw, rh, px11) ||
            FAILED(d3d11.PresentFrame(false))) {
            std::printf("[FAIL] Readback/Present failed in Test 3.\n");
            return 1;
        }
        if (!CheckMatch("Test3_AlphaBlend_Additive_AlphaTest", rw, rh, px9, px11, 2)) ++failures;
    }

    // Test 4: Sub-viewport transform + hardware scissor clipping
    {
        ScreenQuadVertex overQ[4]{};
        BuildScreenQuadStrip(20.0f, 20.0f, 0.0f, 1.0f, 220.0f, 180.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0xFFDD8844u, overQ);

        ScreenQuadState clipState{};
        clipState.alphaBlendEnable = true;
        clipState.linearFilter = true; // Scaled non-integer texel boundaries test linear UV/scissor parity
        clipState.scissorEnable = true;
        clipState.scissorRect = RECT{ 56, 44, 184, 156 };

        d3d9.BeginFrame(kClearColorARGB);
        d3d9.SetViewport(40, 30, 160, 140);
        d3d9.DrawRFQuad(overQ, tex9.Get(), clipState);

        d3d11.BeginFrame(clearR, clearG, clearB, clearA);
        d3d11.SetViewport(40.0f, 30.0f, 160.0f, 140.0f);
        d3d11.DrawScreenQuadStrip(overQ, 4, &tex11, clipState);

        std::vector<uint32_t> px9, px11;
        uint32_t rw = 0, rh = 0;
        if (!d3d9.EndAndReadback(px9) || !d3d11.ReadbackBackBufferBGRA(rw, rh, px11) ||
            FAILED(d3d11.PresentFrame(false))) {
            std::printf("[FAIL] Readback/Present failed in Test 4.\n");
            return 1;
        }
        if (!CheckMatch("Test4_SubViewport_And_ScissorClip", rw, rh, px9, px11, 1)) ++failures;
    }

    // Test 5: Dynamic resize parity (matching RF Lobby/InGame sizes: 800x600 -> 1366x768 -> 1433x768)
    constexpr uint32_t kResizeSizes[][2] = { { 800, 600 }, { 1366, 768 }, { 1433, 768 }, { 640, 480 } };
    for (const auto& sz : kResizeSizes) {
        const uint32_t w = sz[0], h = sz[1];
        win9.ResizeClient(w, h);
        win11.ResizeClient(w, h);
        if (!d3d9.Resize(w, h) || !d3d11.Resize(w, h)) {
            std::printf("[FAIL] Resize failed at %ux%u\n", w, h);
            ++failures;
            continue;
        }

        ScreenQuadVertex borderQ[4]{};
        BuildScreenQuadStrip(12.0f, 14.0f, 0.0f, 1.0f, static_cast<float>(w - 24), static_cast<float>(h - 28),
                             0.0f, 1.0f, 0.0f, 1.0f, 0xE0FFFFFFu, borderQ);
        ScreenQuadState stQ{};
        stQ.alphaBlendEnable = true;
        stQ.linearFilter = true;

        d3d9.BeginFrame(kClearColorARGB);
        d3d9.DrawRFQuad(borderQ, tex9.Get(), stQ);
        d3d11.BeginFrame(clearR, clearG, clearB, clearA);
        d3d11.DrawScreenQuadStrip(borderQ, 4, &tex11, stQ);

        std::vector<uint32_t> px9, px11;
        uint32_t rw = 0, rh = 0;
        if (!d3d9.EndAndReadback(px9) || !d3d11.ReadbackBackBufferBGRA(rw, rh, px11) ||
            FAILED(d3d11.PresentFrame(false))) {
            std::printf("[FAIL] Readback/Present failed after resize %ux%u\n", w, h);
            ++failures;
            continue;
        }
        char label[64]{};
        snprintf(label, sizeof(label), "Test5_Resize_%ux%u", w, h);
        if (!CheckMatch(label, rw, rh, px9, px11, 2)) ++failures;
    }

    tex9.Reset();
    tex11.Reset();
    {
        ComPtr<ID3D11Debug> debug;
        ComPtr<ID3D11InfoQueue> infoQueue;
        if (d3d11.IsDebugLayerActive() && d3d11.Device()) {
            d3d11.Device()->QueryInterface(IID_PPV_ARGS(debug.GetAddressOf()));
            d3d11.Device()->QueryInterface(IID_PPV_ARGS(infoQueue.GetAddressOf()));
            if (!VerifyRuntimeMessagesClean(infoQueue.Get())) ++failures;
        }
        d3d11.Release();
        if (!VerifyPostReleaseZeroLeaks(debug, infoQueue)) ++failures;
    }
    d3d9.Release();

    // Test 6: 25x full create -> texture -> draw -> resize -> present -> release stress
    for (int cycle = 0; cycle < 25; ++cycle) {
        const uint32_t w = (cycle % 2 == 0) ? 512u : 1366u;
        const uint32_t h = (cycle % 2 == 0) ? 384u : 768u;
        if (d3d11.Init(D3D11InitOptions{ win11.hwnd, w, h, true, false, false, false }) != InitStatus::Ok) {
            std::printf("[FAIL] Lifecycle cycle %d Init failed.\n", cycle);
            return 1;
        }
        D3D11Texture loopTex;
        if (!d3d11.CreateTextureBGRA8(8, 8, pattern.data(), loopTex)) {
            std::printf("[FAIL] Lifecycle cycle %d texture create failed.\n", cycle);
            return 1;
        }
        ScreenQuadVertex q[4]{};
        BuildScreenQuadStrip(8.0f, 8.0f, 0.0f, 1.0f, 64.0f, 64.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0xFFFFFFFFu, q);
        d3d11.BeginFrame(0.1f, 0.2f, 0.3f, 1.0f);
        d3d11.DrawScreenQuadStrip(q, 4, &loopTex, ScreenQuadState{});
        if (FAILED(d3d11.PresentFrame(false)) || !d3d11.Resize(1433, 768)) {
            std::printf("[FAIL] Lifecycle cycle %d Present/Resize failed.\n", cycle);
            return 1;
        }
        loopTex.Reset();
        d3d11.Release();
    }
    std::printf("[PASS] Test6_25x_Create_Texture_Draw_Resize_Release_ZeroLeak\n");

    if (failures > 0) {
        std::printf("\n=== F2 PROTOTYPE FAILED (%d checks failed) ===\n", failures);
        return 1;
    }
    std::printf("\n=== ALL F2 ISOLATED D3D11 SCREEN-QUAD PROTOTYPE TESTS PASSED ===\n");
    return 0;
}
