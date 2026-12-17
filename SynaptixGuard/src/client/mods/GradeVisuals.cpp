#include "mods/GradeVisuals.h"
#include "core/Logger.h"
#include "addresses/UI.h"
#include "hooks/D3D.h"
#include "MinHook.h"

namespace Mods {

namespace {

typedef int(__cdecl *tGetGradeColor)(unsigned char grade);
typedef char(__thiscall *tGetBoardItemGrade)(void *pThis);
typedef BOOL(__thiscall *tIsSetItemGrade)(void *pThis);
typedef int(__thiscall *tSetEffectMatchRace)(void *pThis, unsigned char race);
typedef BOOL(__thiscall *tSetEffectMatchGrade)(void *pThis, unsigned char race,
                                               unsigned char grade);

tGetGradeColor oGetGradeColor =
    reinterpret_cast<tGetGradeColor>(RVA_GET_GRADE_COLOR);
tIsSetItemGrade oIsSetItemGrade =
    reinterpret_cast<tIsSetItemGrade>(RVA_IS_SET_ITEM_GRADE);
tSetEffectMatchGrade oSetEffectMatchGrade =
    reinterpret_cast<tSetEffectMatchGrade>(RVA_SET_EFFECT_MATCH_GRADE);

int __cdecl hkGetGradeColor(unsigned char grade) {
  auto &gv = GradeVisuals::Get();
  const int color = gv.IsEnabled()
      ? static_cast<int>(GradeVisuals::GetGradeColor(grade))
      : (oGetGradeColor ? oGetGradeColor(grade)
                        : static_cast<int>(GradeVisuals::GetGradeColor(0)));

  if (auto observer = gv.GetObserver()) {
    observer(grade, static_cast<D3DCOLOR>(color));
  }
  return color;
}

BOOL __fastcall hkIsSetItemGrade(void *pThis, void * /*edx*/) {
  if (pThis) {
    const auto fnGetBoardItemGrade =
        reinterpret_cast<tGetBoardItemGrade>(RVA_GET_BOARD_ITEM_GRADE);
    const unsigned char grade =
        static_cast<unsigned char>(fnGetBoardItemGrade(pThis));
    if (grade == GradeVisuals::kGradeMythic) {
      return TRUE;
    }
  }
  return oIsSetItemGrade ? oIsSetItemGrade(pThis) : FALSE;
}

BOOL __fastcall hkSetEffectMatchGrade(void *pThis, void * /*edx*/,
                                      unsigned char race,
                                      unsigned char grade) {
  if (pThis && grade == GradeVisuals::kGradeMythic) {
    const auto fnSetEffectMatchRace =
        reinterpret_cast<tSetEffectMatchRace>(RVA_SET_EFFECT_MATCH_RACE);
    return (fnSetEffectMatchRace(pThis, race) == 1) ? TRUE : FALSE;
  }
  return oSetEffectMatchGrade ? oSetEffectMatchGrade(pThis, race, grade)
                              : FALSE;
}

} // namespace

// Point to the definitive 4.15 AoP global GUIManager
void ***pppGUIManager = (void ***)0x27BB9AC;

void GradeVisuals::Init() {
  LPVOID targetGetColor = reinterpret_cast<LPVOID>(RVA_GET_GRADE_COLOR);
  if (MH_CreateHook(targetGetColor, &hkGetGradeColor,
                    reinterpret_cast<LPVOID *>(&oGetGradeColor)) == MH_OK) {
    MH_EnableHook(targetGetColor);
  }

  LPVOID targetIsSetGrade = reinterpret_cast<LPVOID>(RVA_IS_SET_ITEM_GRADE);
  if (MH_CreateHook(targetIsSetGrade, &hkIsSetItemGrade,
                    reinterpret_cast<LPVOID *>(&oIsSetItemGrade)) == MH_OK) {
    MH_EnableHook(targetIsSetGrade);
  }

  LPVOID targetSetMatchGrade =
      reinterpret_cast<LPVOID>(RVA_SET_EFFECT_MATCH_GRADE);
  if (MH_CreateHook(targetSetMatchGrade, &hkSetEffectMatchGrade,
                    reinterpret_cast<LPVOID *>(&oSetEffectMatchGrade)) ==
      MH_OK) {
    MH_EnableHook(targetSetMatchGrade);
  }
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

void GradeVisuals::QueueBorder(int x, int y, int w, int h, BYTE byGrade,
                               const RECT *pClipRect) {
  if (w <= 0 || h <= 0)
    return;
  if (pClipRect && (pClipRect->right <= pClipRect->left ||
                    pClipRect->bottom <= pClipRect->top))
    return;
  if (m_queuedBorders.size() < 2048) {
    QueuedBorder qb{};
    qb.x = x;
    qb.y = y;
    qb.w = w;
    qb.h = h;
    qb.grade = byGrade;
    if (pClipRect) {
      qb.hasClip = true;
      qb.clipRect = *pClipRect;
    }
    m_queuedBorders.push_back(qb);
  }
}

void GradeVisuals::QueuePadlockBadge(int x, int y, int w, int h,
                                     bool isUnlocking,
                                     const RECT *pClipRect) {
  if (w <= 0 || h <= 0)
    return;
  if (pClipRect && (pClipRect->right <= pClipRect->left ||
                    pClipRect->bottom <= pClipRect->top))
    return;
  if (m_queuedPadlocks.size() < 512) {
    QueuedPadlock qp{};
    qp.x = x;
    qp.y = y;
    qp.w = w;
    qp.h = h;
    qp.isUnlocking = isUnlocking;
    if (pClipRect) {
      qp.hasClip = true;
      qp.clipRect = *pClipRect;
    }
    m_queuedPadlocks.push_back(qp);
  }
}

static void AppendClippedQuadTriList(std::vector<D3D_CUSTOMVERTEX> &out,
                                     float x, float y, float w, float h,
                                     D3DCOLOR cTL, D3DCOLOR cTR, D3DCOLOR cBL,
                                     D3DCOLOR cBR, const RECT *pClipRect) {
  GradeVisuals::ClippedQuad q{};
  if (!GradeVisuals::ClipAxisAlignedQuad(x, y, w, h, cTL, cTR, cBL, cBR,
                                         pClipRect, q)) {
    return;
  }
  const D3D_CUSTOMVERTEX tl{q.x, q.y, 0.0f, 1.0f, q.cTL};
  const D3D_CUSTOMVERTEX tr{q.x + q.w, q.y, 0.0f, 1.0f, q.cTR};
  const D3D_CUSTOMVERTEX bl{q.x, q.y + q.h, 0.0f, 1.0f, q.cBL};
  const D3D_CUSTOMVERTEX br{q.x + q.w, q.y + q.h, 0.0f, 1.0f, q.cBR};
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
  size_t estVerts = m_queuedPadlocks.size() * 48;
  for (const auto &b : m_queuedBorders) {
    estVerts += HasShimmerBorder(b.grade) ? 120u : 24u;
  }
  s_batchVerts.reserve(estVerts);

  const ULONGLONG nowMs = GetTickCount64();

  for (const auto &b : m_queuedBorders) {
    const float fx = static_cast<float>(b.x) + 0.5f;
    const float fy = static_cast<float>(b.y) + 0.5f;
    const float fw = static_cast<float>(b.w) - 2.0f;
    const float fh = static_cast<float>(b.h) - 2.0f;
    const float t = 1.0f;
    if (fw <= 0.0f || fh <= 0.0f)
      continue;

    const RECT *pClip = b.hasClip ? &b.clipRect : nullptr;

    if (HasShimmerBorder(b.grade)) {
      // Forged Energy Frame (Grades 10 & 11):
      // 2px outer frame with 2 opposing high-speed comets (8 perimeter samples) +
      // subtle 1px inner bevel aura + 4 razor pulsing corner fangs (all in 1 DrawPrimitiveUP).
      D3DCOLOR p[8]{};
      EvaluateShimmerPerimeter8(b.grade, nowMs, p);
      const D3DCOLOR peak = GetShimmerPeakColor(b.grade);

      const float outerT = (fw >= 10.0f && fh >= 10.0f) ? 2.0f : 1.0f;
      const float halfW = fw * 0.5f;
      const float halfH = fh * 0.5f;

      // Layer 1: 2px outer forged perimeter (8 half-edge segments = 48 verts)
      // Top: TL(0) -> TM(1) -> TR(2)
      AppendClippedQuadTriList(s_batchVerts, fx, fy, halfW, outerT, p[0], p[1], p[0], p[1], pClip);
      AppendClippedQuadTriList(s_batchVerts, fx + halfW, fy, halfW, outerT, p[1], p[2], p[1], p[2], pClip);
      // Bottom: BL(6) -> BM(5) -> BR(4)
      AppendClippedQuadTriList(s_batchVerts, fx, fy + fh - outerT, halfW, outerT, p[6], p[5], p[6], p[5], pClip);
      AppendClippedQuadTriList(s_batchVerts, fx + halfW, fy + fh - outerT, halfW, outerT, p[5], p[4], p[5], p[4], pClip);
      // Left: TL(0) -> ML(7) -> BL(6)
      AppendClippedQuadTriList(s_batchVerts, fx, fy, outerT, halfH, p[0], p[0], p[7], p[7], pClip);
      AppendClippedQuadTriList(s_batchVerts, fx, fy + halfH, outerT, halfH, p[7], p[7], p[6], p[6], pClip);
      // Right: TR(2) -> MR(3) -> BR(4)
      AppendClippedQuadTriList(s_batchVerts, fx + fw - outerT, fy, outerT, halfH, p[2], p[2], p[3], p[3], pClip);
      AppendClippedQuadTriList(s_batchVerts, fx + fw - outerT, fy + halfH, outerT, halfH, p[3], p[3], p[4], p[4], pClip);

      // Layer 2: 1px inner luminous bevel rim (24 verts)
      const float iw = fw - outerT * 2.0f;
      const float ih = fh - outerT * 2.0f;
      if (iw > 4.0f && ih > 4.0f) {
        const float ix = fx + outerT;
        const float iy = fy + outerT;
        const D3DCOLOR iTL = WithAlpha(p[0], 135);
        const D3DCOLOR iTR = WithAlpha(p[2], 135);
        const D3DCOLOR iBR = WithAlpha(p[4], 135);
        const D3DCOLOR iBL = WithAlpha(p[6], 135);
        AppendClippedQuadTriList(s_batchVerts, ix, iy, iw, 1.0f, iTL, iTR, iTL, iTR, pClip);
        AppendClippedQuadTriList(s_batchVerts, ix, iy + ih - 1.0f, iw, 1.0f, iBL, iBR, iBL, iBR, pClip);
        AppendClippedQuadTriList(s_batchVerts, ix, iy, 1.0f, ih, iTL, iTL, iBL, iBL, pClip);
        AppendClippedQuadTriList(s_batchVerts, ix + iw - 1.0f, iy, 1.0f, ih, iTR, iTR, iBR, iBR, pClip);
      }

      // Layer 3: 4 sharp pulsing corner fangs / L-brackets (48 verts)
      const float minSide = (fw < fh) ? fw : fh;
      if (minSide >= 12.0f) {
        float fangLen = minSide * 0.24f;
        if (fangLen < 4.0f) fangLen = 4.0f;
        if (fangLen > 7.0f) fangLen = 7.0f;
        const float fangT = 2.0f;

        const D3DCOLOR fTL = LerpColorRgb(p[0], peak, 0.50f);
        const D3DCOLOR fTR = LerpColorRgb(p[2], peak, 0.50f);
        const D3DCOLOR fBR = LerpColorRgb(p[4], peak, 0.50f);
        const D3DCOLOR fBL = LerpColorRgb(p[6], peak, 0.50f);
        const D3DCOLOR fTL0 = WithAlpha(fTL, 0);
        const D3DCOLOR fTR0 = WithAlpha(fTR, 0);
        const D3DCOLOR fBR0 = WithAlpha(fBR, 0);
        const D3DCOLOR fBL0 = WithAlpha(fBL, 0);

        // Top-Left L-fang
        AppendClippedQuadTriList(s_batchVerts, fx, fy, fangLen, fangT, fTL, fTL0, fTL, fTL0, pClip);
        AppendClippedQuadTriList(s_batchVerts, fx, fy, fangT, fangLen, fTL, fTL, fTL0, fTL0, pClip);
        // Top-Right L-fang
        AppendClippedQuadTriList(s_batchVerts, fx + fw - fangLen, fy, fangLen, fangT, fTR0, fTR, fTR0, fTR, pClip);
        AppendClippedQuadTriList(s_batchVerts, fx + fw - fangT, fy, fangT, fangLen, fTR, fTR, fTR0, fTR0, pClip);
        // Bottom-Right L-fang
        AppendClippedQuadTriList(s_batchVerts, fx + fw - fangLen, fy + fh - fangT, fangLen, fangT, fBR0, fBR, fBR0, fBR, pClip);
        AppendClippedQuadTriList(s_batchVerts, fx + fw - fangT, fy + fh - fangLen, fangT, fangLen, fBR0, fBR0, fBR, fBR, pClip);
        // Bottom-Left L-fang
        AppendClippedQuadTriList(s_batchVerts, fx, fy + fh - fangT, fangLen, fangT, fBL, fBL0, fBL, fBL0, pClip);
        AppendClippedQuadTriList(s_batchVerts, fx, fy + fh - fangLen, fangT, fangLen, fBL0, fBL0, fBL, fBL, pClip);
      }
    } else {
      const D3DCOLOR color = GetGradeColor(b.grade);
      const BYTE a = (color >> 24) & 0xFF;
      const BYTE r = (color >> 16) & 0xFF;
      const BYTE g = (color >> 8) & 0xFF;
      const BYTE bl = color & 0xFF;

      const D3DCOLOR c1 = D3DCOLOR_ARGB(a, r, g, bl); // Solid
      const D3DCOLOR c0 = D3DCOLOR_ARGB(0, r, g, bl); // Transparent

      // Top, Bottom, Left, Right static 1px diagonal-alpha inset strips
      AppendClippedQuadTriList(s_batchVerts, fx, fy, fw, t, c1, c0, c1, c0, pClip);
      AppendClippedQuadTriList(s_batchVerts, fx, fy + fh - t, fw, t, c0, c1, c0, c1, pClip);
      AppendClippedQuadTriList(s_batchVerts, fx, fy, t, fh, c1, c1, c0, c0, pClip);
      AppendClippedQuadTriList(s_batchVerts, fx + fw - t, fy, t, fh, c0, c0, c1, c1, pClip);
    }
  }

  for (const auto &p : m_queuedPadlocks) {
    const float px = static_cast<float>(p.x + p.w - 13);
    const float py = static_cast<float>(p.y + 2);
    const float pw = 10.0f;
    const float ph = 12.0f;

    const RECT *pClip = p.hasClip ? &p.clipRect : nullptr;

    const D3DCOLOR bodyCol = p.isUnlocking ? D3DCOLOR_ARGB(245, 255, 140, 0)
                                           : D3DCOLOR_ARGB(245, 255, 205, 10);
    const D3DCOLOR shackleCol = p.isUnlocking ? D3DCOLOR_ARGB(255, 255, 220, 160)
                                              : D3DCOLOR_ARGB(255, 240, 240, 245);
    const D3DCOLOR shadowCol = D3DCOLOR_ARGB(180, 10, 10, 10);
    const D3DCOLOR keyholeCol = D3DCOLOR_ARGB(255, 20, 20, 20);

    // 1. Drop shadow plate
    AppendClippedQuadTriList(s_batchVerts, px - 1.0f, py - 1.0f, pw + 2.0f, ph + 2.0f,
                             shadowCol, shadowCol, shadowCol, shadowCol, pClip);
    // 2. Metallic Shackle
    AppendClippedQuadTriList(s_batchVerts, px + 2.0f, py + 1.0f, 2.0f, 4.0f,
                             shackleCol, shackleCol, shackleCol, shackleCol, pClip);
    AppendClippedQuadTriList(s_batchVerts, px + pw - 4.0f, py + 1.0f, 2.0f, 4.0f,
                             shackleCol, shackleCol, shackleCol, shackleCol, pClip);
    AppendClippedQuadTriList(s_batchVerts, px + 2.0f, py + 0.5f, pw - 4.0f, 1.5f,
                             shackleCol, shackleCol, shackleCol, shackleCol, pClip);
    AppendClippedQuadTriList(s_batchVerts, px + 4.0f, py + 2.0f, pw - 8.0f, 2.0f,
                             shadowCol, shadowCol, shadowCol, shadowCol, pClip);
    // 3. Lock Body
    AppendClippedQuadTriList(s_batchVerts, px, py + 4.5f, pw, ph - 4.5f,
                             bodyCol, bodyCol, bodyCol, bodyCol, pClip);
    // 4. Keyhole
    AppendClippedQuadTriList(s_batchVerts, px + 4.0f, py + 6.5f, 2.0f, 2.0f,
                             keyholeCol, keyholeCol, keyholeCol, keyholeCol, pClip);
    AppendClippedQuadTriList(s_batchVerts, px + 4.5f, py + 8.0f, 1.0f, 2.0f,
                             keyholeCol, keyholeCol, keyholeCol, keyholeCol, pClip);
  }

  m_queuedBorders.clear();
  m_queuedPadlocks.clear();
  if (s_batchVerts.empty())
    return;

  // Hardened mid-native-UI D3D9/D3D11 state save & restore so flushing inside
  // CGUIScreen/CGUIContainer/CGUITooltip never leaks pipeline state.
  DWORD oldAlpha = 0, oldSrc = 0, oldDest = 0, oldBlendOp = 0, oldSepAlpha = 0;
  DWORD oldAlphaTest = 0, oldZ = 0, oldZWrite = 0, oldCull = 0;
  DWORD oldLight = 0, oldFog = 0, oldStencil = 0, oldScissor = 0,
        oldColorWrite = 0, oldFVF = 0;
  DWORD oldColorOp0 = 0, oldColorArg10 = 0, oldAlphaOp0 = 0, oldAlphaArg10 = 0,
        oldColorOp1 = 0, oldAlphaOp1 = 0;
  IDirect3DBaseTexture9 *oldTex = nullptr;
  IDirect3DPixelShader9 *oldPS = nullptr;
  IDirect3DVertexShader9 *oldVS = nullptr;
  IDirect3DVertexDeclaration9 *oldDecl = nullptr;
  IDirect3DVertexBuffer9 *oldVB = nullptr;
  UINT oldVbOffset = 0, oldVbStride = 0;

  pDevice->GetRenderState(D3DRS_ALPHABLENDENABLE, &oldAlpha);
  pDevice->GetRenderState(D3DRS_SRCBLEND, &oldSrc);
  pDevice->GetRenderState(D3DRS_DESTBLEND, &oldDest);
  pDevice->GetRenderState(D3DRS_BLENDOP, &oldBlendOp);
  pDevice->GetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, &oldSepAlpha);
  pDevice->GetRenderState(D3DRS_ALPHATESTENABLE, &oldAlphaTest);
  pDevice->GetRenderState(D3DRS_ZENABLE, &oldZ);
  pDevice->GetRenderState(D3DRS_ZWRITEENABLE, &oldZWrite);
  pDevice->GetRenderState(D3DRS_CULLMODE, &oldCull);
  pDevice->GetRenderState(D3DRS_LIGHTING, &oldLight);
  pDevice->GetRenderState(D3DRS_FOGENABLE, &oldFog);
  pDevice->GetRenderState(D3DRS_STENCILENABLE, &oldStencil);
  pDevice->GetRenderState(D3DRS_SCISSORTESTENABLE, &oldScissor);
  pDevice->GetRenderState(D3DRS_COLORWRITEENABLE, &oldColorWrite);
  pDevice->GetTextureStageState(0, D3DTSS_COLOROP, &oldColorOp0);
  pDevice->GetTextureStageState(0, D3DTSS_COLORARG1, &oldColorArg10);
  pDevice->GetTextureStageState(0, D3DTSS_ALPHAOP, &oldAlphaOp0);
  pDevice->GetTextureStageState(0, D3DTSS_ALPHAARG1, &oldAlphaArg10);
  pDevice->GetTextureStageState(1, D3DTSS_COLOROP, &oldColorOp1);
  pDevice->GetTextureStageState(1, D3DTSS_ALPHAOP, &oldAlphaOp1);
  pDevice->GetFVF(&oldFVF);
  pDevice->GetVertexDeclaration(&oldDecl);
  pDevice->GetStreamSource(0, &oldVB, &oldVbOffset, &oldVbStride);
  pDevice->GetTexture(0, &oldTex);
  pDevice->GetPixelShader(&oldPS);
  pDevice->GetVertexShader(&oldVS);

  pDevice->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
  pDevice->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
  pDevice->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
  pDevice->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
  pDevice->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
  pDevice->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
  pDevice->SetRenderState(D3DRS_ZENABLE, FALSE);
  pDevice->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
  pDevice->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
  pDevice->SetRenderState(D3DRS_LIGHTING, FALSE);
  pDevice->SetRenderState(D3DRS_FOGENABLE, FALSE);
  pDevice->SetRenderState(D3DRS_STENCILENABLE, FALSE);
  pDevice->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
  pDevice->SetRenderState(D3DRS_COLORWRITEENABLE, 0x0Fu);
  pDevice->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
  pDevice->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
  pDevice->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
  pDevice->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
  pDevice->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
  pDevice->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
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
  pDevice->SetRenderState(D3DRS_BLENDOP, oldBlendOp);
  pDevice->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, oldSepAlpha);
  pDevice->SetRenderState(D3DRS_ALPHATESTENABLE, oldAlphaTest);
  pDevice->SetRenderState(D3DRS_ZENABLE, oldZ);
  pDevice->SetRenderState(D3DRS_ZWRITEENABLE, oldZWrite);
  pDevice->SetRenderState(D3DRS_CULLMODE, oldCull);
  pDevice->SetRenderState(D3DRS_LIGHTING, oldLight);
  pDevice->SetRenderState(D3DRS_FOGENABLE, oldFog);
  pDevice->SetRenderState(D3DRS_STENCILENABLE, oldStencil);
  pDevice->SetRenderState(D3DRS_SCISSORTESTENABLE, oldScissor);
  pDevice->SetRenderState(D3DRS_COLORWRITEENABLE, oldColorWrite);
  pDevice->SetTextureStageState(0, D3DTSS_COLOROP, oldColorOp0);
  pDevice->SetTextureStageState(0, D3DTSS_COLORARG1, oldColorArg10);
  pDevice->SetTextureStageState(0, D3DTSS_ALPHAOP, oldAlphaOp0);
  pDevice->SetTextureStageState(0, D3DTSS_ALPHAARG1, oldAlphaArg10);
  pDevice->SetTextureStageState(1, D3DTSS_COLOROP, oldColorOp1);
  pDevice->SetTextureStageState(1, D3DTSS_ALPHAOP, oldAlphaOp1);
  if (oldDecl) {
    pDevice->SetVertexDeclaration(oldDecl);
    oldDecl->Release();
  } else {
    pDevice->SetFVF(oldFVF);
  }
  pDevice->SetStreamSource(0, oldVB, oldVbOffset, oldVbStride);
  if (oldVB) oldVB->Release();
  pDevice->SetTexture(0, oldTex);
  if (oldTex) oldTex->Release();
  pDevice->SetPixelShader(oldPS);
  if (oldPS) oldPS->Release();
  pDevice->SetVertexShader(oldVS);
  if (oldVS) oldVS->Release();
}

} // namespace Mods
