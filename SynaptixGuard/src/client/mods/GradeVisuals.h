#pragma once
#include "core/Globals.h"
#include <d3d9.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <vector>

namespace Mods {
class GradeVisuals {
public:
    // Canonical RF Online 4.55 item grade constants (0..11)
    static constexpr BYTE kMaxDisplayGrade = 11;
    static constexpr size_t kGradeCount = 12;
    static constexpr BYTE kGradeInfernal = 10;
    static constexpr BYTE kGradeMythic = 11;

    // High-contrast 3-stop forged dual-comet shimmer palettes & timing (Grades 10 & 11)
    static constexpr D3DCOLOR kShimmerInfernalTrough = 0xFF5C0004; // Dark Obsidian-Blood
    static constexpr D3DCOLOR kShimmerInfernalMid    = 0xFFF00800; // Blazing Hellfire Crimson
    static constexpr D3DCOLOR kShimmerInfernalPeak   = 0xFFFF7A00; // Incandescent Magma Flare
    static constexpr float kShimmerInfernalPeriodMs  = 1500.0f;

    static constexpr D3DCOLOR kShimmerMythicTrough   = 0xFF001470; // Abyssal Void-Navy
    static constexpr D3DCOLOR kShimmerMythicMid      = 0xFF0055FF; // High-Voltage Electric Cobalt
    static constexpr D3DCOLOR kShimmerMythicPeak     = 0xFF88E8FF; // Razor Ice-Lightning Arc
    static constexpr float kShimmerMythicPeriodMs    = 1350.0f;

    static constexpr float kQuarterPi   = 0.78539816339744830962f;
    static constexpr float kHalfPi      = 1.57079632679489661923f;
    static constexpr float kPi          = 3.14159265358979323846f;
    static constexpr float kThreeHalfPi = 4.71238898038468985769f;
    static constexpr float kTwoPi       = 6.28318530717958647692f;

    using GetGradeColorObserver = void(*)(unsigned char grade, D3DCOLOR color);

    static GradeVisuals& Get() {
        static GradeVisuals instance;
        return instance;
    }

    // Install native GetGradeColor and Grade 11 set-item hooks
    void Init();

    // Runtime toggle controlled by ModConfig.lua via ModSyncClient
    bool IsEnabled() const { return m_enabled.load(std::memory_order_relaxed); }
    void SetEnabled(bool enabled) { m_enabled.store(enabled, std::memory_order_relaxed); }

    // Observer notified on every native GetGradeColor (0x005F6680) invocation
    void SetGetGradeColorObserver(GetGradeColorObserver cb) {
        m_getGradeColorObserver.store(cb, std::memory_order_relaxed);
    }
    GetGradeColorObserver GetObserver() const {
        return m_getGradeColorObserver.load(std::memory_order_relaxed);
    }

    // Pure inline grade palette & shimmer math (testable without D3D9/MinHook link)
    static inline D3DCOLOR GetGradeColor(BYTE byGrade) {
        // Authentic 4.15/4.55 palette (Grades 0..10) + Synaptix Grade 11 [Mythic]
        static constexpr D3DCOLOR kGradeColors[kGradeCount] = {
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
            0xFFFF2400, // Grade 10 - Blood-Hellfire Crimson (Infernal Dragonborn)
            0xFF2E6BFF  // Grade 11 - Deep Abyssal Electric Cobalt (Absolute Zero [Mythic])
        };

        if (byGrade >= kGradeCount) {
            return kGradeColors[0];
        }
        return kGradeColors[byGrade];
    }

    static inline bool IsValidDisplayGrade(BYTE byGrade) {
        return byGrade >= 1 && byGrade <= kMaxDisplayGrade;
    }

    static inline bool HasShimmerBorder(BYTE byGrade) {
        return byGrade == kGradeInfernal || byGrade == kGradeMythic;
    }

    static inline D3DCOLOR GetShimmerPeakColor(BYTE byGrade) {
        if (byGrade == kGradeInfernal) return kShimmerInfernalPeak;
        if (byGrade == kGradeMythic) return kShimmerMythicPeak;
        return GetGradeColor(byGrade);
    }

    static inline D3DCOLOR WithAlpha(D3DCOLOR c, BYTE alpha) {
        return (c & 0x00FFFFFFu) | (static_cast<D3DCOLOR>(alpha) << 24);
    }

