#include "assets/MapFiles.h"

#include "assets/SkeletalPose.h"
#include "assets/Wave8AssetParity.h"
#include "assets/map/MapParserInternal.h"
#include "core/ByteReader.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <string>
#include <string_view>

namespace synaptix::assets
{
using detail::FindKeyBracket;
using detail::FixedString;
using detail::KeyBracket;
using detail::ReadPodArray;
using detail::RotationMatFromQuat4;
using detail::SlerpQuat4;
using detail::ValidateAniObjects;
using detail::ValidateFacesAndGroups;

core::Result<BspFile> ParseBsp(std::span<const std::uint8_t> file)
{
    core::ByteReader reader(file);
    const std::uint32_t version = reader.ReadOr<std::uint32_t>();
    if (reader.Failed() || version != kBspVersion)
    {
        return core::MakeError(std::format("BSP: invalid version {} (expected {})", version, kBspVersion));
    }

    BspFile bsp;
    bsp.version = version;
    for (std::size_t i = 0; i < kBspDirectoryCount; ++i)
    {
        if (!reader.Read(bsp.directory[i]))
        {
            return core::MakeError("BSP: truncated directory");
        }
    }

    std::array<std::span<const std::uint8_t>, kBspDirectoryCount> sections{};
    for (std::size_t i = 0; i < kBspDirectoryCount; ++i)
    {
        const std::uint32_t sz = bsp.directory[i].size;
        const std::size_t seqOff = reader.Position();
        if (sz != 0 && bsp.directory[i].storedOffset != seqOff)
        {
            bsp.hasCanonicalOffsets = false;
        }
        sections[i] = reader.ReadBytes(sz);
        if (reader.Failed())
        {
            return core::MakeError(std::format("BSP: entry {} ({} B) exceeds file size {}", i, sz, file.size()));
        }
        if (i >= 53 && sz != 0)
        {
            return core::MakeError(std::format("BSP: unexpected non-empty FreeSpare entry {} ({} B)", i, sz));
        }
    }
    if (reader.Remaining() != 0)
    {
        return core::MakeError(std::format("BSP: {} trailing bytes", reader.Remaining()));
    }

    const auto assign = []<class T>(std::vector<T>& dst, std::span<const std::uint8_t> slice,
                                    std::string_view name) -> core::Result<void>
    {
        auto parsed = ReadPodArray<T>(slice, name);
        if (!parsed)
        {
            return parsed.GetError();
        }
        dst = std::move(parsed).TakeValue();
        return {};
    };

    if (auto r = assign(bsp.planes, sections[0], "BSP planes"); !r) return r.GetError();
    if (auto r = assign(bsp.cFaceIds, sections[1], "BSP CFaceId"); !r) return r.GetError();
    if (auto r = assign(bsp.nodes, sections[2], "BSP Node"); !r) return r.GetError();
    if (auto r = assign(bsp.leaves, sections[3], "BSP Leaf"); !r) return r.GetError();
    if (auto r = assign(bsp.matListInLeaf, sections[4], "BSP MatListInLeaf"); !r) return r.GetError();
    if (auto r = assign(bsp.objects, sections[5], "BSP Object"); !r) return r.GetError();
    bsp.track.assign(sections[6].begin(), sections[6].end());
    if (auto r = assign(bsp.eventObjectIds, sections[7], "BSP EventObjectID"); !r) return r.GetError();
    if (auto r = assign(bsp.bVertices, sections[43], "BSP BVertex"); !r) return r.GetError();
    if (auto r = assign(bsp.wVertices, sections[44], "BSP WVertex"); !r) return r.GetError();
    if (auto r = assign(bsp.fVertices, sections[45], "BSP FVertex"); !r) return r.GetError();
    if (auto r = assign(bsp.vertexColors, sections[46], "BSP VertexColor"); !r) return r.GetError();
    if (auto r = assign(bsp.uvs, sections[47], "BSP UV"); !r) return r.GetError();
    if (auto r = assign(bsp.lgtUvs, sections[48], "BSP LgtUV"); !r) return r.GetError();
    if (auto r = assign(bsp.faces, sections[49], "BSP Face"); !r) return r.GetError();
    if (auto r = assign(bsp.faceIds, sections[50], "BSP FaceId"); !r) return r.GetError();
    if (auto r = assign(bsp.vertexIds, sections[51], "BSP VertexId"); !r) return r.GetError();
    if (auto r = assign(bsp.matGroups, sections[52], "BSP ReadMatGroup"); !r) return r.GetError();

    // Structural invariants
    for (std::size_t i = 1; i < bsp.nodes.size(); ++i)
    {
        const BspNode& node = bsp.nodes[i];
        if (node.normalId >= bsp.planes.size())
        {
            return core::MakeError(std::format("BSP: node {} normalId {} >= planes {}", i, node.normalId, bsp.planes.size()));
        }
        for (const std::int16_t child : {node.front, node.back})
        {
            if (child > 0 && static_cast<std::size_t>(child) >= bsp.nodes.size())
            {
                return core::MakeError(std::format("BSP: node {} child {} >= nodes {}", i, child, bsp.nodes.size()));
            }
            if (child < 0)
            {
                const std::size_t leafIdx = static_cast<std::size_t>(-child - 1);
                if (leafIdx >= bsp.leaves.size())
                {
                    return core::MakeError(
                        std::format("BSP: node {} leaf {} >= leaves {}", i, leafIdx, bsp.leaves.size()));
                }
            }
        }
    }

    for (std::size_t i = 0; i < bsp.leaves.size(); ++i)
    {
        const BspLeaf& leaf = bsp.leaves[i];
        std::size_t faceEnd = 0;
        std::size_t mgEnd = 0;
        if (!core::CheckedAdd(leaf.faceStartId, leaf.faceNum, faceEnd) || faceEnd > bsp.cFaceIds.size())
        {
            return core::MakeError(
                std::format("BSP: leaf {} face range [{}, +{}) exceeds CFaceId {}", i, leaf.faceStartId, leaf.faceNum,
                            bsp.cFaceIds.size()));
        }
        if (!core::CheckedAdd(leaf.matGroupStartId, leaf.matGroupNum, mgEnd) || mgEnd > bsp.matListInLeaf.size())
        {
            return core::MakeError(
                std::format("BSP: leaf {} matgroup range [{}, +{}) exceeds MatListInLeaf {}", i, leaf.matGroupStartId,
                            leaf.matGroupNum, bsp.matListInLeaf.size()));
        }
    }

    for (std::size_t i = 0; i < bsp.cFaceIds.size(); ++i)
    {
        if (bsp.cFaceIds[i] >= bsp.faces.size())
        {
            return core::MakeError(std::format("BSP: CFaceId[{}] = {} >= faces {}", i, bsp.cFaceIds[i], bsp.faces.size()));
        }
    }
    for (std::size_t i = 0; i < bsp.matListInLeaf.size(); ++i)
    {
        if (bsp.matListInLeaf[i] >= bsp.matGroups.size())
        {
            return core::MakeError(
                std::format("BSP: MatListInLeaf[{}] = {} >= matGroups {}", i, bsp.matListInLeaf[i], bsp.matGroups.size()));
        }
    }

    for (std::size_t i = 0; i < bsp.matGroups.size(); ++i)
    {
        const BspMatGroup& mg = bsp.matGroups[i];
        std::size_t end = 0;
        if (!core::CheckedAdd(mg.faceStartId, mg.faceNum, end) || end > bsp.faceIds.size())
        {
            return core::MakeError(
                std::format("BSP: matGroup {} face range [{}, +{}) exceeds FaceId {}", i, mg.faceStartId, mg.faceNum,
                            bsp.faceIds.size()));
        }
        if (mg.objectId > bsp.objects.size())
        {
            return core::MakeError(
                std::format("BSP: matGroup {} objectId {} > objects {}", i, mg.objectId, bsp.objects.size()));
        }
    }

    const std::size_t totalVertices =
        !bsp.fVertices.empty() ? bsp.fVertices.size() : (!bsp.wVertices.empty() ? bsp.wVertices.size() : bsp.bVertices.size());
    if (auto r = ValidateFacesAndGroups(bsp.faces, std::span<const std::uint32_t>(bsp.faceIds),
                                        std::span<const std::uint32_t>(bsp.vertexIds), totalVertices, "BSP");
        !r)
    {
        return r.GetError();
    }
    if (bsp.uvs.size() != bsp.vertexIds.size() || bsp.lgtUvs.size() != bsp.vertexIds.size())
    {
        return core::MakeError(std::format("BSP: UV({}) / LgtUV({}) count mismatch with VertexId({})", bsp.uvs.size(),
                                           bsp.lgtUvs.size(), bsp.vertexIds.size()));
    }
    if (bsp.vertexColors.size() != bsp.fVertices.size())
    {
        return core::MakeError(std::format("BSP: VertexColor({}) != FVertex({})", bsp.vertexColors.size(), bsp.fVertices.size()));
    }
    if (auto r = ValidateAniObjects(bsp.objects, bsp.track.size(), "BSP"); !r)
    {
        return r.GetError();
    }
    return bsp;
}

namespace
{
bool AabbIntersectsFrustum(const core::Frustum& frustum, const std::array<std::int16_t, 3>& bbMin,
                           const std::array<std::int16_t, 3>& bbMax) noexcept
{
    const float minX = static_cast<float>(std::min(bbMin[0], bbMax[0]));
    const float maxX = static_cast<float>(std::max(bbMin[0], bbMax[0]));
    const float minY = static_cast<float>(std::min(bbMin[1], bbMax[1]));
    const float maxY = static_cast<float>(std::max(bbMin[1], bbMax[1]));
    const float minZ = static_cast<float>(std::min(bbMin[2], bbMax[2]));
    const float maxZ = static_cast<float>(std::max(bbMin[2], bbMax[2]));

    for (const core::Plane& p : frustum.planes)
    {
        const float px = (p.nx >= 0.0f) ? maxX : minX;
        const float py = (p.ny >= 0.0f) ? maxY : minY;
        const float pz = (p.nz >= 0.0f) ? maxZ : minZ;
        if (p.nx * px + p.ny * py + p.nz * pz + p.d < 0.0f)
        {
            return false;
        }
    }
    return true;
}

void FindBspLeafRecursive(const BspFile& bsp, std::int16_t nodeIdx, const core::Vec3& pos, std::int32_t& outLeaf,
                          int depth) noexcept
{
    if (nodeIdx <= 0 || depth > 128 || static_cast<std::size_t>(nodeIdx) >= bsp.nodes.size())
    {
        return;
    }
    const BspNode& node = bsp.nodes[static_cast<std::size_t>(nodeIdx)];
    if (node.normalId >= bsp.planes.size())
    {
        return;
    }
    const core::Vec3& n = bsp.planes[node.normalId];
    const float dist = (n.x * pos.x + n.y * pos.y + n.z * pos.z) - node.d;

    const std::int16_t primary = (dist < 0.0f) ? node.back : node.front;
    const std::int16_t secondary = (dist < 0.0f) ? node.front : node.back;

    if (primary < 0)
    {
        outLeaf = static_cast<std::int32_t>(-1 - primary);
    }
    else if (primary > 0)
    {
        FindBspLeafRecursive(bsp, primary, pos, outLeaf, depth + 1);
    }

    // Matches native sub_8E3330 fallback when primary branch resolves to leaf 0 (solid) or none.
    if (outLeaf <= 0)
    {
        if (secondary < 0)
        {
            outLeaf = static_cast<std::int32_t>(-1 - secondary);
        }
        else if (secondary > 0)
        {
            FindBspLeafRecursive(bsp, secondary, pos, outLeaf, depth + 1);
        }
    }
}

void CollectVisibleLeavesRecursive(const BspFile& bsp, std::int16_t nodeIdx, const core::Vec3& camPos,
                                   const core::Frustum& frustum, std::vector<std::uint16_t>& outLeafIndices,
                                   int depth)
{
    if (nodeIdx <= 0 || depth > 128 || static_cast<std::size_t>(nodeIdx) >= bsp.nodes.size())
    {
        return;
    }
    const BspNode& node = bsp.nodes[static_cast<std::size_t>(nodeIdx)];
    if (!AabbIntersectsFrustum(frustum, node.bbMin, node.bbMax))
    {
        return;
    }
    if (node.normalId >= bsp.planes.size())
    {
        return;
    }
    const core::Vec3& n = bsp.planes[node.normalId];
    const float dist = (n.x * camPos.x + n.y * camPos.y + n.z * camPos.z) - node.d;

    const std::int16_t first = (dist < 0.0f) ? node.back : node.front;
    const std::int16_t second = (dist < 0.0f) ? node.front : node.back;

    const auto visitChild = [&](std::int16_t child)
    {
        if (child < 0)
        {
            const std::size_t leafIdx = static_cast<std::size_t>(-1 - child);
            if (leafIdx < bsp.leaves.size() &&
                AabbIntersectsFrustum(frustum, bsp.leaves[leafIdx].bbMin, bsp.leaves[leafIdx].bbMax))
            {
                outLeafIndices.push_back(static_cast<std::uint16_t>(leafIdx));
            }
        }
        else if (child > 0)
        {
            CollectVisibleLeavesRecursive(bsp, child, camPos, frustum, outLeafIndices, depth + 1);
        }
    };

    visitChild(first);
    visitChild(second);
}
} // namespace

std::int32_t FindBspLeaf(const BspFile& bsp, const core::Vec3& worldPos) noexcept
{
    if (bsp.nodes.size() <= 1u || bsp.leaves.empty())
    {
        return -1;
    }
    std::int32_t leaf = -1;
    FindBspLeafRecursive(bsp, 1, worldPos, leaf, 0);
    if (leaf < 0 || static_cast<std::size_t>(leaf) >= bsp.leaves.size())
    {
        return -1;
    }
    return leaf;
}

void CollectVisibleBspLeaves(const BspFile& bsp, const core::Vec3& camPos, const core::Frustum& frustum,
                             std::vector<std::uint16_t>& outLeafIndices)
{
    outLeafIndices.clear();
    if (bsp.nodes.size() <= 1u || bsp.leaves.empty())
    {
        return;
    }
    CollectVisibleLeavesRecursive(bsp, 1, camPos, frustum, outLeafIndices, 0);
}

namespace
{
bool TestBit(std::span<const std::uint8_t> bits, std::size_t index) noexcept
{
    const std::size_t byteIdx = index >> 3u;
    if (byteIdx >= bits.size())
    {
        return false;
    }
    return (bits[byteIdx] & static_cast<std::uint8_t>(1u << (index & 7u))) != 0u;
}

bool SetBit(std::vector<std::uint8_t>& bits, std::size_t index) noexcept
{
    const std::size_t byteIdx = index >> 3u;
    if (byteIdx >= bits.size())
    {
        return false;
    }
    const auto mask = static_cast<std::uint8_t>(1u << (index & 7u));
    const bool wasSet = (bits[byteIdx] & mask) != 0u;
    bits[byteIdx] |= mask;
    return !wasSet;
}
} // namespace

bool BspVisibilityBitset::IsLeafVisible(std::size_t leafIndex) const noexcept
{
    return TestBit(leafBits, leafIndex);
}

bool BspVisibilityBitset::IsMatGroupVisible(std::size_t matGroupIndex) const noexcept
{
    return TestBit(matGroupBits, matGroupIndex);
}

bool BspVisibilityBitset::IsEntityPlacementVisible(std::size_t placementIndex) const noexcept
{
    return TestBit(entityPlacementBits, placementIndex);
}

void BuildBspVisibilityBitset(const BspFile& bsp, const EbpFile* ebp, const core::Vec3& camPos,
                              const core::Frustum& frustum, BspVisibilityBitset& out)
{
    // Matches sub_8E63B0 bitset byte sizing `(count / 8) + 1` and sub_8E2130 zero-clear.
    out.leafBits.assign(bsp.leaves.size() / 8u + 1u, 0u);
    out.matGroupBits.assign(bsp.matGroups.size() / 8u + 1u, 0u);
    if (ebp != nullptr)
    {
        out.entityPlacementBits.assign(ebp->placements.size() / 8u + 1u, 0u);
    }
    else
    {
        out.entityPlacementBits.clear();
    }
    out.visibleMatGroupCount = 0;
    out.visibleEntityCount = 0;

    CollectVisibleBspLeaves(bsp, camPos, frustum, out.visibleLeaves);

    // Matches native sub_8E2F10: leaf 0 is solid/empty and skipped when marking cluster bitsets.
    for (const std::uint16_t leafIdx : out.visibleLeaves)
    {
        if (leafIdx == 0u || static_cast<std::size_t>(leafIdx) >= bsp.leaves.size())
        {
            continue;
        }
        (void)SetBit(out.leafBits, leafIdx);

        const BspLeaf& leaf = bsp.leaves[leafIdx];
        const std::size_t mgStart = leaf.matGroupStartId;
        const std::size_t mgEnd = (std::min)(mgStart + static_cast<std::size_t>(leaf.matGroupNum),
                                             bsp.matListInLeaf.size());
        for (std::size_t i = mgStart; i < mgEnd; ++i)
        {
            const std::uint16_t mgId = bsp.matListInLeaf[i];
            if (static_cast<std::size_t>(mgId) < bsp.matGroups.size() && SetBit(out.matGroupBits, mgId))
            {
                ++out.visibleMatGroupCount;
            }
        }

        if (ebp != nullptr && static_cast<std::size_t>(leafIdx) < ebp->leafEntities.size())
        {
            const EbpLeafSpan& span = ebp->leafEntities[leafIdx];
            const std::size_t entStart = span.startId;
            const std::size_t entEnd = (std::min)(entStart + static_cast<std::size_t>(span.count),
                                                  ebp->entityIds.size());
            for (std::size_t i = entStart; i < entEnd; ++i)
            {
                const std::uint16_t placementId = ebp->entityIds[i];
                if (static_cast<std::size_t>(placementId) < ebp->placements.size() &&
                    SetBit(out.entityPlacementBits, placementId))
                {
                    ++out.visibleEntityCount;
                }
            }
        }
    }
}

namespace
{
core::Mat4 BuildScaleWithAxisMat(const std::array<float, 3>& scale, const std::array<float, 4>& axisQuat) noexcept
{
    core::Mat4 s = IdentityMat4();
    s.m[0] = scale[0];
    s.m[5] = scale[1];
    s.m[10] = scale[2];
    const core::Mat4 qMat = RotationMatFromQuat4(axisQuat);
    const core::Mat4 qInv = InvertRigidOrAffine(qMat);
    // Matches sub_8DC7D0: R(axis) * S * R(axis)^-1
    return core::Multiply(qMat, core::Multiply(s, qInv));
}

template <class KeyT>
std::span<const KeyT> SliceTrackKeys(std::span<const std::uint8_t> track, std::uint32_t offset,
                                     std::int32_t count) noexcept
{
    if (count <= 0)
    {
        return {};
    }
    std::size_t bytes = 0;
    std::size_t end = 0;
    if (!core::CheckedMul(static_cast<std::size_t>(count), sizeof(KeyT), bytes) ||
        !core::CheckedAdd(static_cast<std::size_t>(offset), bytes, end) || end > track.size())
    {
        return {};
    }
    return std::span<const KeyT>(reinterpret_cast<const KeyT*>(track.data() + offset),
                                 static_cast<std::size_t>(count));
}
} // namespace

core::Mat4 EvaluateBspAniObjectLocal(const BspAniObject& obj, std::span<const std::uint8_t> track,
                                     float frame) noexcept
{
    float wrappedFrame = frame;
    if (obj.frames > 0)
    {
        const float total = static_cast<float>(obj.frames);
        wrappedFrame = std::fmod(std::max(0.0f, frame), total);
    }

    // Rotation (sub_8DC7D0)
    std::array<float, 4> rotQuat = obj.quat;
    const auto rotKeys = SliceTrackKeys<BspRotKey>(track, obj.rotOffset, obj.rotCount);
    if (!rotKeys.empty())
    {
        const KeyBracket br = FindKeyBracket(rotKeys, wrappedFrame);
        rotQuat = SlerpQuat4(rotKeys[br.idx0].quat, rotKeys[br.idx1].quat, br.alpha);
    }
    core::Mat4 m = RotationMatFromQuat4(rotQuat);

    // Scale with optional scale-axis conjugation (sub_8DC7D0)
    std::array<float, 3> sc = obj.scale;
    std::array<float, 4> scAxis = obj.scaleQuat;
    const auto scaleKeys = SliceTrackKeys<BspScaleKey>(track, obj.scaleOffset, obj.scaleCount);
    if (!scaleKeys.empty())
    {
        const KeyBracket br = FindKeyBracket(scaleKeys, wrappedFrame);
        const BspScaleKey& k0 = scaleKeys[br.idx0];
        const BspScaleKey& k1 = scaleKeys[br.idx1];
        sc = {
            k0.scale[0] + (k1.scale[0] - k0.scale[0]) * br.alpha,
            k0.scale[1] + (k1.scale[1] - k0.scale[1]) * br.alpha,
            k0.scale[2] + (k1.scale[2] - k0.scale[2]) * br.alpha,
        };
        scAxis = SlerpQuat4(k0.axis, k1.axis, br.alpha);
    }
    m = core::Multiply(m, BuildScaleWithAxisMat(sc, scAxis));

    // Position (sub_8DC7D0)
    std::array<float, 3> pos = obj.pos;
    const auto posKeys = SliceTrackKeys<BspPosKey>(track, obj.posOffset, obj.posCount);
    if (!posKeys.empty())
    {
        const KeyBracket br = FindKeyBracket(posKeys, wrappedFrame);
        const BspPosKey& k0 = posKeys[br.idx0];
        const BspPosKey& k1 = posKeys[br.idx1];
        pos = {
            k0.pos[0] + (k1.pos[0] - k0.pos[0]) * br.alpha,
            k0.pos[1] + (k1.pos[1] - k0.pos[1]) * br.alpha,
            k0.pos[2] + (k1.pos[2] - k0.pos[2]) * br.alpha,
        };
    }
    m.m[12] = pos[0];
    m.m[13] = pos[1];
    m.m[14] = pos[2];
    return m;
}

core::Mat4 EvaluateBspAniObjectWorld(std::span<const BspAniObject> objects, std::span<const std::uint8_t> track,
                                     std::size_t objectIndex, float frame) noexcept
{
    if (objectIndex >= objects.size())
    {
        return IdentityMat4();
    }
    core::Mat4 world = EvaluateBspAniObjectLocal(objects[objectIndex], track, frame);
    std::uint16_t parent = objects[objectIndex].parent;
    for (int depth = 0; depth < 32 && parent > 0u && parent <= objects.size(); ++depth)
    {
        const std::size_t pIdx = static_cast<std::size_t>(parent - 1u);
        if (pIdx == objectIndex)
        {
            break;
        }
        const core::Mat4 parentLocal = EvaluateBspAniObjectLocal(objects[pIdx], track, frame);
        world = core::Multiply(world, parentLocal);
        parent = objects[pIdx].parent;
    }
    return world;
}

core::Result<EbpFile> ParseEbp(std::span<const std::uint8_t> file)
{
    core::ByteReader reader(file);
    const std::uint32_t version = reader.ReadOr<std::uint32_t>();
    if (reader.Failed() || version != kEbpVersion)
    {
        return core::MakeError(std::format("EBP: invalid version {} (expected {})", version, kEbpVersion));
    }

    EbpFile ebp;
    ebp.version = version;
    for (std::size_t i = 0; i < kEbpDirectoryCount; ++i)
    {
        if (!reader.Read(ebp.directory[i]))
        {
            return core::MakeError("EBP: truncated directory");
        }
    }

    std::array<std::span<const std::uint8_t>, kEbpDirectoryCount> sections{};
    for (std::size_t i = 0; i < kEbpDirectoryCount; ++i)
    {
        const std::uint32_t sz = ebp.directory[i].size;
        sections[i] = reader.ReadBytes(sz);
        if (reader.Failed())
        {
            return core::MakeError(std::format("EBP: entry {} ({} B) exceeds file size {}", i, sz, file.size()));
        }
    }
    if (reader.Remaining() != 0)
    {
        return core::MakeError(std::format("EBP: {} trailing bytes", reader.Remaining()));
    }

    const auto assign = []<class T>(std::vector<T>& dst, std::span<const std::uint8_t> slice,
                                    std::string_view name) -> core::Result<void>
    {
        auto parsed = ReadPodArray<T>(slice, name);
        if (!parsed)
        {
            return parsed.GetError();
        }
        dst = std::move(parsed).TakeValue();
        return {};
    };

    if (auto r = assign(ebp.cfVertices, sections[0], "EBP CFVertex"); !r) return r.GetError();
    if (auto r = assign(ebp.cfLines, sections[1], "EBP CFLine"); !r) return r.GetError();
    if (auto r = assign(ebp.cfLineIds, sections[2], "EBP CFLineId"); !r) return r.GetError();
    if (auto r = assign(ebp.cfLeaves, sections[3], "EBP CFLeaf"); !r) return r.GetError();
    if (auto r = assign(ebp.entityIds, sections[5], "EBP EntityID"); !r) return r.GetError();
    if (auto r = assign(ebp.leafEntities, sections[6], "EBP LeafEntityList"); !r) return r.GetError();
    if (auto r = assign(ebp.soundEntityIds, sections[7], "EBP SoundEntityID"); !r) return r.GetError();
    if (auto r = assign(ebp.leafSoundEntities, sections[8], "EBP LeafSoundEntityList"); !r) return r.GetError();
    if (auto r = assign(ebp.placements, sections[27], "EBP MapEntitiesList"); !r) return r.GetError();
    if (auto r = assign(ebp.soundPlacements, sections[29], "EBP SoundEntitiesList"); !r) return r.GetError();

    // Entry 4: _ENTITY_LIST (84 B)
    if (sections[4].size() % 84 != 0)
    {
        return core::MakeError(std::format("EBP: EntityList size {} not multiple of 84", sections[4].size()));
    }
    ebp.entityDefs.resize(sections[4].size() / 84);
    for (std::size_t i = 0; i < ebp.entityDefs.size(); ++i)
    {
        const std::span<const std::uint8_t> rec = sections[4].subspan(i * 84, 84);
        EbpEntityDef& def = ebp.entityDefs[i];
        def.isParticle = rec[0];
        def.isFileExist = rec[1];
        def.name = FixedString(rec.subspan(2, 62));
        std::memcpy(&def.fadeStart, rec.data() + 64, 4);
        std::memcpy(&def.fadeEnd, rec.data() + 68, 4);
        std::memcpy(&def.flag, rec.data() + 72, 2);
        std::memcpy(&def.shaderId, rec.data() + 74, 2);
        std::memcpy(def.factor.data(), rec.data() + 76, 8);
    }

    // Entry 28: SoundEntityList (char[64])
    if (sections[28].size() % 64 != 0)
    {
        return core::MakeError(std::format("EBP: SoundEntityList size {} not multiple of 64", sections[28].size()));
    }
    ebp.soundNames.resize(sections[28].size() / 64);
    for (std::size_t i = 0; i < ebp.soundNames.size(); ++i)
    {
        ebp.soundNames[i] = FixedString(sections[28].subspan(i * 64, 64));
    }

    // Bounds validation
    for (std::size_t i = 0; i < ebp.cfLines.size(); ++i)
    {
        if (ebp.cfLines[i].startV >= ebp.cfVertices.size() || ebp.cfLines[i].endV >= ebp.cfVertices.size())
        {
            return core::MakeError(std::format("EBP: CFLine {} vertex out of range", i));
        }
    }
    for (std::size_t i = 0; i < ebp.cfLineIds.size(); ++i)
    {
        if (ebp.cfLineIds[i] >= ebp.cfLines.size())
        {
            return core::MakeError(std::format("EBP: CFLineId[{}] out of range", i));
        }
    }
    for (std::size_t i = 0; i < ebp.cfLeaves.size(); ++i)
    {
        std::size_t end = 0;
        if (!core::CheckedAdd(ebp.cfLeaves[i].startId, ebp.cfLeaves[i].count, end) || end > ebp.cfLineIds.size())
        {
            return core::MakeError(std::format("EBP: CFLeaf {} out of range", i));
        }
    }
    for (std::size_t i = 0; i < ebp.entityIds.size(); ++i)
    {
        if (ebp.entityIds[i] >= ebp.placements.size())
        {
            return core::MakeError(std::format("EBP: EntityID[{}] = {} >= placements {}", i, ebp.entityIds[i], ebp.placements.size()));
        }
    }
    for (std::size_t i = 0; i < ebp.leafEntities.size(); ++i)
    {
        std::size_t end = 0;
        if (!core::CheckedAdd(ebp.leafEntities[i].startId, ebp.leafEntities[i].count, end) || end > ebp.entityIds.size())
        {
            return core::MakeError(std::format("EBP: LeafEntityList {} out of range", i));
        }
    }
    for (std::size_t i = 0; i < ebp.placements.size(); ++i)
    {
        if (ebp.placements[i].entityDefId >= ebp.entityDefs.size())
        {
            return core::MakeError(
                std::format("EBP: placement {} entityDefId {} >= entityDefs {}", i, ebp.placements[i].entityDefId, ebp.entityDefs.size()));
        }
    }
    for (std::size_t i = 0; i < ebp.soundEntityIds.size(); ++i)
    {
        if (ebp.soundEntityIds[i] >= ebp.soundPlacements.size())
        {
            return core::MakeError(std::format("EBP: SoundEntityID[{}] out of range", i));
        }
    }
    for (std::size_t i = 0; i < ebp.leafSoundEntities.size(); ++i)
    {
        std::size_t end = 0;
        if (!core::CheckedAdd(ebp.leafSoundEntities[i].startId, ebp.leafSoundEntities[i].count, end) ||
            end > ebp.soundEntityIds.size())
        {
            return core::MakeError(std::format("EBP: LeafSoundEntityList {} out of range", i));
        }
    }
    for (std::size_t i = 0; i < ebp.soundPlacements.size(); ++i)
    {
        if (ebp.soundPlacements[i].soundDefId >= ebp.soundNames.size())
        {
            return core::MakeError(std::format("EBP: soundPlacement {} soundDefId out of range", i));
        }
    }
    return ebp;
}

// Native CLevel::sub_75A130 (RF_Online_415.bin.c:557591): BSP vs MapTable & EBP leaf parity check.
BspMapParityReport ValidateBspMapTableParity(const BspFile& bsp, const EbpFile* ebp, std::size_t expectedLeafCount,
                                             std::size_t expectedNodeCount)
{
    BspMapParityReport report{};
    if (expectedLeafCount == 0u && expectedNodeCount == 0u)
    {
        return report;
    }
    if (expectedNodeCount != 0u && bsp.nodes.size() != expectedNodeCount)
    {
        report.valid = false;
        report.mismatchReason =
            std::format("BSP node count {} != MapTable expected {}", bsp.nodes.size(), expectedNodeCount);
        return report;
    }
    if (expectedLeafCount != 0u && bsp.leaves.size() != expectedLeafCount)
    {
        report.valid = false;
        report.mismatchReason =
            std::format("BSP leaf count {} != MapTable expected {}", bsp.leaves.size(), expectedLeafCount);
        return report;
    }
    if (ebp != nullptr)
    {
        const std::size_t leafCount = bsp.leaves.size();
        if (!ebp->cfLeaves.empty() && ebp->cfLeaves.size() != leafCount)
        {
            report.valid = false;
            report.mismatchReason =
                std::format("EBP CFLeaf count {} != BSP leaf count {}", ebp->cfLeaves.size(), leafCount);
            return report;
        }
        if (!ebp->leafEntities.empty() && ebp->leafEntities.size() != leafCount)
        {
            report.valid = false;
            report.mismatchReason =
                std::format("EBP LeafEntity count {} != BSP leaf count {}", ebp->leafEntities.size(), leafCount);
            return report;
        }
        if (!ebp->leafSoundEntities.empty() && ebp->leafSoundEntities.size() != leafCount)
        {
            report.valid = false;
            report.mismatchReason =
                std::format("EBP LeafSoundEntity count {} != BSP leaf count {}", ebp->leafSoundEntities.size(),
                            leafCount);
            return report;
        }
    }
    return report;
}

// Native CLevel::sub_75A510 (RF_Online_415.bin.c:557674): zone load time-of-day clock sync.
float ComputeZoneTimeOfDayNormalized(std::uint32_t hour, std::uint32_t minute, std::uint32_t second,
                                     std::uint32_t elapsedMs, double timeScale) noexcept
{
    const std::uint64_t deltaSec = static_cast<std::uint64_t>(elapsedMs) / 1000ull;
    const std::uint64_t totalSec =
        static_cast<std::uint64_t>(hour) * 3600ull + static_cast<std::uint64_t>(minute) * 60ull +
        static_cast<std::uint64_t>(second) + deltaSec;
    const double safeScale = (std::isfinite(timeScale) && timeScale > 0.0) ? timeScale : 1.0;
    const std::uint64_t scaledSec = static_cast<std::uint64_t>(safeScale * static_cast<double>(totalSec)) % 86400ull;
    return static_cast<float>(static_cast<double>(scaledSec) / 86400.0);
}

} // namespace synaptix::assets
