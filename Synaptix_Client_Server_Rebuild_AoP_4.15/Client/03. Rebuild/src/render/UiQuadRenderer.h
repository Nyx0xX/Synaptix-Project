#pragma once

#include "core/Result.h"
#include "render/RenderDevice.h"
#include "render/UiSpriteAtlas.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string_view>

namespace synaptix::render
{
inline constexpr std::uint32_t kMaxUiQuadInstances = 16384;

enum class UiSkinPart : std::uint8_t
{
    WindowFrame = 0,
    WindowHeader,
    ButtonNormal,
    ButtonHover,
    ButtonPressed,
    SlotFrame,
    HudBarFrame,
    HpFill,
    FpFill,
    SpFill,
    DpFill,
    LoginPanel,
    MinimapFrame,
    Count
};

struct UiSkinRect
{
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 1.0f;
    float v1 = 1.0f;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t slice = 0;
    bool valid = false;
};

struct UiSkinAtlasInfo
{
    bool loaded = false;
    std::uint32_t partCount = 0;
    std::array<UiSkinRect, static_cast<std::size_t>(UiSkinPart::Count)> parts{};
};

struct UiQuadInstance
{
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 1.0f;
    float v1 = 1.0f;
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
    std::uint32_t textured = 0; // 0 = solid, 1 = SDF font, 2 = .SPR icon, 3 = radar .SPR, 4 = UI .SPR atlas (Texture2DArray), 5 = loading DDS, 6 = boot loading.spr, 7 = titlelogo, 8 = intro ccrlogo, 9 = maploading.spr
    std::uint32_t texSlice = 0;
    std::uint32_t pad1 = 0;
    std::uint32_t pad2 = 0;
};
static_assert(sizeof(UiQuadInstance) == 64);

struct FontGlyphMetric
{
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 1.0f;
    float v1 = 1.0f;
    float widthRatio = 0.6f;
    float advanceRatio = 0.55f;
};

[[nodiscard]] const std::array<FontGlyphMetric, 96>& GetFontGlyphMetrics() noexcept; // ASCII 32..127

struct UiRenderStats
{
    std::uint32_t quadsDrawn = 0;
    std::uint32_t drawCalls = 0;
};

// Single-pass instanced 2D UI & nameplate renderer with embedded bitmap font atlas.
class UiQuadRenderer
{
public:
    UiQuadRenderer();
    ~UiQuadRenderer();

    UiQuadRenderer(const UiQuadRenderer&) = delete;
    UiQuadRenderer& operator=(const UiQuadRenderer&) = delete;

    [[nodiscard]] core::Result<void> Initialize(RenderDevice& device);
    [[nodiscard]] bool LoadIconAtlasFromSpr(const std::filesystem::path& sprPath);
    [[nodiscard]] bool HasIconAtlas() const noexcept;
    [[nodiscard]] std::uint32_t LoadedIconCount() const noexcept;
    [[nodiscard]] std::uint32_t IconGridCols() const noexcept;
    [[nodiscard]] std::uint32_t IconGridRows() const noexcept;
    [[nodiscard]] bool LoadMinimapRadarFromSpr(const std::filesystem::path& sprPath);
    [[nodiscard]] bool LoadMinimapRadarForMap(const std::filesystem::path& assetRoot,
                                              std::string_view minimapSpriteName);
    [[nodiscard]] bool HasMinimapRadar() const noexcept;
    [[nodiscard]] bool LoadUiSkinFromInstall(const std::filesystem::path& assetRoot);
    [[nodiscard]] bool HasUiSkin() const noexcept;
    [[nodiscard]] std::uint32_t LoadedSkinPartCount() const noexcept;
    [[nodiscard]] const UiSkinAtlasInfo& SkinAtlas() const noexcept;
    [[nodiscard]] const UiSpriteAtlas& SpriteAtlas() const noexcept;
    [[nodiscard]] bool LoadLoadingBackdropFromDds(const std::filesystem::path& ddsPath);
    [[nodiscard]] bool HasLoadingBackdrop() const noexcept;
    [[nodiscard]] bool LoadBootLoadingFromSpr(const std::filesystem::path& sprPath);
    [[nodiscard]] bool HasBootLoading() const noexcept;
    [[nodiscard]] bool LoadTitleLogoFromFile(const std::filesystem::path& assetRoot);
    [[nodiscard]] bool HasTitleLogo() const noexcept;
    [[nodiscard]] bool LoadIntroLogoFromDds(const std::filesystem::path& ddsPath);
    [[nodiscard]] bool HasIntroLogo() const noexcept;
    [[nodiscard]] bool LoadMapLoadingFrameFromSpr(const std::filesystem::path& sprPath);
    [[nodiscard]] bool HasMapLoadingFrame() const noexcept;

    [[nodiscard]] core::Result<UiRenderStats> Draw(RenderDevice& device, std::uint32_t viewportWidth,
                                                   std::uint32_t viewportHeight,
                                                   std::span<const UiQuadInstance> quads);

    void Shutdown() noexcept;
    [[nodiscard]] bool IsInitialized() const noexcept { return initialized_; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    bool initialized_ = false;
};
} // namespace synaptix::render