    static inline D3DCOLOR EvaluateShimmerColor(BYTE byGrade, ULONGLONG nowMs,
                                                float phaseOffsetRad = 0.0f) {
        D3DCOLOR trough = 0;
        D3DCOLOR mid = 0;
        D3DCOLOR peak = 0;
        float periodMs = 0.0f;
        if (byGrade == kGradeInfernal) {
            trough = kShimmerInfernalTrough;
            mid = kShimmerInfernalMid;
            peak = kShimmerInfernalPeak;
            periodMs = kShimmerInfernalPeriodMs;
        } else if (byGrade == kGradeMythic) {
            trough = kShimmerMythicTrough;
            mid = kShimmerMythicMid;
            peak = kShimmerMythicPeak;
            periodMs = kShimmerMythicPeriodMs;
        } else {
            return GetGradeColor(byGrade);
        }

        // Integer modulo before float conversion keeps exact periodicity across long uptimes.
        // Dual opposing comets: |cos(angle)|^4 creates dark abyssal troughs & razor-bright flares.
        const ULONGLONG periodInt = static_cast<ULONGLONG>(periodMs);
        const float phaseMs = static_cast<float>(nowMs % periodInt);
        const float angle = (kTwoPi * phaseMs) / periodMs + phaseOffsetRad;
        const float wave = std::fabs(std::cos(angle));
        const float energy = wave * wave * wave * wave;
        if (energy < 0.55f) {
            return LerpColorRgb(trough, mid, energy / 0.55f);
        }
        return LerpColorRgb(mid, peak, (energy - 0.55f) / 0.45f);
    }

    static inline void EvaluateShimmerCorners(BYTE byGrade, ULONGLONG nowMs,
                                              D3DCOLOR& cTL, D3DCOLOR& cTR,
                                              D3DCOLOR& cBR, D3DCOLOR& cBL) {
        if (!HasShimmerBorder(byGrade)) {
            const D3DCOLOR c = GetGradeColor(byGrade);
            cTL = cTR = cBR = cBL = c;
            return;
        }
        cTL = EvaluateShimmerColor(byGrade, nowMs, 0.0f);
        cTR = EvaluateShimmerColor(byGrade, nowMs, kHalfPi);
        cBR = EvaluateShimmerColor(byGrade, nowMs, kPi);
        cBL = EvaluateShimmerColor(byGrade, nowMs, kThreeHalfPi);
    }

    // Samples 8 perimeter points clockwise: TL, TM, TR, MR, BR, BM, BL, ML.
    static inline void EvaluateShimmerPerimeter8(BYTE byGrade, ULONGLONG nowMs,
                                                 D3DCOLOR outPts[8]) {
        if (!HasShimmerBorder(byGrade)) {
            const D3DCOLOR c = GetGradeColor(byGrade);
            for (int i = 0; i < 8; ++i) outPts[i] = c;
            return;
        }
        for (int i = 0; i < 8; ++i) {
            outPts[i] = EvaluateShimmerColor(byGrade, nowMs, static_cast<float>(i) * kQuarterPi);
        }
    }

    static inline D3DCOLOR LerpColorRgb(D3DCOLOR c0, D3DCOLOR c1, float t) {
        if (t <= 0.0f) return c0;
        if (t >= 1.0f) return c1;
        const float r0 = static_cast<float>((c0 >> 16) & 0xFFu);
        const float g0 = static_cast<float>((c0 >> 8) & 0xFFu);
        const float b0 = static_cast<float>(c0 & 0xFFu);
        const float r1 = static_cast<float>((c1 >> 16) & 0xFFu);
        const float g1 = static_cast<float>((c1 >> 8) & 0xFFu);
        const float b1 = static_cast<float>(c1 & 0xFFu);
        const BYTE r = static_cast<BYTE>(r0 + (r1 - r0) * t + 0.5f);
        const BYTE g = static_cast<BYTE>(g0 + (g1 - g0) * t + 0.5f);
        const BYTE b = static_cast<BYTE>(b0 + (b1 - b0) * t + 0.5f);
        return D3DCOLOR_ARGB(0xFF, r, g, b);
    }

    static inline D3DCOLOR LerpColorArgb(D3DCOLOR c0, D3DCOLOR c1, float t) {
        if (t <= 0.0f) return c0;
        if (t >= 1.0f) return c1;
        const float a0 = static_cast<float>((c0 >> 24) & 0xFFu);
        const float r0 = static_cast<float>((c0 >> 16) & 0xFFu);
        const float g0 = static_cast<float>((c0 >> 8) & 0xFFu);
        const float b0 = static_cast<float>(c0 & 0xFFu);
        const float a1 = static_cast<float>((c1 >> 24) & 0xFFu);
        const float r1 = static_cast<float>((c1 >> 16) & 0xFFu);
        const float g1 = static_cast<float>((c1 >> 8) & 0xFFu);
        const float b1 = static_cast<float>(c1 & 0xFFu);
        const BYTE a = static_cast<BYTE>(a0 + (a1 - a0) * t + 0.5f);
        const BYTE r = static_cast<BYTE>(r0 + (r1 - r0) * t + 0.5f);
        const BYTE g = static_cast<BYTE>(g0 + (g1 - g0) * t + 0.5f);
        const BYTE b = static_cast<BYTE>(b0 + (b1 - b0) * t + 0.5f);
        return D3DCOLOR_ARGB(a, r, g, b);
    }

