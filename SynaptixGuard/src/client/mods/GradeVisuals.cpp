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
  if (m_queuedBorders.size() < 1024) {
    m_queuedBorders.push_back({x, y, w, h, byGrade});
  }
}

void GradeVisuals::FlushBorders() {
  if (m_queuedBorders.empty())
    return;

  IDirect3DDevice9 *pDevice = Hooks::D3D::g_pd3dDevice;
  if (!pDevice) {
    m_queuedBorders.clear();
    return;
  }

  IDirect3DStateBlock9 *pStateBlock = nullptr;
  if (FAILED(pDevice->CreateStateBlock(D3DSBT_ALL, &pStateBlock)))
    pStateBlock = nullptr;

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
  pDevice->SetFVF(D3DFVF_CUSTOMVERTEX);
  pDevice->SetTexture(0, NULL);

  for (const auto &b : m_queuedBorders) {
    D3DCOLOR color = GetGradeColor(b.grade);
    BYTE a = (color >> 24) & 0xFF;
    BYTE r = (color >> 16) & 0xFF;
    BYTE g = (color >> 8) & 0xFF;
    BYTE bl = color & 0xFF;

    D3DCOLOR c1 = D3DCOLOR_ARGB(a, r, g, bl); // Solid
    D3DCOLOR c0 = D3DCOLOR_ARGB(0, r, g, bl); // Transparent

    // 1px Inset with -0.5f coordinate adjustment for DX9 Pixel-Perfect
    float fx = (float)b.x + 0.5f;
    float fy = (float)b.y + 0.5f;
    float fw = (float)b.w - 2.0f;
    float fh = (float)b.h - 2.0f;
    float t = 1.0f;

    D3D_CUSTOMVERTEX vTop[] = {
        {fx, fy, 0.0f, 1.0f, c1},
        {fx + fw, fy, 0.0f, 1.0f, c0},
        {fx, fy + t, 0.0f, 1.0f, c1},
        {fx + fw, fy + t, 0.0f, 1.0f, c0}};

    D3D_CUSTOMVERTEX vBottom[] = {
        {fx, fy + fh - t, 0.0f, 1.0f, c0},
        {fx + fw, fy + fh - t, 0.0f, 1.0f, c1},
        {fx, fy + fh, 0.0f, 1.0f, c0},
        {fx + fw, fy + fh, 0.0f, 1.0f, c1}};

    D3D_CUSTOMVERTEX vLeft[] = {
        {fx, fy, 0.0f, 1.0f, c1},
        {fx + t, fy, 0.0f, 1.0f, c1},
        {fx, fy + fh, 0.0f, 1.0f, c0},
        {fx + t, fy + fh, 0.0f, 1.0f, c0}};

    D3D_CUSTOMVERTEX vRight[] = {
        {fx + fw - t, fy, 0.0f, 1.0f, c0},
        {fx + fw, fy, 0.0f, 1.0f, c0},
        {fx + fw - t, fy + fh, 0.0f, 1.0f, c1},
        {fx + fw, fy + fh, 0.0f, 1.0f, c1}};

    pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, vTop,
                             sizeof(D3D_CUSTOMVERTEX));
    pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, vBottom,
                             sizeof(D3D_CUSTOMVERTEX));
    pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, vLeft,
                             sizeof(D3D_CUSTOMVERTEX));
    pDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, vRight,
                             sizeof(D3D_CUSTOMVERTEX));
  }

  if (pStateBlock) {
    pStateBlock->Apply();
    pStateBlock->Release();
  }

  m_queuedBorders.clear();
}

} // namespace Mods
