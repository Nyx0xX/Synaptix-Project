#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace NativeFix {

struct DisplayScaleMetrics {
  uint32_t width = 1920;
  uint32_t height = 1080;
  float uiScale = 1.0f;
  float fontScale = 1.0f;
};

inline DisplayScaleMetrics ComputeDisplayScale(uint32_t backbufW, uint32_t backbufH) {
  DisplayScaleMetrics m{};
  m.width = backbufW;
  m.height = backbufH;
  if (backbufH == 0) {
    m.uiScale = 1.0f;
    m.fontScale = 1.0f;
    return m;
  }
  // Baseline 1920x1080 = 1.0x; scales to 1.333x @ 1440p and 2.0x @ 4K (clamped to [1.0, 2.0]).
  const float rawScale = static_cast<float>(backbufH) / 1080.0f;
  const float clamped = (std::max)(1.0f, (std::min)(rawScale, 2.0f));
  m.uiScale = clamped;
  m.fontScale = clamped;
  return m;
}

// 6-plane frustum test against RF Online's 0x02913CEC float[6][4] planes.
// Verified in sub_8AB000 / sub_91D300: planes are outward-facing (dot(n, p) + d > radius => outside).
inline bool IsSphereInFrustum(const float planes[6][4], float x, float y, float z, float radius) {
  if (!planes)
    return true;
  for (int i = 0; i < 6; ++i) {
    const float d = planes[i][0] * x + planes[i][1] * y + planes[i][2] * z + planes[i][3];
    if (d > radius)
      return false;
  }
  return true;
}

enum class WarVisualTier : uint8_t {
  Ultra = 0,
  Balanced = 1,
  MassWar = 2
};

// Frame-time PID controller + EMA tier governor replacing static actor-count kill switches.
// Nearby actors (< 35m visibility, <= 25m full detail) are ALWAYS Priority 0 (zero pop-in).
class WarFrameGovernor {
public:
  static constexpr float kTargetFrameMs = 13.5f;
  // RF Online world coordinate scale: 1 meter = 10.0 world units.
  static constexpr float kNearVisibilityDistSq = 350.0f * 350.0f; // 35m
  static constexpr float kNearDetailDistSq = 250.0f * 250.0f;     // 25m
  static constexpr float kFarCutoffDistSq = 750.0f * 750.0f;      // 75m

  void Reset() {
    m_emaMs = 8.0f;
    m_integralErr = 0.0f;
    m_prevErr = 0.0f;
    m_pidBudgetScale = 1.0f;
    m_tier = WarVisualTier::Ultra;
  }

  void OnFrameEnd(float frameMs) {
    if (!std::isfinite(frameMs) || frameMs < 0.0f)
      return;
    const float clampedMs = (std::min)(frameMs, 250.0f);
    m_emaMs = (m_emaMs * 0.85f) + (clampedMs * 0.15f);

    // Discrete PID over smoothed frame delta relative to kTargetFrameMs
    const float err = clampedMs - kTargetFrameMs;
    m_integralErr = (std::max)(-20.0f, (std::min)(40.0f, m_integralErr + err * 0.12f));
    const float deriv = err - m_prevErr;
    m_prevErr = err;

    const float pressure = err * 0.035f + m_integralErr * 0.015f + deriv * 0.01f;
    m_pidBudgetScale = (std::max)(0.25f, (std::min)(1.0f, 1.0f - pressure * 0.25f));

    if (m_emaMs > 22.0f) {
      m_tier = WarVisualTier::MassWar;
    } else if (m_emaMs > 14.0f) {
      m_tier = WarVisualTier::Balanced;
    } else if (m_emaMs < 11.0f) {
      m_tier = WarVisualTier::Ultra;
    }
  }

  bool ShouldRenderActorAtDistance(bool isPriority, bool inFrustum, bool hasDist,
                                   float distSq, uint32_t renderedSoFar,
                                   uint32_t lastFrameActors) const {
    if (isPriority)
      return true;
    if (!inFrustum)
      return false;
    // Hard guarantee: 100% of in-frustum actors within 35m render on Frame 0.
    if (hasDist && distSq <= kNearVisibilityDistSq)
      return true;
    if (lastFrameActors <= 40u && m_tier == WarVisualTier::Ultra)
      return true;

    const uint32_t cap = static_cast<uint32_t>(64.0f + 192.0f * m_pidBudgetScale);
    if (renderedSoFar >= cap)
      return false;
    if (m_tier == WarVisualTier::MassWar && hasDist && distSq > kFarCutoffDistSq)
      return false;
    return true;
  }

  bool ShouldRenderPlayerFullDetail(float distSq) const {
    if (distSq <= kNearDetailDistSq)
      return true;
    return m_tier != WarVisualTier::MassWar;
  }

  bool ShouldSpawnSkillParticle(float distSq, bool isSelfOrTarget) const {
    if (isSelfOrTarget)
      return true;
    if (m_tier == WarVisualTier::Ultra)
      return true;
    if (m_tier == WarVisualTier::Balanced)
      return distSq <= (35.0f * 35.0f);
    return distSq <= kNearDetailDistSq;
  }

  // PID-driven dynamic budget replacements for static >60 / >75 / >80 kill switches
  int AdjustShadowDetail(int requestedDetail) const {
    if (requestedDetail == 0)
      return 0;
    if (m_tier == WarVisualTier::Ultra && m_pidBudgetScale >= 0.70f)
      return requestedDetail;
    if (m_tier == WarVisualTier::MassWar && m_pidBudgetScale < 0.35f)
      return 0;
    return 1; // Keep local / near-range shadows active whenever PID headroom exists
  }

  int AdjustDynamicLightCount(int nativeCount) const {
    if (nativeCount <= 1)
      return nativeCount;
    if (m_tier == WarVisualTier::Ultra)
      return nativeCount;
    if (m_tier == WarVisualTier::Balanced)
      return (std::min)(nativeCount, 3);
    return (m_pidBudgetScale >= 0.45f) ? (std::min)(nativeCount, 2) : 1;
  }

  uint32_t MaxAzirangRefractions() const {
    if (m_tier == WarVisualTier::Ultra)
      return 12u;
    if (m_tier == WarVisualTier::Balanced)
      return 4u;
    return (m_pidBudgetScale >= 0.40f) ? 2u : 0u;
  }

  float RecommendedSceneRenderScale(bool crowdActive) const {
    if (!crowdActive && m_tier == WarVisualTier::Ultra)
      return 1.0f;
    if (m_tier == WarVisualTier::MassWar && m_pidBudgetScale < 0.50f)
      return 0.75f;
    if (crowdActive && m_tier != WarVisualTier::Ultra)
      return 0.85f;
    return 1.0f;
  }

  WarVisualTier Tier() const { return m_tier; }
  float EmaMs() const { return m_emaMs; }
  float PidBudgetScale() const { return m_pidBudgetScale; }

private:
  float m_emaMs = 8.0f;
  float m_integralErr = 0.0f;
  float m_prevErr = 0.0f;
  float m_pidBudgetScale = 1.0f;
  WarVisualTier m_tier = WarVisualTier::Ultra;
};

} // namespace NativeFix
