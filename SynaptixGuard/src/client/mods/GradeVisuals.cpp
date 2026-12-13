#include "mods/GradeVisuals.h"
#include "core/Logger.h"
#include "addresses/UI.h"
#include "hooks/D3D.h"

namespace Mods {

// Point to the definitive 4.15 AoP global GUIManager
void ***pppGUIManager = (void ***)0x27BB9AC;

void GradeVisuals::Init() {
}

D3DCOLOR GradeVisuals::GetGradeColor(BYTE byGrade) {
  // Authentic 4.15 Grade Color Palette (Provided by RE Expert)
  static const D3DCOLOR GRADE_COLORS[12] = {
      0xFFC8D9FF, // Grade 0  - Blue-Lavender (Native Default)
      0xFFFFFF80, // Grade 1  - Bright Yellow
      0xFFBD91FF, // Grade 2  - Light Purple
      0xFFFC9D07, // Grade 3  - Golden Orange
      0xFF0099FF, // Grade 4  - Sky Blue
      0xFFFFCCFF, // Grade 5  - Pink/Lavender
      0xFF9AF0FC, // Grade 6  - Cyan/Aqua
      0xFF66FF66, // Grade 7  - Neon Green
      0xFF66FF66, // Grade 8  - Neon Green (Same as Grade 7)
      0xFFECD0A6, // Grade 9  - Gold/Wheat
      0xFFFF3B0D, // Grade 10 - Red-Orange
      0xFFC8D9FF  // Grade 10+ Fallback (Same as Grade 0)
  };

  if (byGrade >= 12)
    return GRADE_COLORS[11];
  return GRADE_COLORS[byGrade];
}

// FVF (Flexible Vertex Format) for UI Rendering
#define D3DFVF_CUSTOMVERTEX (D3DFVF_XYZRHW | D3DFVF_DIFFUSE)

struct D3D_CUSTOMVERTEX {
  float x, y, z, rhw;
  D3DCOLOR color;
};

void GradeVisuals::DrawGradientBorder(void *pCustomMgr, int x, int y, int w,
                                      int h, D3DCOLOR color) {
  IDirect3DDevice9 *pDevice = Hooks::D3D::g_pd3dDevice;
  if (!pDevice || w <= 0 || h <= 0)
    return;

  // Lightweight state save (preserves exact prior device state without COM StateBlock overhead)
  DWORD oldAlpha = 0, oldSrc = 0, oldDest = 0, oldZ = 0, oldCull = 0, oldLight = 0, oldFog = 0, oldStencil = 0, oldFVF = 0;
  IDirect3DBaseTexture9 *oldTex = nullptr;
  IDirect3DPixelShader9 *oldPS = nullptr;
  IDirect3DVertexShader9 *oldVS = nullptr;

  pDevice->GetRenderState(D3DRS_ALPHABLENDENABLE, &oldAlpha);
  pDevice->GetRenderState(D3DRS_SRCBLEND, &oldSrc);
  pDevice->GetRenderState(D3DRS_DESTBLEND, &oldDest);
  pDevice->GetRenderState(D3DRS_ZENABLE, &oldZ);
  pDevice->GetRenderState(D3DRS_CULLMODE, &oldCull);
  pDevice->GetRenderState(D3DRS_LIGHTING, &oldLight);
  pDevice->GetRenderState(D3DRS_FOGENABLE, &oldFog);
  pDevice->GetRenderState(D3DRS_STENCILENABLE, &oldStencil);
  pDevice->GetFVF(&oldFVF);
  pDevice->GetTexture(0, &oldTex);
  pDevice->GetPixelShader(&oldPS);
  pDevice->GetVertexShader(&oldVS);

  // --- [ RENDER STATES: SMOOTH GRADIENT ] ---
  pDevice->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
  pDevice->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
  pDevice->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
  pDevice->SetRenderState(D3DRS_ZENABLE, FALSE);
  pDevice->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
  pDevice->SetRenderState(D3DRS_LIGHTING, FALSE);
  pDevice->SetRenderState(D3DRS_FOGENABLE, FALSE);
  pDevice->SetRenderState(D3DRS_STENCILENABLE, FALSE);
  pDevice->SetPixelShader(NULL);
  pDevice->SetVertexShader(NULL);

  BYTE a = (color >> 24) & 0xFF;
  BYTE r = (color >> 16) & 0xFF;
  BYTE g = (color >> 8) & 0xFF;
  BYTE b = color & 0xFF;

  // Absolute Glow: Diagonal Alpha Blending
  D3DCOLOR c1 = D3DCOLOR_ARGB(a, r, g, b); // Solid
  D3DCOLOR c0 = D3DCOLOR_ARGB(0, r, g, b); // Transparent

  // Coordinate adjustment for DX9 Pixel-Perfect (-0.5f offset) + 1px Inset
  // Calibrated for True Inset (Symmetric gap on all sides)
  float fx = (float)x + 0.5f;
  float fy = (float)y + 0.5f;
  float fw = (float)w - 2.0f;
  float fh = (float)h - 2.0f;
  float t = 1.0f;

  // --- TOP (Gradient L to R) ---
  D3D_CUSTOMVERTEX vTop[] = {{fx, fy, 0.0f, 1.0f, c1},
                             {fx + fw, fy, 0.0f, 1.0f, c0},
                             {fx, fy + t, 0.0f, 1.0f, c1},
                             {fx + fw, fy + t, 0.0f, 1.0f, c0}};

  // --- BOTTOM (Gradient L to R) ---
  D3D_CUSTOMVERTEX vBottom[] = {{fx, fy + fh - t, 0.0f, 1.0f, c0},
                                {fx + fw, fy + fh - t, 0.0f, 1.0f, c1},
                                {fx, fy + fh, 0.0f, 1.0f, c0},
                                {fx + fw, fy + fh, 0.0f, 1.0f, c1}};

  // --- LEFT (Gradient T to B) ---
  D3D_CUSTOMVERTEX vLeft[] = {{fx, fy, 0.0f, 1.0f, c1},
                              {fx + t, fy, 0.0f, 1.0f, c1},
                              {fx, fy + fh, 0.0f, 1.0f, c0},
                              {fx + t, fy + fh, 0.0f, 1.0f, c0}};

  // --- RIGHT (Gradient T to B) ---
  D3D_CUSTOMVERTEX vRight[] = {{fx + fw - t, fy, 0.0f, 1.0f, c0},
                               {fx + fw, fy, 0.0f, 1.0f, c0},
                               {fx + fw - t, fy + fh, 0.0f, 1.0f, c1},
                               {fx + fw, fy + fh, 0.0f, 1.0f, c1}};

  pDevice->SetFVF(D3DFVF_CUSTOMVERTEX);
  pDevice->SetTexture(0, NULL);

  pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, vTop,
                           sizeof(D3D_CUSTOMVERTEX));
  pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, vBottom,
                           sizeof(D3D_CUSTOMVERTEX));
  pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, vLeft,
                           sizeof(D3D_CUSTOMVERTEX));
  pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, vRight,
                           sizeof(D3D_CUSTOMVERTEX));

  // Restore the exact prior device state
  pDevice->SetRenderState(D3DRS_ALPHABLENDENABLE, oldAlpha);
  pDevice->SetRenderState(D3DRS_SRCBLEND, oldSrc);
  pDevice->SetRenderState(D3DRS_DESTBLEND, oldDest);
  pDevice->SetRenderState(D3DRS_ZENABLE, oldZ);
  pDevice->SetRenderState(D3DRS_CULLMODE, oldCull);
  pDevice->SetRenderState(D3DRS_LIGHTING, oldLight);
  pDevice->SetRenderState(D3DRS_FOGENABLE, oldFog);
  pDevice->SetRenderState(D3DRS_STENCILENABLE, oldStencil);
  pDevice->SetFVF(oldFVF);
  pDevice->SetTexture(0, oldTex);
  if (oldTex) oldTex->Release();
  pDevice->SetPixelShader(oldPS);
  if (oldPS) oldPS->Release();
  pDevice->SetVertexShader(oldVS);
  if (oldVS) oldVS->Release();
}

