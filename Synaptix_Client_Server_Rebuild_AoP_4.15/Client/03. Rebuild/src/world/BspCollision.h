#pragma once

#include "assets/MapFiles.h"
#include "core/MathTypes.h"
#include "core/Result.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace synaptix::world
{
// Native R3Engine collision & movement constants (R3Engine collision.cpp, cpathfinder.cpp, level.cpp):
inline constexpr float kCollisionEpsilon = 0.01f;        // _ON_EPSILON
inline constexpr float kNoFloorSentinel = 65535.0f;      // GetFirstYpos no-hit return
inline constexpr float kBspRayTopY = 30000.0f;
inline constexpr float kBspRayBottomY = -30000.0f;
inline constexpr float kEyePointOffsetY = 16.0f;         // _EYE_POINT in cpathfinder.cpp
inline constexpr float kWallPushbackDist = 1.0f;         // _ADD_PLANE_DIST
inline constexpr float kAbleHeight = 23.0f;              // _ABLE_HEIGHT
inline constexpr float kMaxSlopeRate = 1.73f;            // Y_ABLE_RATE (tan 60 deg)
inline constexpr float kStepCheckMinDist = 25.0f;        // _CHECK_MIN_DIST
inline constexpr float kMaxPathProbeDist = 200.0f;       // sub_8DE7F0 200.0u walk-around cap
inline constexpr std::uint32_t kMaxPathSearchDepth = 10; // sub_8DE080 / sub_900310 depth < 10
inline constexpr std::size_t kMaxPathWaypoints = 8;      // sub_8DE7F0 <= 8 intermediate corners

struct CollisionFace
{
    core::Vec3 normal{};
    float d = 0.0f; // Plane: dot(normal, p) - d = 0
    std::uint32_t vertexStart = 0;
    std::uint16_t vertexCount = 0;
    bool noCollision = false;
};

struct CollisionWall
{
    std::uint32_t attr = 0;
    core::Vec3 start{};
    core::Vec3 end{};
    float height = 0.0f;
    core::Vec3 normal{};
    float d = 0.0f;
    std::uint16_t front = 0;
    std::uint16_t back = 0;
};

// CPU BSP + EBP collision world mirroring R3Engine CBsp / CPathFinder / CLevel math.
class BspCollision
{
public:
    BspCollision() = default;

    // Builds collision structures from parsed `.bsp`, optional `.ebp` wall lines, and optional `.r3m` flags.
    [[nodiscard]] core::Result<void> Build(const assets::BspFile& bsp, const assets::EbpFile* ebp = nullptr,
                                           const assets::R3mFile* r3m = nullptr);

    // Builds directly from synthetic faces/walls (for deterministic unit tests without needing disk files).
    void BuildSynthetic(std::vector<core::Vec3> vertices, std::vector<std::uint32_t> vertexIds,
                        std::vector<CollisionFace> faces, std::vector<assets::BspNode> nodes,
                        std::vector<assets::BspLeaf> leaves, std::vector<std::uint32_t> faceIds,
                        std::vector<CollisionWall> walls = {}, std::vector<std::uint16_t> wallIds = {},
                        std::vector<assets::EbpLeafSpan> wallLeaves = {});

    // Collects leaf indices intersected by segment [from, tar] walking BSP tree from root node 1.
    void CollectLeavesAlongSegment(const core::Vec3& from, const core::Vec3& tar,
                                   std::vector<std::uint16_t>& outLeaves) const;

    // Exact R3Engine CBsp::GetFirstYpos: vertical ray at (pos.x, 30000 -> -30000, pos.z).
    // Returns highest (highestFloor=true) or lowest floor Y, or kNoFloorSentinel (65535.0f) when none hits.
    [[nodiscard]] float GetFirstYpos(const core::Vec3& pos, bool highestFloor = true) const;

    // Exact R3Engine CLevel::GetNextYpos walk: marches [from -> target] in chunks <= kStepCheckMinDist enforcing
    // slope / _ABLE_HEIGHT constraints. Returns false if blocked by step drop/cliff or wall.
    [[nodiscard]] bool TryStepFloorY(const core::Vec3& from, const core::Vec3& target, float& outY) const;

    // Exact R3Engine CBsp::CanYouGoThere / GetPathCrossPoint check against EBP wall lines (_EYE_POINT = +16 Y).
    // Returns true if clear; returns false and fills `outPushback` when a collision wall blocks the segment.
    [[nodiscard]] bool CanGoThere(const core::Vec3& from, const core::Vec3& target, core::Vec3& outPushback) const;

    // Moves horizontally from `from` toward `target` using wall-tangent slide + floor height step validation.
    [[nodiscard]] core::Vec3 SlideMove(const core::Vec3& from, const core::Vec3& target) const;

    // Multi-waypoint .ebp wall pathfinder + string-pulling shortcut simplification
    // (R3Engine sub_8DE7F0, sub_8DE080, sub_900A10, sub_900310, sub_900800, sub_8FF4A0).
    [[nodiscard]] bool FindPath(const core::Vec3& from, const core::Vec3& target,
                                std::vector<core::Vec3>& outWaypoints, float maxProbeDist = kMaxPathProbeDist,
                                std::uint32_t maxDepth = kMaxPathSearchDepth) const;
    void SmoothPathWaypoints(std::vector<core::Vec3>& waypoints) const;

    [[nodiscard]] std::size_t FaceCount() const noexcept { return faces_.size(); }
    [[nodiscard]] std::size_t WallCount() const noexcept { return walls_.size(); }
    [[nodiscard]] std::size_t LeafCount() const noexcept { return leaves_.size(); }

private:
    [[nodiscard]] bool PointInFace(const CollisionFace& face, const core::Vec3& p) const noexcept;
    [[nodiscard]] bool SegmentCrossesWall(const CollisionWall& wall, const core::Vec3& from, const core::Vec3& at,
                                          float& outT, core::Vec3& outHit) const noexcept;
    [[nodiscard]] float GetYposInLeaves(const core::Vec3& pos, float minAllowedY, float maxAllowedY,
                                        bool highestFloor) const;

    std::vector<core::Vec3> planes_;
    std::vector<assets::BspNode> nodes_;
    std::vector<assets::BspLeaf> leaves_;
    std::vector<std::uint32_t> faceIds_;
    std::vector<core::Vec3> vertices_;
    std::vector<std::uint32_t> vertexIds_;
    std::vector<CollisionFace> faces_;

    std::vector<CollisionWall> walls_;
    std::vector<std::uint16_t> wallIds_;
    std::vector<assets::EbpLeafSpan> wallLeaves_;
};
} // namespace synaptix::world
