#include "world/BspCollision.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace synaptix::world
{
namespace
{
core::Vec3 Sub(const core::Vec3& a, const core::Vec3& b) noexcept
{
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

core::Vec3 Add(const core::Vec3& a, const core::Vec3& b) noexcept
{
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

core::Vec3 Scale(const core::Vec3& a, float s) noexcept
{
    return {a.x * s, a.y * s, a.z * s};
}

float Dot(const core::Vec3& a, const core::Vec3& b) noexcept
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

core::Vec3 Cross(const core::Vec3& a, const core::Vec3& b) noexcept
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

core::Vec3 NormalizeSafe(const core::Vec3& v) noexcept
{
    const float len = std::sqrt(Dot(v, v));
    if (len <= 1e-6f)
    {
        return {0.0f, 1.0f, 0.0f};
    }
    const float inv = 1.0f / len;
    return {v.x * inv, v.y * inv, v.z * inv};
}

// Exact R3Engine collision.cpp:19-47 CheckEdge / CheckEdgeEpsilon
bool CheckEdge(const core::Vec3& a, const core::Vec3& b, const core::Vec3& p, const core::Vec3& faceNormal,
               float epsilon) noexcept
{
    const core::Vec3 edge = Sub(a, b);
    const core::Vec3 edgeNormal = Cross(faceNormal, edge);
    const float dp = Dot(edgeNormal, Sub(p, b));
    return dp <= epsilon;
}

// Exact R3Engine collision.cpp:69-84 GetPlaneCrossPoint (directed ray option)
bool IntersectSegmentPlane(const core::Vec3& a, const core::Vec3& b, const core::Vec3& normal, float d,
                           core::Vec3& outHit, float& outT) noexcept
{
    const float front = Dot(normal, a) - d;
    const float back = Dot(normal, b) - d;
    if ((front < 0.0f && back > 0.0f) || (front >= 0.0f && back >= 0.0f) || (front < 0.0f && back < 0.0f))
    {
        return false;
    }
    const float denom = front - back;
    if (std::abs(denom) <= 1e-8f)
    {
        return false;
    }
    const float t = front / denom;
    outT = t;
    outHit = {a.x + t * (b.x - a.x), a.y + t * (b.y - a.y), a.z + t * (b.z - a.z)};
    return true;
}

core::Mat4 MatIdentity() noexcept
{
    return core::Mat4{{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
}

core::Mat4 QuatToMat(const std::array<float, 4>& q) noexcept
{
    const float x = q[0];
    const float y = q[1];
    const float z = q[2];
    const float w = q[3];
    core::Mat4 m = MatIdentity();
    m.m[0] = 1.0f - 2.0f * (y * y + z * z);
    m.m[1] = 2.0f * (x * y + w * z);
    m.m[2] = 2.0f * (x * z - w * y);
    m.m[4] = 2.0f * (x * y - w * z);
    m.m[5] = 1.0f - 2.0f * (x * x + z * z);
    m.m[6] = 2.0f * (y * z + w * x);
    m.m[8] = 2.0f * (x * z + w * y);
    m.m[9] = 2.0f * (y * z - w * x);
    m.m[10] = 1.0f - 2.0f * (x * x + y * y);
    return m;
}

core::Mat4 BuildObjectMatrix(const std::vector<assets::BspAniObject>& objects, std::size_t idx,
                             std::vector<core::Mat4>& cache, std::vector<bool>& done)
{
    if (idx >= objects.size())
    {
        return MatIdentity();
    }
    if (done[idx])
    {
        return cache[idx];
    }
    const assets::BspAniObject& obj = objects[idx];
    core::Mat4 local = QuatToMat(obj.quat);
    for (int r = 0; r < 3; ++r)
    {
        local.m[r * 4 + 0] *= obj.scale[0];
        local.m[r * 4 + 1] *= obj.scale[1];
        local.m[r * 4 + 2] *= obj.scale[2];
    }
    local.m[12] = obj.pos[0];
    local.m[13] = obj.pos[1];
    local.m[14] = obj.pos[2];

    core::Mat4 world = local;
    if (obj.parent > 0 && obj.parent <= objects.size() && static_cast<std::size_t>(obj.parent - 1) != idx)
    {
        world = core::Multiply(local, BuildObjectMatrix(objects, obj.parent - 1, cache, done));
    }
    cache[idx] = world;
    done[idx] = true;
    return world;
}

core::Mat4 SwapMaxCols1And2(core::Mat4 m) noexcept
{
    for (int r = 0; r < 4; ++r)
    {
        std::swap(m.m[r * 4 + 1], m.m[r * 4 + 2]);
    }
    return m;
}

core::Vec3 TransformPt(const core::Vec3& p, const core::Mat4& m) noexcept
{
    return {
        p.x * m.m[0] + p.y * m.m[4] + p.z * m.m[8] + m.m[12],
        p.x * m.m[1] + p.y * m.m[5] + p.z * m.m[9] + m.m[13],
        p.x * m.m[2] + p.y * m.m[6] + p.z * m.m[10] + m.m[14],
    };
}
} // namespace

core::Result<void> BspCollision::Build(const assets::BspFile& bsp, const assets::EbpFile* ebp,
                                       const assets::R3mFile* r3m)
{
    planes_ = bsp.planes;
    nodes_ = bsp.nodes;
    leaves_ = bsp.leaves;
    faceIds_ = bsp.faceIds;

    std::vector<core::Mat4> objMats(bsp.objects.size(), MatIdentity());
    std::vector<bool> objDone(bsp.objects.size(), false);
    for (std::size_t i = 0; i < bsp.objects.size(); ++i)
    {
        objMats[i] = SwapMaxCols1And2(BuildObjectMatrix(bsp.objects, i, objMats, objDone));
    }

    vertices_.clear();
    vertexIds_.clear();
    faces_.assign(bsp.faces.size(), CollisionFace{});

    for (const assets::BspMatGroup& g : bsp.matGroups)
    {
        bool noCollision = false;
        if (r3m != nullptr && g.mtlId >= 0 && static_cast<std::size_t>(g.mtlId) < r3m->materials.size())
        {
            const auto& mat = r3m->materials[static_cast<std::size_t>(g.mtlId)];
            for (const auto& layer : mat.layers)
            {
                if ((layer.flags & assets::kR3mLayerNoCollision) != 0)
                {
                    noCollision = true;
                }
            }
        }
        const bool hasObj = g.objectId > 0 && static_cast<std::size_t>(g.objectId) <= objMats.size();
        const core::Mat4& objMat = hasObj ? objMats[static_cast<std::size_t>(g.objectId) - 1] : MatIdentity();

        for (std::uint16_t j = 0; j < g.faceNum; ++j)
        {
            const std::size_t fIdxPos = static_cast<std::size_t>(g.faceStartId) + j;
            if (fIdxPos >= bsp.faceIds.size())
            {
                continue;
            }
            const std::uint32_t fid = bsp.faceIds[fIdxPos];
            if (fid >= bsp.faces.size())
            {
                continue;
            }
            const assets::BspFace& srcFace = bsp.faces[fid];
            if (srcFace.vertexCount < 3 ||
                static_cast<std::size_t>(srcFace.vertexStartId) + srcFace.vertexCount > bsp.vertexIds.size())
            {
                continue;
            }

            CollisionFace cf{};
            cf.vertexStart = static_cast<std::uint32_t>(vertexIds_.size());
            cf.vertexCount = srcFace.vertexCount;
            cf.noCollision = noCollision;

            for (std::uint16_t k = 0; k < srcFace.vertexCount; ++k)
            {
                const std::uint32_t vid = bsp.vertexIds[static_cast<std::size_t>(srcFace.vertexStartId) + k];
                core::Vec3 pos{};
                if ((g.attr & 0x8000u) != 0 && vid < bsp.bVertices.size())
                {
                    pos = {(static_cast<float>(bsp.bVertices[vid][0]) / 127.0f) * g.scale + g.pos[0],
                           (static_cast<float>(bsp.bVertices[vid][1]) / 127.0f) * g.scale + g.pos[1],
                           (static_cast<float>(bsp.bVertices[vid][2]) / 127.0f) * g.scale + g.pos[2]};
                }
                else if ((g.attr & 0x4000u) != 0 && vid < bsp.wVertices.size())
                {
                    pos = {(static_cast<float>(bsp.wVertices[vid][0]) / 32767.0f) * g.scale + g.pos[0],
                           (static_cast<float>(bsp.wVertices[vid][1]) / 32767.0f) * g.scale + g.pos[1],
                           (static_cast<float>(bsp.wVertices[vid][2]) / 32767.0f) * g.scale + g.pos[2]};
                }
                else if (vid < bsp.fVertices.size())
                {
                    pos = bsp.fVertices[vid];
                }
                if (hasObj)
                {
                    pos = TransformPt(pos, objMat);
                }
                const auto outVid = static_cast<std::uint32_t>(vertices_.size());
                vertices_.push_back(pos);
                vertexIds_.push_back(outVid);
            }

            const core::Vec3& v0 = vertices_[vertexIds_[cf.vertexStart]];
            const core::Vec3& v1 = vertices_[vertexIds_[cf.vertexStart + 1]];
            const core::Vec3& v2 = vertices_[vertexIds_[cf.vertexStart + 2]];
            // r3math.cpp:543-559: GetNormal = Normalize((v1 - v0) x (v2 - v0)), d = dot(n, v0)
            cf.normal = NormalizeSafe(Cross(Sub(v1, v0), Sub(v2, v0)));
            cf.d = Dot(cf.normal, v0);
            faces_[fid] = cf;
        }
    }

    walls_.clear();
    wallIds_.clear();
    wallLeaves_.clear();
    if (ebp != nullptr)
    {
        wallIds_ = ebp->cfLineIds;
        wallLeaves_ = ebp->cfLeaves;
        walls_.reserve(ebp->cfLines.size());
        for (const assets::EbpCollisionLine& line : ebp->cfLines)
        {
            CollisionWall wall{};
            wall.attr = line.attr;
            wall.height = line.height;
            wall.front = line.front;
            wall.back = line.back;
            if (line.startV < ebp->cfVertices.size())
            {
                wall.start = ebp->cfVertices[line.startV];
            }
            if (line.endV < ebp->cfVertices.size())
            {
                wall.end = ebp->cfVertices[line.endV];
            }
            const core::Vec3 vTop = {wall.start.x, wall.start.y + wall.height, wall.start.z};
            wall.normal = NormalizeSafe(Cross(Sub(vTop, wall.start), Sub(wall.end, wall.start)));
            wall.d = Dot(wall.normal, wall.start);
            walls_.push_back(wall);
        }
    }
    return {};
}

void BspCollision::BuildSynthetic(std::vector<core::Vec3> vertices, std::vector<std::uint32_t> vertexIds,
                                  std::vector<CollisionFace> faces, std::vector<assets::BspNode> nodes,
                                  std::vector<assets::BspLeaf> leaves, std::vector<std::uint32_t> faceIds,
                                  std::vector<CollisionWall> walls, std::vector<std::uint16_t> wallIds,
                                  std::vector<assets::EbpLeafSpan> wallLeaves)
{
    planes_.clear();
    vertices_ = std::move(vertices);
    vertexIds_ = std::move(vertexIds);
    faces_ = std::move(faces);
    nodes_ = std::move(nodes);
    leaves_ = std::move(leaves);
    faceIds_ = std::move(faceIds);
    walls_ = std::move(walls);
    wallIds_ = std::move(wallIds);
    wallLeaves_ = std::move(wallLeaves);
}

void BspCollision::CollectLeavesAlongSegment(const core::Vec3& from, const core::Vec3& tar,
                                             std::vector<std::uint16_t>& outLeaves) const
{
    outLeaves.clear();
    if (nodes_.size() <= 1 || planes_.empty())
    {
        outLeaves.reserve(leaves_.size());
        for (std::size_t i = 0; i < leaves_.size(); ++i)
        {
            outLeaves.push_back(static_cast<std::uint16_t>(i));
        }
        return;
    }

    std::unordered_set<std::uint16_t> visitedLeaves;
    struct Task
    {
        std::int32_t nodeIdx = 1;
        core::Vec3 a{};
        core::Vec3 b{};
        int depth = 0;
    };
    std::vector<Task> stack;
    stack.push_back({1, from, tar, 0});

    while (!stack.empty())
    {
        const Task task = stack.back();
        stack.pop_back();
        if (task.depth > 512)
        {
            continue;
        }
        if (task.nodeIdx < 0)
        {
            const std::int32_t leafIdx = -task.nodeIdx - 1;
            if (leafIdx >= 0 && static_cast<std::size_t>(leafIdx) < leaves_.size())
            {
                const auto lid = static_cast<std::uint16_t>(leafIdx);
                if (visitedLeaves.insert(lid).second)
                {
                    outLeaves.push_back(lid);
                }
            }
            continue;
        }
        if (task.nodeIdx == 0 || static_cast<std::size_t>(task.nodeIdx) >= nodes_.size())
        {
            continue;
        }
        const assets::BspNode& node = nodes_[static_cast<std::size_t>(task.nodeIdx)];
        if (node.normalId >= planes_.size())
        {
            continue;
        }
        const core::Vec3& n = planes_[node.normalId];
        const float d0 = Dot(n, task.a) - node.d;
        const float d1 = Dot(n, task.b) - node.d;

        if (d0 >= 0.0f && d1 >= 0.0f)
        {
            if (node.front != 0)
            {
                stack.push_back({node.front, task.a, task.b, task.depth + 1});
            }
        }
        else if (d0 <= 0.0f && d1 <= 0.0f)
        {
            if (node.back != 0)
            {
                stack.push_back({node.back, task.a, task.b, task.depth + 1});
            }
        }
        else
        {
            const float t = d0 / (d0 - d1);
            const core::Vec3 mid = {
                task.a.x + t * (task.b.x - task.a.x),
                task.a.y + t * (task.b.y - task.a.y),
                task.a.z + t * (task.b.z - task.a.z),
            };
            if (d0 >= 0.0f)
            {
                if (node.front != 0)
                {
                    stack.push_back({node.front, task.a, mid, task.depth + 1});
                }
                if (node.back != 0)
                {
                    stack.push_back({node.back, mid, task.b, task.depth + 1});
                }
            }
            else
            {
                if (node.back != 0)
                {
                    stack.push_back({node.back, task.a, mid, task.depth + 1});
                }
                if (node.front != 0)
                {
                    stack.push_back({node.front, mid, task.b, task.depth + 1});
                }
            }
        }
    }
}

bool BspCollision::PointInFace(const CollisionFace& face, const core::Vec3& p) const noexcept
{
    for (std::uint16_t j = 0; j < face.vertexCount; ++j)
    {
        const std::uint32_t i0 = vertexIds_[static_cast<std::size_t>(face.vertexStart) + j];
        const std::uint32_t i1 =
            vertexIds_[static_cast<std::size_t>(face.vertexStart) + ((j + 1) % face.vertexCount)];
        if (!CheckEdge(vertices_[i0], vertices_[i1], p, face.normal, 0.0f))
        {
            return false;
        }
    }
    return true;
}

float BspCollision::GetYposInLeaves(const core::Vec3& pos, float minAllowedY, float maxAllowedY,
                                    bool highestFloor) const
{
    const core::Vec3 rayStart{pos.x, kBspRayTopY, pos.z};
    const core::Vec3 rayEnd{pos.x, kBspRayBottomY, pos.z};
    std::vector<std::uint16_t> leafList;
    CollectLeavesAlongSegment(rayStart, rayEnd, leafList);

    bool found = false;
    float bestY = highestFloor ? -32000.0f : 32000.0f;

    for (const std::uint16_t lid : leafList)
    {
        if (lid >= leaves_.size())
        {
            continue;
        }
        const assets::BspLeaf& leaf = leaves_[lid];
        for (std::uint16_t i = 0; i < leaf.faceNum; ++i)
        {
            const std::size_t fIdPos = static_cast<std::size_t>(leaf.faceStartId) + i;
            if (fIdPos >= faceIds_.size())
            {
                continue;
            }
            const std::uint32_t fid = faceIds_[fIdPos];
            if (fid >= faces_.size())
            {
                continue;
            }
            const CollisionFace& face = faces_[fid];
            if (face.noCollision || face.vertexCount < 3)
            {
                continue;
            }
            core::Vec3 hit{};
            float t = 0.0f;
            if (!IntersectSegmentPlane(rayStart, rayEnd, face.normal, face.d, hit, t))
            {
                continue;
            }
            if (hit.y < minAllowedY || hit.y > maxAllowedY)
            {
                continue;
            }
            if (!PointInFace(face, hit))
            {
                continue;
            }
            if (!found || (highestFloor ? (hit.y > bestY) : (hit.y < bestY)))
            {
                bestY = hit.y;
                found = true;
            }
        }
    }
    return found ? bestY : kNoFloorSentinel;
}

float BspCollision::GetFirstYpos(const core::Vec3& pos, bool highestFloor) const
{
    return GetYposInLeaves(pos, -std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity(),
                           highestFloor);
}

bool BspCollision::TryStepFloorY(const core::Vec3& from, const core::Vec3& target, float& outY) const
{
    const float dx = target.x - from.x;
    const float dz = target.z - from.z;
    const float horizDist = std::sqrt(dx * dx + dz * dz);
    const int steps = (std::max)(1, static_cast<int>(std::ceil(horizDist / kStepCheckMinDist)));

    float curY = from.y;
    core::Vec3 cur = from;
    for (int s = 1; s <= steps; ++s)
    {
        const float alpha = static_cast<float>(s) / static_cast<float>(steps);
        const core::Vec3 sample{from.x + dx * alpha, curY, from.z + dz * alpha};
        const float stepHoriz = std::sqrt((sample.x - cur.x) * (sample.x - cur.x) +
                                          (sample.z - cur.z) * (sample.z - cur.z));
        const float ableHeight = (std::max)(stepHoriz * kMaxSlopeRate, kAbleHeight);
        const float nextY = GetYposInLeaves(sample, curY - ableHeight * 2.0f, curY + ableHeight, true);
        if (nextY == kNoFloorSentinel || std::abs(nextY - curY) > ableHeight * 2.0f)
        {
            return false;
        }
        curY = nextY;
        cur = {sample.x, curY, sample.z};
    }
    outY = curY;
    return true;
}

bool BspCollision::SegmentCrossesWall(const CollisionWall& wall, const core::Vec3& from, const core::Vec3& at,
                                      float& outT, core::Vec3& outHit) const noexcept
{
    const float front = Dot(wall.normal, from) - wall.d;
    const float back = Dot(wall.normal, at) - wall.d;
    if ((front > 0.0f && back > 0.0f) || (front < -kCollisionEpsilon && back < -kCollisionEpsilon) ||
        (front > -kCollisionEpsilon && back > -kCollisionEpsilon))
    {
        return false;
    }
    const float denom = front - back;
    if (std::abs(denom) <= 1e-8f)
    {
        return false;
    }
    const float t = front / denom;
    if (t < 0.0f || t > 1.0f)
    {
        return false;
    }
    const core::Vec3 hit{from.x + t * (at.x - from.x), from.y + t * (at.y - from.y), from.z + t * (at.z - from.z)};

    const core::Vec3 v0 = wall.start;
    const core::Vec3 v1 = {wall.start.x, wall.start.y + wall.height, wall.start.z};
    const core::Vec3 v2 = {wall.end.x, wall.end.y + wall.height, wall.end.z};
    const core::Vec3 v3 = wall.end;
    if (!CheckEdge(v0, v1, hit, wall.normal, kCollisionEpsilon) ||
        !CheckEdge(v1, v2, hit, wall.normal, kCollisionEpsilon) ||
        !CheckEdge(v2, v3, hit, wall.normal, kCollisionEpsilon) ||
        !CheckEdge(v3, v0, hit, wall.normal, kCollisionEpsilon))
    {
        return false;
    }
    outT = t;
    outHit = hit;
    return true;
}

bool BspCollision::CanGoThere(const core::Vec3& from, const core::Vec3& target, core::Vec3& outPushback) const
{
    outPushback = target;
    if (walls_.empty())
    {
        return true;
    }

    const core::Vec3 a{from.x, from.y + kEyePointOffsetY, from.z};
    const core::Vec3 b{target.x, target.y + kEyePointOffsetY, target.z};

    std::vector<std::uint16_t> leafList;
    std::vector<std::uint16_t> candidateWalls;
    if (!wallLeaves_.empty())
    {
        CollectLeavesAlongSegment(a, b, leafList);
        std::unordered_set<std::uint16_t> seen;
        for (std::uint16_t lid : leafList)
        {
            if (lid >= wallLeaves_.size())
            {
                continue;
            }
            const auto& span = wallLeaves_[lid];
            for (std::uint16_t i = 0; i < span.count; ++i)
            {
                const std::size_t idxPos = static_cast<std::size_t>(span.startId) + i;
                if (idxPos < wallIds_.size())
                {
                    const std::uint16_t wid = wallIds_[idxPos];
                    if (seen.insert(wid).second)
                    {
                        candidateWalls.push_back(wid);
                    }
                }
            }
        }
    }
    else
    {
        for (std::size_t i = 0; i < walls_.size(); ++i)
        {
            candidateWalls.push_back(static_cast<std::uint16_t>(i));
        }
    }

    bool hitAny = false;
    float bestT = std::numeric_limits<float>::infinity();
    core::Vec3 bestHit{};
    const CollisionWall* bestWall = nullptr;
    for (const std::uint16_t wid : candidateWalls)
    {
        if (wid >= walls_.size())
        {
            continue;
        }
        core::Vec3 hit{};
        float t = 0.0f;
        if (SegmentCrossesWall(walls_[wid], a, b, t, hit) && t < bestT)
        {
            bestT = t;
            bestHit = hit;
            bestWall = &walls_[wid];
            hitAny = true;
        }
    }

    if (!hitAny || bestWall == nullptr)
    {
        return true;
    }

    // cpathfinder.cpp:29-39 GetCrossPointToDistFromPlane
    const core::Vec3 dirBack = NormalizeSafe(Sub(a, b));
    const float cosA = Dot(dirBack, bestWall->normal);
    const float pushDist = (std::abs(cosA) > 0.05f) ? (kWallPushbackDist / std::abs(cosA)) : kWallPushbackDist;
    outPushback = {
        bestHit.x + dirBack.x * pushDist,
        bestHit.y - kEyePointOffsetY + dirBack.y * pushDist,
        bestHit.z + dirBack.z * pushDist,
    };
    return false;
}

core::Vec3 BspCollision::SlideMove(const core::Vec3& from, const core::Vec3& target) const
{
    core::Vec3 pushback{};
    core::Vec3 resolved = target;
    if (!CanGoThere(from, target, pushback))
    {
        // Project remaining displacement onto XZ tangent of vector perpendicular to pushback correction.
        const core::Vec3 remain = Sub(target, pushback);
        core::Vec3 wallAxis = NormalizeSafe({pushback.x - from.x, 0.0f, pushback.z - from.z});
        const float normalComp = Dot({remain.x, 0.0f, remain.z}, wallAxis);
        const core::Vec3 slide{remain.x - wallAxis.x * normalComp, 0.0f, remain.z - wallAxis.z * normalComp};
        core::Vec3 secondPush{};
        const core::Vec3 candidate = Add(pushback, slide);
        if (CanGoThere(pushback, candidate, secondPush))
        {
            resolved = candidate;
        }
        else
        {
            resolved = pushback;
        }
    }

    float floorY = resolved.y;
    if (TryStepFloorY(from, resolved, floorY))
    {
        resolved.y = floorY;
    }
    return resolved;
}

// Multi-waypoint .ebp wall pathfinder & string-pulling smoother:
// mirrors R3Engine sub_8DE7F0 (.c:761085), sub_8DE080 (.c:760757), sub_900A10 (.c:784677),
// sub_900310 (.c:784325), sub_900800 (.c:784522), and sub_8FF4A0 (.c:783574).
void BspCollision::SmoothPathWaypoints(std::vector<core::Vec3>& waypoints) const
{
    if (waypoints.size() <= 2u)
    {
        return;
    }
    std::vector<core::Vec3> smoothed;
    smoothed.reserve(waypoints.size());
    smoothed.push_back(waypoints.front());

    std::size_t anchor = 0u;
    core::Vec3 dummyPushback{};
    while (anchor + 1u < waypoints.size())
    {
        std::size_t furthest = anchor + 1u;
        for (std::size_t probe = waypoints.size() - 1u; probe > anchor + 1u; --probe)
        {
            if (CanGoThere(waypoints[anchor], waypoints[probe], dummyPushback))
            {
                furthest = probe;
                break;
            }
        }
        smoothed.push_back(waypoints[furthest]);
        anchor = furthest;
    }
    waypoints = std::move(smoothed);
}

bool BspCollision::FindPath(const core::Vec3& from, const core::Vec3& target, std::vector<core::Vec3>& outWaypoints,
                            float maxProbeDist, std::uint32_t maxDepth) const
{
    outWaypoints.clear();
    const float clampedProbe = std::max(1.0f, maxProbeDist);
    const std::uint32_t cappedDepth = std::min<std::uint32_t>(std::max<std::uint32_t>(1u, maxDepth),
                                                              kMaxPathSearchDepth);

    const core::Vec3 delta = Sub(target, from);
    const float totalDist = std::sqrt(Dot(delta, delta));
    if (totalDist <= kCollisionEpsilon)
    {
        outWaypoints.push_back(from);
        return true;
    }

    core::Vec3 goal = target;
    if (totalDist > clampedProbe)
    {
        const float scale = clampedProbe / totalDist;
        goal = {from.x + delta.x * scale, from.y + delta.y * scale, from.z + delta.z * scale};
    }

    core::Vec3 firstPush{};
    if (CanGoThere(from, goal, firstPush))
    {
        outWaypoints.push_back(from);
        outWaypoints.push_back(goal);
        return true;
    }

    struct SearchState
    {
        float bestLength = std::numeric_limits<float>::infinity();
        std::vector<core::Vec3> bestPath;
    } best;

    const auto distXZ = [](const core::Vec3& a, const core::Vec3& b) -> float
    {
        const float dx = b.x - a.x;
        const float dz = b.z - a.z;
        return std::sqrt(dx * dx + dz * dz);
    };

    const auto search = [&](auto& self, const core::Vec3& cur, std::uint32_t depth, float accumLen,
                            std::vector<core::Vec3>& trail) -> void
    {
        if (accumLen >= best.bestLength || trail.size() > kMaxPathWaypoints + 1u)
        {
            return;
        }
        core::Vec3 push{};
        if (CanGoThere(cur, goal, push))
        {
            const float finishLen = accumLen + distXZ(cur, goal);
            if (finishLen < best.bestLength)
            {
                best.bestLength = finishLen;
                best.bestPath = trail;
                best.bestPath.push_back(goal);
            }
            return;
        }
        if (depth >= cappedDepth || walls_.empty())
        {
            return;
        }

        // Find closest blocking wall along [cur, goal] (sub_8FF4A0) and explore both cleared corners.
        const core::Vec3 a{cur.x, cur.y + kEyePointOffsetY, cur.z};
        const core::Vec3 b{goal.x, goal.y + kEyePointOffsetY, goal.z};
        float bestT = std::numeric_limits<float>::infinity();
        const CollisionWall* hitWall = nullptr;
        for (const CollisionWall& w : walls_)
        {
            float t = 0.0f;
            core::Vec3 hit{};
            if (SegmentCrossesWall(w, a, b, t, hit) && t < bestT)
            {
                bestT = t;
                hitWall = &w;
            }
        }
        if (hitWall == nullptr)
        {
            return;
        }

        const core::Vec3 edgeDir = NormalizeSafe({hitWall->end.x - hitWall->start.x, 0.0f,
                                                  hitWall->end.z - hitWall->start.z});
        const float sideSign =
            (Dot({cur.x - hitWall->start.x, 0.0f, cur.z - hitWall->start.z}, hitWall->normal) >= 0.0f) ? 1.0f : -1.0f;
        const float clearOffset = 2.0f * kWallPushbackDist;

        const std::array<core::Vec3, 2> corners{
            core::Vec3{hitWall->start.x - edgeDir.x * clearOffset + hitWall->normal.x * sideSign * clearOffset, cur.y,
                       hitWall->start.z - edgeDir.z * clearOffset + hitWall->normal.z * sideSign * clearOffset},
            core::Vec3{hitWall->end.x + edgeDir.x * clearOffset + hitWall->normal.x * sideSign * clearOffset, cur.y,
                       hitWall->end.z + edgeDir.z * clearOffset + hitWall->normal.z * sideSign * clearOffset},
        };

        for (const core::Vec3& corner : corners)
        {
            const float stepLen = distXZ(cur, corner);
            if (stepLen <= kCollisionEpsilon || accumLen + stepLen >= best.bestLength)
            {
                continue;
            }
            core::Vec3 cornerPush{};
            if (!CanGoThere(cur, corner, cornerPush))
            {
                continue;
            }
            bool revisited = false;
            for (const core::Vec3& prev : trail)
            {
                if (distXZ(prev, corner) < 0.5f)
                {
                    revisited = true;
                    break;
                }
            }
            if (revisited)
            {
                continue;
            }
            trail.push_back(corner);
            self(self, corner, depth + 1u, accumLen + stepLen, trail);
            trail.pop_back();
        }
    };

    std::vector<core::Vec3> initialTrail{from};
    search(search, from, 0u, 0.0f, initialTrail);
    if (best.bestPath.empty())
    {
        return false;
    }
    SmoothPathWaypoints(best.bestPath);
    outWaypoints = std::move(best.bestPath);
    return true;
}
} // namespace synaptix::world
