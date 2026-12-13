#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace synaptix::render
{
enum class UiSpriteSheet : std::uint8_t
{
    Common = 0,
    Login,
    Main,
    Inventory,
    Shop,
    ItemUpgrade,
    CharInfo,
    SocketState,
    System,
    Count
};

struct UiSpriteRect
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

class UiSpriteAtlas
{
public:
    void Clear() noexcept
    {
        for (auto& s : sheets_)
        {
            s.clear();
        }
        loaded_ = false;
        totalSprites_ = 0;
        sliceCount_ = 0;
    }

    void SetLoaded(bool loaded, std::uint32_t sliceCount) noexcept
    {
        loaded_ = loaded;
        sliceCount_ = sliceCount;
    }

    void SetEntry(UiSpriteSheet sheet, std::size_t actionIdx, std::size_t frameIdx, const UiSpriteRect& rect)
    {
        const std::size_t si = static_cast<std::size_t>(sheet);
        if (si >= sheets_.size())
        {
            return;
        }
        auto& actions = sheets_[si];
        if (actionIdx >= actions.size())
        {
            actions.resize(actionIdx + 1u);
        }
        auto& frames = actions[actionIdx];
        if (frameIdx >= frames.size())
        {
            frames.resize(frameIdx + 1u);
        }
        if (!frames[frameIdx].valid && rect.valid)
        {
            ++totalSprites_;
        }
        frames[frameIdx] = rect;
    }

    [[nodiscard]] const UiSpriteRect* Find(UiSpriteSheet sheet, std::size_t actionIdx,
                                           std::size_t frameIdx) const noexcept
    {
        const std::size_t si = static_cast<std::size_t>(sheet);
        if (si >= sheets_.size())
        {
            return nullptr;
        }
        const auto& actions = sheets_[si];
        if (actionIdx >= actions.size())
        {
            return nullptr;
        }
        const auto& frames = actions[actionIdx];
        if (frameIdx >= frames.size() || !frames[frameIdx].valid)
        {
            return nullptr;
        }
        return &frames[frameIdx];
    }

    [[nodiscard]] bool Loaded() const noexcept { return loaded_; }
    [[nodiscard]] std::uint32_t TotalSprites() const noexcept { return totalSprites_; }
    [[nodiscard]] std::uint32_t SliceCount() const noexcept { return sliceCount_; }

private:
    std::array<std::vector<std::vector<UiSpriteRect>>, static_cast<std::size_t>(UiSpriteSheet::Count)> sheets_{};
    bool loaded_ = false;
    std::uint32_t totalSprites_ = 0;
    std::uint32_t sliceCount_ = 0;
};
} // namespace synaptix::render
