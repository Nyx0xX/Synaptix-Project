#pragma once

#include "core/Log.h"
#include "core/MathTypes.h"
#include "core/Result.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace synaptix::render
{
inline constexpr const char* kDebugLayerMissingText = "D3D11 SDK debug layers are not installed";
inline constexpr std::size_t kMaxDynamicPointLights = 8;

struct DynamicPointLight
{
    core::Vec3 pos{};
    float radius = 80.0f;
    core::Vec3 color{1.0f, 0.85f, 0.6f};
    float intensity = 1.0f;
};

struct PointLightCBConstants
{
    float lightCountAndPad[4]{0.0f, 0.0f, 0.0f, 0.0f};               // x = float(lightCount)
    float posRadius[kMaxDynamicPointLights][4]{};                    // xyz = pos, w = 1.0f / (radius * radius)
    float colorIntensity[kMaxDynamicPointLights][4]{};               // rgb = color * intensity, w = safeRadius
};
static_assert(sizeof(PointLightCBConstants) == 272);

[[nodiscard]] inline PointLightCBConstants BuildPointLightCBConstants(std::span<const DynamicPointLight> lights) noexcept
{
    PointLightCBConstants out{};
    const std::size_t count = (std::min)(lights.size(), kMaxDynamicPointLights);
    out.lightCountAndPad[0] = static_cast<float>(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        const DynamicPointLight& dl = lights[i];
        const float safeRadius = (std::max)(1.0f, dl.radius);
        const float safeIntensity = (std::max)(0.0f, dl.intensity);
        out.posRadius[i][0] = dl.pos.x;
        out.posRadius[i][1] = dl.pos.y;
        out.posRadius[i][2] = dl.pos.z;
        out.posRadius[i][3] = 1.0f / (safeRadius * safeRadius);
        out.colorIntensity[i][0] = dl.color.x * safeIntensity;
        out.colorIntensity[i][1] = dl.color.y * safeIntensity;
        out.colorIntensity[i][2] = dl.color.z * safeIntensity;
        out.colorIntensity[i][3] = safeRadius;
    }
    return out;
}

[[nodiscard]] inline bool AabbInFrustum(const core::Frustum& frustum, const core::Vec3& mn,
                                        const core::Vec3& mx) noexcept
{
    for (const core::Plane& plane : frustum.planes)
    {
        const float px = (plane.nx >= 0.0f) ? mx.x : mn.x;
        const float py = (plane.ny >= 0.0f) ? mx.y : mn.y;
        const float pz = (plane.nz >= 0.0f) ? mx.z : mn.z;
        if (plane.nx * px + plane.ny * py + plane.nz * pz + plane.d < 0.0f)
        {
            return false;
        }
    }
    return true;
}

enum class WeatherKind : std::uint32_t
{
    Clear = 0,
    Overcast = 1,
    Rain = 2,
    Storm = 3,
    Snow = 4,
};

struct EnvironmentLightingState
{
    bool enabled = false;
    float dayPhase = 0.5f;         // Normalized [0, 1): 0.0=midnight, 0.25=06:00, 0.5=noon, 0.75=18:00 (sub_899BD0)
    float weatherIntensity = 0.0f; // Scalar [0, 1] matching *weather/*haze (sub_8F2930)
    WeatherKind weather = WeatherKind::Clear;
    bool inInterior = false;       // True inside kMapHelperInterior helper volume (flags & 4)
};

struct EnvironmentTintResult
{
    core::Vec3 sunDir{-0.45f, -0.55f, 0.70f};
    core::Vec3 sunTint{1.0f, 1.0f, 1.0f};
    core::Vec3 ambientTint{1.0f, 1.0f, 1.0f};
    core::Vec3 skyTint{1.0f, 1.0f, 1.0f};
    core::Vec3 fogTint{1.0f, 1.0f, 1.0f};
    float sunIntensity = 1.0f;
    float weatherBlend = 0.0f;
};

// Evaluates 1:1 native RF Online day/night solar phase & weather sky/sun/fog modulation (sub_899BD0 / sub_89A4B0).
[[nodiscard]] inline EnvironmentTintResult ComputeEnvironmentTint(const EnvironmentLightingState& state) noexcept
{
    EnvironmentTintResult out{};
    if (!state.enabled)
    {
        return out;
    }

    constexpr float kPi = 3.14159265f;
    const float phase = state.dayPhase - std::floor(state.dayPhase);

    // Native day window [0.25, 0.791667] (~06:00..19:00); dawn transition 0.2083..0.375, dusk 0.7083..0.8542.
    float dayWeight = 0.0f;
    float twilightWeight = 0.0f;
    if (phase >= 0.375f && phase <= 0.7083333f)
    {
        dayWeight = 1.0f;
    }
    else if (phase > 0.2083333f && phase < 0.375f)
    {
        const float t = (phase - 0.2083333f) / (0.375f - 0.2083333f);
        if (t < 0.5f)
        {
            twilightWeight = t * 2.0f;
        }
        else
        {
            dayWeight = (t - 0.5f) * 2.0f;
            twilightWeight = 1.0f - dayWeight;
        }
    }
    else if (phase > 0.7083333f && phase < 0.8541667f)
    {
        const float t = (phase - 0.7083333f) / (0.8541667f - 0.7083333f);
        if (t < 0.5f)
        {
            twilightWeight = t * 2.0f;
            dayWeight = 1.0f - twilightWeight;
        }
        else
        {
            twilightWeight = (1.0f - t) * 2.0f;
        }
    }
    const float nightWeight = (std::max)(0.0f, 1.0f - dayWeight - twilightWeight);

    const auto mixColor = [&](const core::Vec3& dayC, const core::Vec3& twiC, const core::Vec3& nightC) noexcept -> core::Vec3
    {
        return {
            dayC.x * dayWeight + twiC.x * twilightWeight + nightC.x * nightWeight,
            dayC.y * dayWeight + twiC.y * twilightWeight + nightC.y * nightWeight,
            dayC.z * dayWeight + twiC.z * twilightWeight + nightC.z * nightWeight,
        };
    };

    out.sunTint = mixColor({1.02f, 0.99f, 0.95f}, {1.12f, 0.74f, 0.52f}, {0.42f, 0.52f, 0.76f});
    out.ambientTint = mixColor({1.00f, 1.00f, 1.02f}, {0.82f, 0.68f, 0.66f}, {0.42f, 0.48f, 0.68f});
    out.skyTint = mixColor({1.00f, 1.00f, 1.00f}, {1.08f, 0.72f, 0.56f}, {0.30f, 0.36f, 0.58f});
    out.fogTint = mixColor({1.00f, 1.00f, 1.00f}, {0.96f, 0.72f, 0.60f}, {0.38f, 0.44f, 0.62f});
    out.sunIntensity = dayWeight * 1.0f + twilightWeight * 0.78f + nightWeight * 0.44f;

    if (phase >= 0.25f && phase <= 0.7916667f)
    {
        const float sunArc = (phase - 0.25f) / 0.5416667f;
        const float rawX = -0.65f * std::cos(sunArc * kPi);
        const float rawY = -(0.22f + 0.72f * std::sin(sunArc * kPi));
        const float rawZ = 0.55f;
        const float invLen = 1.0f / (std::max)(1e-4f, std::sqrt(rawX * rawX + rawY * rawY + rawZ * rawZ));
        out.sunDir = {rawX * invLen, rawY * invLen, rawZ * invLen};
    }
    else
    {
        const float invLen = 1.0f / std::sqrt(0.35f * 0.35f + 0.75f * 0.75f + 0.56f * 0.56f);
        out.sunDir = {-0.35f * invLen, -0.75f * invLen, 0.56f * invLen};
    }

    float baseWeather = 0.0f;
    switch (state.weather)
    {
    case WeatherKind::Overcast:
        baseWeather = 0.50f;
        break;
    case WeatherKind::Snow:
        baseWeather = 0.65f;
        break;
    case WeatherKind::Rain:
        baseWeather = 0.75f;
        break;
    case WeatherKind::Storm:
        baseWeather = 0.95f;
        break;
    default:
        break;
    }
    const float wAmt = (std::max)(std::clamp(state.weatherIntensity, 0.0f, 1.0f), baseWeather);
    out.weatherBlend = wAmt;
    if (wAmt > 1e-3f)
    {
        const core::Vec3 wSky = (state.weather == WeatherKind::Snow) ? core::Vec3{0.84f, 0.88f, 0.96f}
                                                                    : core::Vec3{0.58f, 0.63f, 0.70f};
        const core::Vec3 wSun = (state.weather == WeatherKind::Snow) ? core::Vec3{0.86f, 0.90f, 0.96f}
                                                                    : core::Vec3{0.72f, 0.76f, 0.82f};
        const auto lerp3 = [wAmt](const core::Vec3& a, const core::Vec3& b, float k) noexcept -> core::Vec3
        {
            const float f = wAmt * k;
            return {a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f, a.z + (b.z - a.z) * f};
        };
        out.skyTint = lerp3(out.skyTint, wSky, 0.65f);
        out.sunTint = lerp3(out.sunTint, wSun, 0.55f);
        out.ambientTint = lerp3(out.ambientTint, wSky, 0.45f);
        out.fogTint = lerp3(out.fogTint, wSky, 0.50f);
        out.sunIntensity *= (1.0f - 0.40f * wAmt);
    }

    if (state.inInterior)
    {
        const auto soften = [](const core::Vec3& c, float k) noexcept -> core::Vec3
        {
            return {c.x + (0.85f - c.x) * k, c.y + (0.85f - c.y) * k, c.z + (0.88f - c.z) * k};
        };
        out.sunTint = soften(out.sunTint, 0.65f);
        out.ambientTint = soften(out.ambientTint, 0.65f);
        out.skyTint = soften(out.skyTint, 0.50f);
        out.sunIntensity = out.sunIntensity + (0.75f - out.sunIntensity) * 0.55f;
    }

    return out;
}

struct RenderDeviceDesc
{
    void* nativeWindow = nullptr;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    bool enableDebugLayer = false;
    bool useWarp = false;
    bool allowTearing = true;
    std::string preferredAdapter;
};

struct DebugMessageCounts
{
    std::uint32_t corruption = 0;
    std::uint32_t error = 0;
    std::uint32_t warning = 0;
    std::uint32_t info = 0;
    std::uint32_t message = 0;
};

struct AdapterInfo
{
    std::string description;
    std::uint64_t dedicatedVideoMemory = 0;
    unsigned featureLevel = 0;
    bool software = false;
};

class RenderDevice;

class IDeviceResource
{
public:
    virtual ~IDeviceResource() = default;
    virtual void OnDeviceLost() noexcept = 0;
    [[nodiscard]] virtual bool OnDeviceRestored(RenderDevice& device) = 0;
};

// Shared between a RenderDevice and its resources so that a device destroyed first leaves no dangling pointer:
// the device notifies every still-registered resource and detaches, after which Unregister is a no-op.
// Main-thread only.
class DeviceResourceRegistry
{
public:
    void Register(IDeviceResource* resource)
    {
        if (attached_ && resource != nullptr && std::find(resources_.begin(), resources_.end(), resource) == resources_.end())
        {
            resources_.push_back(resource);
        }
    }

    void Unregister(IDeviceResource* resource) noexcept { std::erase(resources_, resource); }

    void NotifyLost() noexcept
    {
        for (IDeviceResource* resource : resources_)
        {
            resource->OnDeviceLost();
        }
    }

    [[nodiscard]] std::vector<IDeviceResource*> Snapshot() const { return resources_; }

    void Detach() noexcept
    {
        attached_ = false;
        resources_.clear();
    }

    [[nodiscard]] bool IsAttached() const noexcept { return attached_; }

private:
    std::vector<IDeviceResource*> resources_;
    bool attached_ = true;
};

struct RenderDeviceNative;

// Main-thread only. Owns the D3D11 device, immediate context, swap chain and back-buffer view.
class RenderDevice
{
public:
    enum class PresentResult
    {
        Ok,
        Occluded,
        DeviceLost
    };

    [[nodiscard]] static core::Result<std::unique_ptr<RenderDevice>> Create(const RenderDeviceDesc& desc,
                                                                            core::Log& log);
    [[nodiscard]] static std::vector<AdapterInfo> EnumerateAdapters();
    ~RenderDevice();
    RenderDevice(const RenderDevice&) = delete;
    RenderDevice& operator=(const RenderDevice&) = delete;

    [[nodiscard]] const AdapterInfo& Adapter() const noexcept;
    [[nodiscard]] std::uint32_t BackBufferWidth() const noexcept;
    [[nodiscard]] std::uint32_t BackBufferHeight() const noexcept;
    [[nodiscard]] bool TearingSupported() const noexcept;
    [[nodiscard]] std::uint32_t DeviceEpoch() const noexcept;
    [[nodiscard]] bool IsDeviceLost() const noexcept;
    void SimulateDeviceLost() noexcept;

    [[nodiscard]] core::Result<void> Resize(std::uint32_t width, std::uint32_t height);
    [[nodiscard]] core::Result<void> Recreate();
    void RegisterResource(IDeviceResource* resource);
    void UnregisterResource(IDeviceResource* resource) noexcept;
    [[nodiscard]] std::shared_ptr<DeviceResourceRegistry> Registry() const noexcept;

    void BeginFrame(const float clearColor[4]);
    [[nodiscard]] PresentResult Present(bool vsync);
    [[nodiscard]] DebugMessageCounts DrainDebugMessages();
    [[nodiscard]] const std::vector<std::string>& DebugMessageTexts() const noexcept;
    [[nodiscard]] core::Result<std::vector<std::uint8_t>> CaptureBackBufferRgba(std::uint32_t& outWidth,
                                                                                std::uint32_t& outHeight);

    [[nodiscard]] RenderDeviceNative& Native() noexcept { return *native_; }

private:
    RenderDevice();

    [[nodiscard]] core::Result<void> Build();
    void ReleaseGraphicsObjects() noexcept;
    void NotifyResourcesLost() noexcept;
    void MarkLost(long result, const char* where);

    std::unique_ptr<RenderDeviceNative> native_;
};

[[nodiscard]] std::uint32_t ReportLiveGraphicsObjects(core::Log& log);
} // namespace synaptix::render
