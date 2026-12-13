#include "render/scene/AssetPreviewSceneInternal.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace synaptix::render
{
bool TriggerAniObjectEvent(std::vector<AniObjectEventState>& objects, std::int16_t eventId, std::uint32_t command,
                           bool applyToAllEventObjects) noexcept
{
    // 1:1 sub_8E22C0 (by eventId, RF_Online_415.bin.c:763812) & sub_8E2370 (all 0x2000 objects, .c:763849).
    bool triggered = false;
    for (AniObjectEventState& obj : objects)
    {
        if (applyToAllEventObjects)
        {
            if ((obj.flags & 0x2000u) == 0u)
            {
                continue;
            }
        }
        else if (obj.eventId != eventId)
        {
            continue;
        }

        obj.flags = static_cast<std::uint16_t>(obj.flags & 0xFFF0u);
        triggered = true;
        if (command == 1u)
        {
            obj.currentFrame = 0.0f;
            obj.flags = static_cast<std::uint16_t>(obj.flags | 2u);
        }
        else if (command == 3u)
        {
            const float endFrame =
                (obj.totalFrames > 0) ? (static_cast<float>(obj.totalFrames) - 0.001f) : 0.0f;
            obj.currentFrame = (std::max)(0.0f, endFrame);
            obj.flags = static_cast<std::uint16_t>(obj.flags | 4u);
        }
    }
    return triggered;
}

void StepAniObjectEvents(std::vector<AniObjectEventState>& objects, float dtSeconds) noexcept
{
    // 1:1 sub_8E2470 (RF_Online_415.bin.c:763888-763973): step at 30 fps unless paused, freeze on completion.
    const float frameStep = (std::max)(0.0f, dtSeconds) * 30.0f;
    for (AniObjectEventState& obj : objects)
    {
        if ((obj.flags & 0x2000u) == 0u)
        {
            if ((obj.flags & 0x8000u) != 0u && obj.totalFrames > 0)
            {
                obj.currentFrame = std::fmod(obj.currentFrame + frameStep, static_cast<float>(obj.totalFrames));
            }
            continue;
        }

        const std::uint16_t state = static_cast<std::uint16_t>(obj.flags & 0x000Fu);
        const float endFrame =
            (obj.totalFrames > 0) ? (static_cast<float>(obj.totalFrames) - 0.001f) : 0.0f;
        switch (state)
        {
        case 2u: // Opening forward -> state 5 (frozen at endFrame)
            if (!obj.paused)
            {
                obj.currentFrame += frameStep;
            }
            if (static_cast<float>(obj.totalFrames) <= obj.currentFrame)
            {
                obj.flags = static_cast<std::uint16_t>((obj.flags & 0xFFF0u) | 5u);
                obj.currentFrame = (std::max)(0.0f, endFrame);
            }
            break;
        case 4u: // Closing reverse -> state 0 (frozen at 0.0f)
            if (!obj.paused)
            {
                obj.currentFrame -= frameStep;
            }
            if (obj.currentFrame < 0.0f)
            {
                obj.flags = static_cast<std::uint16_t>(obj.flags & 0xFFF0u);
                obj.currentFrame = 0.0f;
            }
            break;
        case 5u:
            obj.currentFrame = (std::max)(0.0f, endFrame);
            break;
        case 0u:
        default:
            obj.currentFrame = 0.0f;
            break;
        }
    }
}

namespace
{
std::pair<int, int> ClampAxisCenterAndOrigin(int center, int gridCount) noexcept
{
    // 1:1 sub_8D4390 (RF_Online_415.bin.c:753127-753200): clamp window center to [1 .. gridCount - 1]
    if (gridCount <= 3)
    {
        return {1, 0};
    }
    int c = center;
    int origin = 0;
    if (c <= 0)
    {
        c = 1;
        origin = 0;
    }
    else if (c < gridCount - 1)
    {
        origin = c - 1;
    }
    else
    {
        c = gridCount - 1;
        origin = gridCount - 3;
    }
    return {c, origin};
}
} // namespace

void WorldBlockStreamer::Configure(int gridCountX, int gridCountY, int gridCountZ, float blockSizeX, float blockSizeY,
                                   float blockSizeZ) noexcept
{
    gridDims_ = {(std::max)(3, gridCountX), (std::max)(3, gridCountY), (std::max)(3, gridCountZ)};
    blockSize_ = {(std::max)(1.0f, blockSizeX), (std::max)(1.0f, blockSizeY), (std::max)(1.0f, blockSizeZ)};
    initialized_ = false;
    (void)UpdateCenterBlock(1, 1, 1);
}

BlockStreamTransition WorldBlockStreamer::UpdateCenterBlock(int centerX, int centerY, int centerZ)
{
    // 1:1 CLevel 3x3x3 seamless streaming window update (sub_8D5730 .c:754284 & sub_8D4390 .c:753127).
    const auto [cx, ox] = ClampAxisCenterAndOrigin(centerX, gridDims_[0]);
    const auto [cy, oy] = ClampAxisCenterAndOrigin(centerY, gridDims_[1]);
    const auto [cz, oz] = ClampAxisCenterAndOrigin(centerZ, gridDims_[2]);

    const std::array<StreamedBlockCell, 27> prevWindow = activeWindow_;
    const bool hadPrev = initialized_;

    clampedCenter_ = {cx, cy, cz};
    windowOrigin_ = {ox, oy, oz};

    std::array<StreamedBlockCell, 27> nextWindow{};
    std::size_t slot = 0u;
    for (int dz = 0; dz < 3; ++dz)
    {
        for (int dy = 0; dy < 3; ++dy)
        {
            for (int dx = 0; dx < 3; ++dx)
            {
                StreamedBlockCell cell{};
                cell.dx = dx - 1;
                cell.dy = dy - 1;
                cell.dz = dz - 1;
                cell.blockX = ox + dx;
                cell.blockY = oy + dy;
                cell.blockZ = oz + dz;
                char label[32]{};
                std::snprintf(label, sizeof(label), "%d %d %d", dz, dy, dx);
                cell.blockLabel = label;
                nextWindow[slot++] = std::move(cell);
            }
        }
    }

    BlockStreamTransition transition{};
    auto hasCoords = [](const std::array<StreamedBlockCell, 27>& w, int x, int y, int z) noexcept
    {
        for (const StreamedBlockCell& c : w)
        {
            if (c.blockX == x && c.blockY == y && c.blockZ == z)
            {
                return true;
            }
        }
        return false;
    };

    if (!hadPrev)
    {
        transition.shifted = true;
        transition.newlyEntered.assign(nextWindow.begin(), nextWindow.end());
    }
    else
    {
        for (const StreamedBlockCell& n : nextWindow)
        {
            if (!hasCoords(prevWindow, n.blockX, n.blockY, n.blockZ))
            {
                transition.newlyEntered.push_back(n);
                transition.shifted = true;
            }
        }
        for (const StreamedBlockCell& p : prevWindow)
        {
            if (!hasCoords(nextWindow, p.blockX, p.blockY, p.blockZ))
            {
                transition.exited.push_back(p);
                transition.shifted = true;
            }
        }
    }

    activeWindow_ = std::move(nextWindow);
    initialized_ = true;
    return transition;
}

BlockStreamTransition WorldBlockStreamer::UpdateForWorldPosition(const core::Vec3& worldPos)
{
    const int bx = static_cast<int>(std::floor(worldPos.x / blockSize_[0]));
    const int by = static_cast<int>(std::floor(worldPos.y / blockSize_[1]));
    const int bz = static_cast<int>(std::floor(worldPos.z / blockSize_[2]));
    return UpdateCenterBlock(bx, by, bz);
}

bool WorldBlockStreamer::ContainsBlock(int bx, int by, int bz) const noexcept
{
    if (!initialized_)
    {
        return false;
    }
    for (const StreamedBlockCell& c : activeWindow_)
    {
        if (c.blockX == bx && c.blockY == by && c.blockZ == bz)
        {
            return true;
        }
    }
    return false;
}

bool AssetPreviewScene::TriggerMapEventAnimation(std::int16_t eventId, std::uint32_t command,
                                                 bool allEventObjects) noexcept
{
    return TriggerAniObjectEvent(impl_->aniEventStates, eventId, command, allEventObjects);
}

void AssetPreviewScene::StepMapEventAnimations(float dtSeconds) noexcept
{
    StepAniObjectEvents(impl_->aniEventStates, dtSeconds);
}

float AssetPreviewScene::EventAnimationFrame(std::uint16_t objectId) const noexcept
{
    for (const AniObjectEventState& obj : impl_->aniEventStates)
    {
        if (obj.objectId == objectId)
        {
            return obj.currentFrame;
        }
    }
    return 0.0f;
}

std::uint32_t AssetPreviewScene::EventAnimationCount() const noexcept
{
    return static_cast<std::uint32_t>(impl_->aniEventStates.size());
}

void AssetPreviewScene::ConfigureWorldStreaming(int gridX, int gridY, int gridZ, float blockSizeX, float blockSizeY,
                                                float blockSizeZ) noexcept
{
    impl_->worldStreamer.Configure(gridX, gridY, gridZ, blockSizeX, blockSizeY, blockSizeZ);
}

BlockStreamTransition AssetPreviewScene::UpdateWorldBlockStreaming(const core::Vec3& worldPos)
{
    return impl_->worldStreamer.UpdateForWorldPosition(worldPos);
}

std::uint32_t AssetPreviewScene::ActiveStreamedBlockCount() const noexcept
{
    return static_cast<std::uint32_t>(impl_->worldStreamer.ActiveWindow().size());
}
} // namespace synaptix::render