void GradeVisuals::DrawBorder(void *pUIObject, int nGrade) {
  if (!pUIObject || nGrade < 0)
    return;

  // Verified 4.15 AoP Offsets for GUI Objects (Rect: +4, +8, +12, +16)
  int x = *(int *)((BYTE *)pUIObject + 4);
  int y = *(int *)((BYTE *)pUIObject + 8);
  int w = *(int *)((BYTE *)pUIObject + 12);
  int h = *(int *)((BYTE *)pUIObject + 16);

  D3DCOLOR color = GetGradeColor((BYTE)nGrade);
  DrawGradientBorder(0, x, y, w, h, color);
}

void GradeVisuals::SetBorderColor(void *pWindow, D3DCOLOR color) {
  if (!pWindow)
    return;
  typedef void(__thiscall * tSet)(void *, D3DCOLOR);
  ((tSet)RVA_SET_BORDER_COLOR)(pWindow, color);
}

void GradeVisuals::QueueBorder(int x, int y, int w, int h, BYTE byGrade) {
  if (w <= 0 || h <= 0)
    return;
  if (m_queuedBorders.size() < 2048) {
    m_queuedBorders.push_back({x, y, w, h, byGrade});
  }
}

void GradeVisuals::QueuePadlockBadge(int x, int y, int w, int h, bool isUnlocking) {
  if (w <= 0 || h <= 0)
    return;
  if (m_queuedPadlocks.size() < 512) {
    m_queuedPadlocks.push_back({x, y, w, h, isUnlocking});
  }
}