    struct ClippedQuad {
        float x, y, w, h;
        D3DCOLOR cTL, cTR, cBL, cBR;
    };

    static inline bool ClipAxisAlignedQuad(
        float x, float y, float w, float h,
        D3DCOLOR cTL, D3DCOLOR cTR, D3DCOLOR cBL, D3DCOLOR cBR,
        const RECT* pClipRect, ClippedQuad& out) {
        if (w <= 0.0f || h <= 0.0f) {
            return false;
        }
        if (!pClipRect) {
            out = {x, y, w, h, cTL, cTR, cBL, cBR};
            return true;
        }
        if (pClipRect->right <= pClipRect->left || pClipRect->bottom <= pClipRect->top) {
            return false;
        }

        const float x0 = x;
        const float y0 = y;
        const float x1 = x + w;
        const float y1 = y + h;

        const float clipL = static_cast<float>(pClipRect->left);
        const float clipT = static_cast<float>(pClipRect->top);
        const float clipR = static_cast<float>(pClipRect->right);
        const float clipB = static_cast<float>(pClipRect->bottom);

        const float nx0 = (std::max)(x0, clipL);
        const float ny0 = (std::max)(y0, clipT);
        const float nx1 = (std::min)(x1, clipR);
        const float ny1 = (std::min)(y1, clipB);

        if (nx1 <= nx0 || ny1 <= ny0) {
            return false;
        }

        if (nx0 == x0 && ny0 == y0 && nx1 == x1 && ny1 == y1) {
            out = {x, y, w, h, cTL, cTR, cBL, cBR};
            return true;
        }

        const float u0 = (nx0 - x0) / w;
        const float u1 = (nx1 - x0) / w;
        const float v0 = (ny0 - y0) / h;
        const float v1 = (ny1 - y0) / h;

        const D3DCOLOR topL = LerpColorArgb(cTL, cTR, u0);
        const D3DCOLOR topR = LerpColorArgb(cTL, cTR, u1);
        const D3DCOLOR botL = LerpColorArgb(cBL, cBR, u0);
        const D3DCOLOR botR = LerpColorArgb(cBL, cBR, u1);

        out.x = nx0;
        out.y = ny0;
        out.w = nx1 - nx0;
        out.h = ny1 - ny0;
        out.cTL = LerpColorArgb(topL, botL, v0);
        out.cTR = LerpColorArgb(topR, botR, v0);
        out.cBL = LerpColorArgb(topL, botL, v1);
        out.cBR = LerpColorArgb(topR, botR, v1);
        return true;
    }

    // Draw a standalone gradient border (pCustomMgr = context manager)
    void DrawGradientBorder(void* pCustomMgr, int x, int y, int width, int height, D3DCOLOR color);

    // Update a native window border color (e.g. tooltip frame)
    void SetBorderColor(void* pWindow, D3DCOLOR color);

    // Draw a gradient border around a UI item object
    void DrawBorder(void* pUIObject, int nGrade);

    // Batched border + padlock overlay rendering (flushed per UI layer boundary)
    struct QueuedBorder {
        int x, y, w, h;
        BYTE grade;
        bool hasClip = false;
        RECT clipRect{};
    };
    struct QueuedPadlock {
        int x, y, w, h;
        bool isUnlocking;
        bool hasClip = false;
        RECT clipRect{};
    };
    void QueueBorder(int x, int y, int w, int h, BYTE byGrade, const RECT* pClipRect = nullptr);
    void QueuePadlockBadge(int x, int y, int w, int h, bool isUnlocking, const RECT* pClipRect = nullptr);
    bool HasQueuedOverlays() const { return !m_queuedBorders.empty() || !m_queuedPadlocks.empty(); }
    void FlushBorders();

    // Set & Get active grade for rendering
    void SetActiveGrade(int nGrade) { m_nActiveGrade = nGrade; }
    int GetActiveGrade() { return m_nActiveGrade; }

private:
    GradeVisuals() : m_nActiveGrade(0) {
        m_queuedBorders.reserve(512);
        m_queuedPadlocks.reserve(128);
    }
    int m_nActiveGrade;
    std::atomic<bool> m_enabled{true};
    std::atomic<GetGradeColorObserver> m_getGradeColorObserver{nullptr};
    std::vector<QueuedBorder> m_queuedBorders;
    std::vector<QueuedPadlock> m_queuedPadlocks;
};
}
