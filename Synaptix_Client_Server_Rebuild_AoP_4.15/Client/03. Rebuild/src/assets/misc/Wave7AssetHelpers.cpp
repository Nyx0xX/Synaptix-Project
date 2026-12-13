#include "assets/Wave7AssetHelpers.h"

#include "core/File.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <string_view>

namespace synaptix::assets
{
// Native CPlayerProc::sub_455B90 (RF_Online_415.bin.c:177887-177995).
std::int32_t ResolvePlayerActionAnimSlot(std::uint32_t actionCode, std::uint8_t walkDir, std::uint8_t moveMode,
                                         bool inCombat, bool mounted) noexcept
{
    if (actionCode == kActionNone || actionCode == 0x9000000Eu)
    {
        return -1;
    }

    std::int32_t slot = 6;
    if ((actionCode >> 28u) == 0xAu)
    {
        return static_cast<std::int32_t>((actionCode & 0x00FFFFFFu) + 48u);
    }

    switch (actionCode)
    {
    case 0x9000000Du:
        slot = 18;
        break;
    case 0x9000000Cu:
        slot = 17;
        break;
    case 0x80000000u:
        slot = 9;
        break;
    case 0x70000004u:
        slot = 5;
        break;
    case 0x70000001u:
        slot = 4;
        break;
    case 0x60000001u:
        slot = 10;
        break;
    case 0x50000000u:
        slot = 8;
        break;
    case 0x50000001u:
        slot = 9;
        break;
    case 0x50000002u:
    case 0x10000000u:
        slot = (moveMode == 2u) ? 27 : (inCombat ? 16 : 6);
        break;
    case 0x20000001u:
        slot = 5;
        break;
    case 0x10000001u:
    {
        if (mounted)
        {
            return -2; // Native sub_456830 mount-override path
        }
        static constexpr std::array<std::int32_t, 15> kMoveTable{
            21, 25, 30, 22, 26, 31, 19, 23, 28, 20, 24, 29, 0, 1, 27,
        };
        const std::size_t dirIdx = (std::min)(static_cast<std::size_t>(walkDir), std::size_t(4));
        const std::size_t modeIdx = (std::min)(static_cast<std::size_t>(moveMode), std::size_t(2));
        slot = kMoveTable[dirIdx * 3u + modeIdx];
        break;
    }
    case 0x10000002u:
        slot = 3;
        break;
    default:
        slot = 6;
        break;
    }
    return slot;
}

// Native CUnitProc::sub_4587E0 (RF_Online_415.bin.c:179325-179391).
std::int32_t ResolveUnitActionAnimSlot(std::uint32_t actionCode, bool isRunning) noexcept
{
    if (actionCode == kActionNone)
    {
        return -1;
    }
    switch (actionCode)
    {
    case 0x90000004u:
        return 13;
    case 0x90000003u:
        return 11;
    case 0x90000002u:
        return 12;
    case 0x80000000u:
        return 9;
    case 0x60000001u:
        return 10;
    case 0x50000001u:
        return 9;
    case 0x50000000u:
        return 8;
    case 0x20000001u:
    case 0x40000002u:
        return 5;
    case 0x10000002u:
        return 3;
    case 0x10000000u:
        return 6;
    case 0x10000001u:
        return isRunning ? 1 : 0;
    default:
        return -1;
    }
}

// Native CMonster/CCrystal action resolver sub_45D850 (RF_Online_415.bin.c:182064-182112).
std::int32_t ResolveMonsterActionAnimSlot(std::uint32_t actionCode, bool inCombat) noexcept
{
    switch (actionCode)
    {
    case 0x80000001u:
        return 17;
    case 0x80000000u:
        return 16;
    case 0x60000001u:
        return inCombat ? 15 : 14;
    case 0x50000001u:
        return 11;
    case 0x50000000u:
        return 10;
    case 0x30000001u:
    case 0x30000002u:
        return 12;
    case 0x20000001u:
        return 9;
    case 0x10000002u:
        return inCombat ? 6 : 2;
    case 0x10000001u:
        return inCombat ? 5 : 1;
    case 0x10000000u:
        return inCombat ? 4 : 0;
    default:
        return -1;
    }
}

// Native CCrystal::sub_45D6B0 (RF_Online_415.bin.c:181993-182032).
std::int32_t ResolveCrystalActionAnimSlot(std::uint32_t actionCode) noexcept
{
    switch (actionCode)
    {
    case 0x80000000u:
        return 1;
    case 0x60000006u:
        return 13;
    case 0x60000005u:
        return 4;
    case 0x60000001u:
        return 3;
    case 0x60000000u:
        return 2;
    case 0x50000000u:
        return 0;
    case 0x20000001u:
        return 5;
    case 0x20000000u:
        return 12;
    default:
        return -1;
    }
}

namespace
{
GuildEmblemLayerTile BuildEmblemTile(std::int32_t code, std::size_t frameIndex, std::uint32_t atlasW,
                                     std::uint32_t atlasH, std::uint32_t tileSize) noexcept
{
    GuildEmblemLayerTile tile{};
    tile.code = code;
    tile.actionIndex = 0u;
    tile.frameIndex = frameIndex;
    tile.tileWidth = tileSize;
    tile.tileHeight = tileSize;
    if (code < 0 || tileSize == 0u || atlasW < tileSize || atlasH < tileSize)
    {
        return tile;
    }
    const std::uint32_t cols = atlasW / tileSize;
    const std::uint32_t rows = atlasH / tileSize;
    const std::uint32_t maxTiles = cols * rows;
    const auto idx = static_cast<std::uint32_t>(code);
    if (idx >= maxTiles)
    {
        return tile;
    }
    const std::uint32_t col = idx % cols;
    const std::uint32_t row = idx / cols;
    tile.pixelX = col * tileSize;
    tile.pixelY = row * tileSize;
    tile.u0 = static_cast<float>(tile.pixelX) / static_cast<float>(atlasW);
    tile.v0 = static_cast<float>(tile.pixelY) / static_cast<float>(atlasH);
    tile.u1 = static_cast<float>(tile.pixelX + tileSize) / static_cast<float>(atlasW);
    tile.v1 = static_cast<float>(tile.pixelY + tileSize) / static_cast<float>(atlasH);
    tile.valid = true;
    return tile;
}
} // namespace

// Native 2-layer guild emblem sprite resolver (emblem.spr, sub_451AC0 / sub_40A960).
GuildEmblemSpriteResolution ResolveGuildEmblemSprites(const std::filesystem::path& assetRoot, std::int32_t backCode,
                                                      std::int32_t markCode, const SprFile* parsedEmblemSpr,
                                                      std::uint32_t tileSize)
{
    GuildEmblemSpriteResolution out{};
    out.spritePath = ResolveSpriteImagePath(assetRoot, "emblem.spr");

    // Default native RF 4.15 emblem.spr dimensions: Frame 0 = 512x256 (back), Frame 1 = 1024x512 (mark).
    std::uint32_t backW = 512u;
    std::uint32_t backH = 256u;
    std::uint32_t markW = 1024u;
    std::uint32_t markH = 512u;

    if (parsedEmblemSpr != nullptr && !parsedEmblemSpr->actions.empty())
    {
        const auto& frames = parsedEmblemSpr->actions[0].frames;
        if (!frames.empty())
        {
            backW = frames[0].xs > 0u ? frames[0].xs : frames[0].xl;
            backH = frames[0].ys > 0u ? frames[0].ys : frames[0].yl;
        }
        if (frames.size() >= 2u)
        {
            markW = frames[1].xs > 0u ? frames[1].xs : frames[1].xl;
            markH = frames[1].ys > 0u ? frames[1].ys : frames[1].yl;
        }
    }

    out.background = BuildEmblemTile(backCode, 0u, backW, backH, tileSize);
    out.mark = BuildEmblemTile(markCode, 1u, markW, markH, tileSize);
    out.valid = out.background.valid || out.mark.valid;
    return out;
}

// Native system/staff.txt parser matching sub_530240 / sub_751970 (RF_Online_415.bin.c:553507).
core::Result<std::vector<LobbyCreditLine>> ParseLobbyCreditsStaffTxt(std::span<const std::uint8_t> bytes)
{
    if (bytes.empty())
    {
        return core::MakeError("LobbyCredits: empty staff.txt");
    }
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    std::vector<LobbyCreditLine> lines;

    bool hasCurrent = false;
    LobbyCreditLine current{};
    const auto flushCurrent = [&]()
    {
        if (hasCurrent)
        {
            lines.push_back(std::move(current));
            current = LobbyCreditLine{};
            hasCurrent = false;
        }
    };

    std::size_t pos = 0;
    while (pos < text.size())
    {
        while (pos < text.size() &&
               (text[pos] == ' ' || text[pos] == '\t' || text[pos] == '\r' || text[pos] == '\n'))
        {
            ++pos;
        }
        if (pos >= text.size())
        {
            break;
        }
        const std::size_t start = pos;
        while (pos < text.size() && text[pos] != ' ' && text[pos] != '\t' && text[pos] != '\r' && text[pos] != '\n')
        {
            ++pos;
        }
        const std::string_view tok = text.substr(start, pos - start);
        if (tok[0] == '#')
        {
            if (tok.size() == 1u)
            {
                flushCurrent();
                lines.push_back(LobbyCreditLine{-1, {}});
            }
            else
            {
                flushCurrent();
                const char styleChar = tok[1];
                current.style = (styleChar >= '0' && styleChar <= '9') ? static_cast<std::int32_t>(styleChar - '0') : 0;
                current.text.assign(tok.substr(2u));
                for (char& ch : current.text)
                {
                    if (ch == '_')
                    {
                        ch = ' ';
                    }
                }
                hasCurrent = true;
            }
        }
        else
        {
            if (!hasCurrent)
            {
                current.style = 0;
                hasCurrent = true;
            }
            if (!current.text.empty())
            {
                current.text.push_back(' ');
            }
            current.text.append(tok);
        }
    }
    flushCurrent();

    if (lines.empty())
    {
        return core::MakeError("LobbyCredits: no credit lines parsed");
    }
    return lines;
}

// Native lobby credits bundle loader matching sub_751970 (system/staff.txt + lobby.cam c_ex01/c_ex02).
core::Result<LobbyCreditsBundle> LoadLobbyCreditsBundle(const std::filesystem::path& assetRoot, bool usePrimaryCamera)
{
    const auto staffBytes = core::ReadFile(assetRoot / "system" / "staff.txt");
    if (!staffBytes)
    {
        return staffBytes.GetError();
    }
    auto lines = ParseLobbyCreditsStaffTxt(staffBytes.Value());
    if (!lines)
    {
        return lines.GetError();
    }

    LobbyCreditsBundle bundle{};
    bundle.lines = std::move(lines).TakeValue();
    bundle.cameraName = usePrimaryCamera ? "c_ex01" : "c_ex02";
    bundle.fadeSpeed = 0.15f;

    const auto camBytes = core::ReadFile(assetRoot / "Map" / "lobby" / "lobby.cam");
    if (camBytes)
    {
        auto cam = ParseCam(camBytes.Value());
        if (cam)
        {
            bundle.cameraFile = std::move(cam).TakeValue();
            bundle.cameraIndex = FindCamTrackIndexByName(bundle.cameraFile, bundle.cameraName);
            bundle.hasCamera = (bundle.cameraIndex >= 0);
        }
    }
    return bundle;
}

namespace
{
core::Vec3 Cross3(const core::Vec3& a, const core::Vec3& b) noexcept
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

float Dot3(const core::Vec3& a, const core::Vec3& b) noexcept
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

core::Vec3 Normalize3(const core::Vec3& v) noexcept
{
    const float lenSq = Dot3(v, v);
    if (lenSq <= 1e-12f)
    {
        return {0.0f, 1.0f, 0.0f};
    }
    const float inv = 1.0f / std::sqrt(lenSq);
    return {v.x * inv, v.y * inv, v.z * inv};
}

bool RayIntersectsAabb(const core::Vec3& origin, const core::Vec3& dir, const std::array<std::int16_t, 3>& bbMin,
                       const std::array<std::int16_t, 3>& bbMax, float maxDist) noexcept
{
    float tMin = 0.0f;
    float tMax = maxDist;
    const std::array<float, 3> o{origin.x, origin.y, origin.z};
    const std::array<float, 3> d{dir.x, dir.y, dir.z};
    const std::array<float, 3> lo{static_cast<float>((std::min)(bbMin[0], bbMax[0])) - 1.0f,
                                  static_cast<float>((std::min)(bbMin[1], bbMax[1])) - 1.0f,
                                  static_cast<float>((std::min)(bbMin[2], bbMax[2])) - 1.0f};
    const std::array<float, 3> hi{static_cast<float>((std::max)(bbMin[0], bbMax[0])) + 1.0f,
                                  static_cast<float>((std::max)(bbMin[1], bbMax[1])) + 1.0f,
                                  static_cast<float>((std::max)(bbMin[2], bbMax[2])) + 1.0f};
    for (std::size_t axis = 0; axis < 3u; ++axis)
    {
        if (std::fabs(d[axis]) <= 1e-7f)
        {
            if (o[axis] < lo[axis] || o[axis] > hi[axis])
            {
                return false;
            }
            continue;
        }
        const float invD = 1.0f / d[axis];
        float t0 = (lo[axis] - o[axis]) * invD;
        float t1 = (hi[axis] - o[axis]) * invD;
        if (t0 > t1)
        {
            std::swap(t0, t1);
        }
        tMin = (std::max)(tMin, t0);
        tMax = (std::min)(tMax, t1);
        if (tMax < tMin)
        {
            return false;
        }
    }
    return true;
}

bool RayIntersectsTriangle(const core::Vec3& origin, const core::Vec3& dir, const core::Vec3& v0, const core::Vec3& v1,
                           const core::Vec3& v2, float maxDist, float& outT, core::Vec3& outNormal) noexcept
{
    const core::Vec3 e1{v1.x - v0.x, v1.y - v0.y, v1.z - v0.z};
    const core::Vec3 e2{v2.x - v0.x, v2.y - v0.y, v2.z - v0.z};
    const core::Vec3 h = Cross3(dir, e2);
    const float a = Dot3(e1, h);
    if (std::fabs(a) <= 1e-6f)
    {
        return false;
    }
    const float f = 1.0f / a;
    const core::Vec3 s{origin.x - v0.x, origin.y - v0.y, origin.z - v0.z};
    const float u = f * Dot3(s, h);
    if (u < -1e-4f || u > 1.0001f)
    {
        return false;
    }
    const core::Vec3 q = Cross3(s, e1);
    const float v = f * Dot3(dir, q);
    if (v < -1e-4f || u + v > 1.0001f)
    {
        return false;
    }
    const float t = f * Dot3(e2, q);
    if (t < 0.0f || t > maxDist)
    {
        return false;
    }
    outT = t;
    outNormal = Normalize3(Cross3(e1, e2));
    return true;
}

bool RayIntersectsSphere(const core::Vec3& origin, const core::Vec3& dir, const core::Vec3& center, float radius,
                         float maxDist, float& outT) noexcept
{
    const core::Vec3 oc{origin.x - center.x, origin.y - center.y, origin.z - center.z};
    const float b = Dot3(oc, dir);
    const float c = Dot3(oc, oc) - radius * radius;
    const float disc = b * b - c;
    if (disc < 0.0f)
    {
        return false;
    }
    const float sqrtDisc = std::sqrt(disc);
    float t = -b - sqrtDisc;
    if (t < 0.0f)
    {
        t = -b + sqrtDisc;
        if (t < 0.0f)
        {
            return false;
        }
        t = 0.0f; // Origin inside sphere
    }
    if (t > maxDist)
    {
        return false;
    }
    outT = t;
    return true;
}

bool UnprojectClip(const core::Mat4& invViewProj, float ndcX, float ndcY, float ndcZ, core::Vec3& out) noexcept
{
    const float x = ndcX * invViewProj.m[0] + ndcY * invViewProj.m[4] + ndcZ * invViewProj.m[8] + invViewProj.m[12];
    const float y = ndcX * invViewProj.m[1] + ndcY * invViewProj.m[5] + ndcZ * invViewProj.m[9] + invViewProj.m[13];
    const float z = ndcX * invViewProj.m[2] + ndcY * invViewProj.m[6] + ndcZ * invViewProj.m[10] + invViewProj.m[14];
    const float w = ndcX * invViewProj.m[3] + ndcY * invViewProj.m[7] + ndcZ * invViewProj.m[11] + invViewProj.m[15];
    if (std::fabs(w) <= 1e-7f)
    {
        return false;
    }
    const float invW = 1.0f / w;
    out = {x * invW, y * invW, z * invW};
    return std::isfinite(out.x) && std::isfinite(out.y) && std::isfinite(out.z);
}
} // namespace

// Native CLevel::sub_8D0410 screen unproject helper (RF_Online_415.bin.c:749332).
bool BuildScreenPickRay(float screenX, float screenY, float viewportW, float viewportH, const core::Mat4& invViewProj,
                        core::Vec3& outOrigin, core::Vec3& outDir) noexcept
{
    if (viewportW <= 1e-3f || viewportH <= 1e-3f)
    {
        return false;
    }
    const float ndcX = (2.0f * screenX / viewportW) - 1.0f;
    const float ndcY = 1.0f - (2.0f * screenY / viewportH);
    core::Vec3 nearPt{};
    core::Vec3 farPt{};
    if (!UnprojectClip(invViewProj, ndcX, ndcY, 0.0f, nearPt) ||
        !UnprojectClip(invViewProj, ndcX, ndcY, 1.0f, farPt))
    {
        return false;
    }
    const core::Vec3 delta{farPt.x - nearPt.x, farPt.y - nearPt.y, farPt.z - nearPt.z};
    if (Dot3(delta, delta) <= 1e-10f)
    {
        return false;
    }
    outOrigin = nearPt;
    outDir = Normalize3(delta);
    return true;
}

// Secondary terrain & portal 3D raycast matching native CLevel::sub_8D0410 (RF_Online_415.bin.c:749332).
TerrainPortalRaycastHit RaycastTerrainAndPortals(const BspFile& bsp, const core::Vec3& rayOrigin,
                                                 const core::Vec3& rayDir, float maxDistance,
                                                 std::span<const LevelDummyEntry> portalDummies,
                                                 float portalRadius) noexcept
{
    TerrainPortalRaycastHit best{};
    const float dirLenSq = Dot3(rayDir, rayDir);
    if (dirLenSq <= 1e-12f || maxDistance <= 0.0f)
    {
        return best;
    }
    const core::Vec3 dir = Normalize3(rayDir);
    float bestDist = maxDistance;

    // 1. Test optional portal dummy spheres first (so close portal clicks take priority over ground behind them).
    if (portalRadius > 0.0f)
    {
        for (std::size_t i = 0; i < portalDummies.size(); ++i)
        {
            const LevelDummyEntry& d = portalDummies[i];
            float t = 0.0f;
            if (RayIntersectsSphere(rayOrigin, dir, d.pos, portalRadius, bestDist, t))
            {
                bestDist = t;
                best.kind = RaycastHitKind::Portal;
                best.distance = t;
                best.hitPoint = {rayOrigin.x + dir.x * t, rayOrigin.y + dir.y * t, rayOrigin.z + dir.z * t};
                best.hitNormal = Normalize3({best.hitPoint.x - d.pos.x, best.hitPoint.y - d.pos.y,
                                             best.hitPoint.z - d.pos.z});
                best.portalIndex = i;
                best.portalName = d.name;
            }
        }
    }

    // 2. Test .BSP material groups filtered by AABB against ray.
    if (!bsp.fVertices.empty())
    {
        for (std::size_t mgIdx = 0; mgIdx < bsp.matGroups.size(); ++mgIdx)
        {
            const BspMatGroup& mg = bsp.matGroups[mgIdx];
            if (!RayIntersectsAabb(rayOrigin, dir, mg.bbMin, mg.bbMax, bestDist))
            {
                continue;
            }
            const std::size_t faceStart = mg.faceStartId;
            const std::size_t faceEnd = (std::min)(faceStart + static_cast<std::size_t>(mg.faceNum), bsp.faceIds.size());
            for (std::size_t f = faceStart; f < faceEnd; ++f)
            {
                const std::uint32_t faceId = bsp.faceIds[f];
                if (faceId >= bsp.faces.size())
                {
                    continue;
                }
                const BspFace& face = bsp.faces[faceId];
                if (face.vertexCount < 3u || face.vertexStartId + static_cast<std::size_t>(face.vertexCount) > bsp.vertexIds.size())
                {
                    continue;
                }
                const std::uint32_t i0 = bsp.vertexIds[face.vertexStartId];
                if (i0 >= bsp.fVertices.size())
                {
                    continue;
                }
                const core::Vec3& v0 = bsp.fVertices[i0];
                for (std::uint16_t k = 1u; k + 1u < face.vertexCount; ++k)
                {
                    const std::uint32_t i1 = bsp.vertexIds[face.vertexStartId + k];
                    const std::uint32_t i2 = bsp.vertexIds[face.vertexStartId + k + 1u];
                    if (i1 >= bsp.fVertices.size() || i2 >= bsp.fVertices.size())
                    {
                        continue;
                    }
                    float t = 0.0f;
                    core::Vec3 n{};
                    if (RayIntersectsTriangle(rayOrigin, dir, v0, bsp.fVertices[i1], bsp.fVertices[i2], bestDist, t, n))
                    {
                        bestDist = t;
                        best.kind = RaycastHitKind::Terrain;
                        best.distance = t;
                        best.hitPoint = {rayOrigin.x + dir.x * t, rayOrigin.y + dir.y * t, rayOrigin.z + dir.z * t};
                        best.hitNormal = n;
                        best.matGroupIndex = static_cast<std::uint16_t>(mgIdx);
                        best.materialId = mg.mtlId;
                        best.portalName = {};
                    }
                }
            }
        }
    }

    return best;
}
} // namespace synaptix::assets