static void AppendQuadTriList(std::vector<D3D_CUSTOMVERTEX> &out, float x,
                              float y, float w, float h, D3DCOLOR cTL,
                              D3DCOLOR cTR, D3DCOLOR cBL, D3DCOLOR cBR) {
  const D3D_CUSTOMVERTEX tl{x, y, 0.0f, 1.0f, cTL};
  const D3D_CUSTOMVERTEX tr{x + w, y, 0.0f, 1.0f, cTR};
  const D3D_CUSTOMVERTEX bl{x, y + h, 0.0f, 1.0f, cBL};
  const D3D_CUSTOMVERTEX br{x + w, y + h, 0.0f, 1.0f, cBR};
  out.push_back(tl);
  out.push_back(tr);
  out.push_back(bl);
  out.push_back(tr);
  out.push_back(br);
  out.push_back(bl);
}

void GradeVisuals::FlushBorders() {
  if (m_queuedBorders.empty() && m_queuedPadlocks.empty())
    return;

  IDirect3DDevice9 *pDevice = Hooks::D3D::g_pd3dDevice;
  if (!pDevice) {
    m_queuedBorders.clear();
    m_queuedPadlocks.clear();
    return;
  }

  static std::vector<D3D_CUSTOMVERTEX> s_batchVerts;
  s_batchVerts.clear();
  s_batchVerts.reserve(m_queuedBorders.size() * 24 +
                       m_queuedPadlocks.size() * 48);

  for (const auto &b : m_queuedBorders) {
    const D3DCOLOR color = GetGradeColor(b.grade);
    const BYTE a = (color >> 24) & 0xFF;
    const BYTE r = (color >> 16) & 0xFF;
    const BYTE g = (color >> 8) & 0xFF;
    const BYTE bl = color & 0xFF;

    const D3DCOLOR c1 = D3DCOLOR_ARGB(a, r, g, bl); // Solid
    const D3DCOLOR c0 = D3DCOLOR_ARGB(0, r, g, bl); // Transparent

    const float fx = static_cast<float>(b.x) + 0.5f;
    const float fy = static_cast<float>(b.y) + 0.5f;
    const float fw = static_cast<float>(b.w) - 2.0f;
    const float fh = static_cast<float>(b.h) - 2.0f;
    const float t = 1.0f;
    if (fw <= 0.0f || fh <= 0.0f)
      continue;

    // Top, Bottom, Left, Right gradient strips emitted as triangle list
    AppendQuadTriList(s_batchVerts, fx, fy, fw, t, c1, c0, c1, c0);
    AppendQuadTriList(s_batchVerts, fx, fy + fh - t, fw, t, c0, c1, c0, c1);
    AppendQuadTriList(s_batchVerts, fx, fy, t, fh, c1, c1, c0, c0);
    AppendQuadTriList(s_batchVerts, fx + fw - t, fy, t, fh, c0, c0, c1, c1);
  }

  for (const auto &p : m_queuedPadlocks) {
    const float px = static_cast<float>(p.x + p.w - 13);
    const float py = static_cast<float>(p.y + 2);
    const float pw = 10.0f;
    const float ph = 12.0f;

    const D3DCOLOR bodyCol = p.isUnlocking ? D3DCOLOR_ARGB(245, 255, 140, 0)
                                           : D3DCOLOR_ARGB(245, 255, 205, 10);
    const D3DCOLOR shackleCol = p.isUnlocking ? D3DCOLOR_ARGB(255, 255, 220, 160)
                                              : D3DCOLOR_ARGB(255, 240, 240, 245);
    const D3DCOLOR shadowCol = D3DCOLOR_ARGB(180, 10, 10, 10);
    const D3DCOLOR keyholeCol = D3DCOLOR_ARGB(255, 20, 20, 20);

    // 1. Drop shadow plate
    AppendQuadTriList(s_batchVerts, px - 1.0f, py - 1.0f, pw + 2.0f, ph + 2.0f,
                      shadowCol, shadowCol, shadowCol, shadowCol);
    // 2. Metallic Shackle
    AppendQuadTriList(s_batchVerts, px + 2.0f, py + 1.0f, 2.0f, 4.0f,
                      shackleCol, shackleCol, shackleCol, shackleCol);
    AppendQuadTriList(s_batchVerts, px + pw - 4.0f, py + 1.0f, 2.0f, 4.0f,
                      shackleCol, shackleCol, shackleCol, shackleCol);
    AppendQuadTriList(s_batchVerts, px + 2.0f, py + 0.5f, pw - 4.0f, 1.5f,
                      shackleCol, shackleCol, shackleCol, shackleCol);
    AppendQuadTriList(s_batchVerts, px + 4.0f, py + 2.0f, pw - 8.0f, 2.0f,
                      shadowCol, shadowCol, shadowCol, shadowCol);
    // 3. Lock Body
    AppendQuadTriList(s_batchVerts, px, py + 4.5f, pw, ph - 4.5f,
                      bodyCol, bodyCol, bodyCol, bodyCol);
    // 4. Keyhole
    AppendQuadTriList(s_batchVerts, px + 4.0f, py + 6.5f, 2.0f, 2.0f,
                      keyholeCol, keyholeCol, keyholeCol, keyholeCol);
    AppendQuadTriList(s_batchVerts, px + 4.5f, py + 8.0f, 1.0f, 2.0f,
                      keyholeCol, keyholeCol, keyholeCol, keyholeCol);
  }

  m_queuedBorders.clear();
  m_queuedPadlocks.clear();
  if (s_batchVerts.empty())
    return;

  DWORD oldAlpha = 0, oldSrc = 0, oldDest = 0, oldZ = 0, oldCull = 0;
  DWORD oldLight = 0, oldFog = 0, oldStencil = 0, oldFVF = 0;
  DWORD oldColorOp0 = 0, oldColorArg10 = 0, oldAlphaOp0 = 0, oldAlphaArg10 = 0,
        oldColorOp1 = 0;
  IDirect3DBaseTexture9 *oldTex = nullptr;
  IDirect3DPixelShader9 *oldPS = nullptr;
  IDirect3DVertexShader9 *oldVS = nullptr;

  pDevice->GetRenderState(D3DRS_ALPHABLENDENABLE, &oldAlpha);
  pDevice->GetRenderState(D3DRS_SRCBLEND, &oldSrc);
  pDevice->GetRenderState(D3DRS_DESTBLEND, &oldDest);
  pDevice->GetRenderState(D3DRS_ZENABLE, &oldZ);
  pDevice->GetRenderState(D3DRS_CULLMODE, &oldCull);
  pDevice->GetRenderState(D3DRS_LIGHTING, &oldLight);
  pDevice->GetRenderState(D3DRS_FOGENABLE, &oldFog);
  pDevice->GetRenderState(D3DRS_STENCILENABLE, &oldStencil);
  pDevice->GetTextureStageState(0, D3DTSS_COLOROP, &oldColorOp0);
  pDevice->GetTextureStageState(0, D3DTSS_COLORARG1, &oldColorArg10);
  pDevice->GetTextureStageState(0, D3DTSS_ALPHAOP, &oldAlphaOp0);
  pDevice->GetTextureStageState(0, D3DTSS_ALPHAARG1, &oldAlphaArg10);
  pDevice->GetTextureStageState(1, D3DTSS_COLOROP, &oldColorOp1);
  pDevice->GetFVF(&oldFVF);
  pDevice->GetTexture(0, &oldTex);
  pDevice->GetPixelShader(&oldPS);
  pDevice->GetVertexShader(&oldVS);

  pDevice->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
  pDevice->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
  pDevice->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
  pDevice->SetRenderState(D3DRS_ZENABLE, FALSE);
  pDevice->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
  pDevice->SetRenderState(D3DRS_LIGHTING, FALSE);
  pDevice->SetRenderState(D3DRS_FOGENABLE, FALSE);
  pDevice->SetRenderState(D3DRS_STENCILENABLE, FALSE);
  pDevice->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
  pDevice->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
  pDevice->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
  pDevice->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
  pDevice->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
  pDevice->SetPixelShader(NULL);
  pDevice->SetVertexShader(NULL);
  pDevice->SetFVF(D3DFVF_CUSTOMVERTEX);
  pDevice->SetTexture(0, NULL);

  const UINT primCount = static_cast<UINT>(s_batchVerts.size() / 3);
  pDevice->DrawPrimitiveUP(D3DPT_TRIANGLELIST, primCount, s_batchVerts.data(),
                           sizeof(D3D_CUSTOMVERTEX));

  pDevice->SetRenderState(D3DRS_ALPHABLENDENABLE, oldAlpha);
  pDevice->SetRenderState(D3DRS_SRCBLEND, oldSrc);
  pDevice->SetRenderState(D3DRS_DESTBLEND, oldDest);
  pDevice->SetRenderState(D3DRS_ZENABLE, oldZ);
  pDevice->SetRenderState(D3DRS_CULLMODE, oldCull);
  pDevice->SetRenderState(D3DRS_LIGHTING, oldLight);
  pDevice->SetRenderState(D3DRS_FOGENABLE, oldFog);
  pDevice->SetRenderState(D3DRS_STENCILENABLE, oldStencil);
  pDevice->SetTextureStageState(0, D3DTSS_COLOROP, oldColorOp0);
  pDevice->SetTextureStageState(0, D3DTSS_COLORARG1, oldColorArg10);
  pDevice->SetTextureStageState(0, D3DTSS_ALPHAOP, oldAlphaOp0);
  pDevice->SetTextureStageState(0, D3DTSS_ALPHAARG1, oldAlphaArg10);
  pDevice->SetTextureStageState(1, D3DTSS_COLOROP, oldColorOp1);
  pDevice->SetFVF(oldFVF);
  pDevice->SetTexture(0, oldTex);
  if (oldTex) oldTex->Release();
  pDevice->SetPixelShader(oldPS);
  if (oldPS) oldPS->Release();
  pDevice->SetVertexShader(oldVS);
  if (oldVS) oldVS->Release();
}

} // namespace Mods
