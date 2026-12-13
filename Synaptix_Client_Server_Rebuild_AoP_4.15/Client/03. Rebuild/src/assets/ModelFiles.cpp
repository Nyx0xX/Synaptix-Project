#include "assets/ModelFiles.h"

#include "assets/RfsArchive.h"
#include "core/ByteReader.h"
#include "core/File.h"
#include "core/Text.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <fstream>
#include <type_traits>

namespace synaptix::assets
{
namespace
{
std::string Fixed(std::span<const std::uint8_t> field)
{
    const void* nul = std::memchr(field.data(), 0, field.size());
    const std::size_t length = nul != nullptr ? static_cast<std::size_t>(static_cast<const std::uint8_t*>(nul) - field.data()) : field.size();
    return std::string(reinterpret_cast<const char*>(field.data()), length);
}

float F32(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept
{
    float value = 0.0f;
    std::memcpy(&value, bytes.data() + offset, 4);
    return value;
}

std::uint32_t U32(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept
{
    std::uint32_t value = 0;
    std::memcpy(&value, bytes.data() + offset, 4);
    return value;
}

std::uint16_t U16(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept
{
    std::uint16_t value = 0;
    std::memcpy(&value, bytes.data() + offset, 2);
    return value;
}

core::Vec3 Vec(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept
{
    return core::Vec3{F32(bytes, offset), F32(bytes, offset + 4), F32(bytes, offset + 8)};
}

bool IsNoBone(std::string_view name) noexcept
{
    return name.empty() || name == "NULL";
}

void NormalizeSkinnedVertexWeights(SkinnedVertex& v, bool deriveFourthWeight) noexcept
{
    const std::size_t explicitCount = deriveFourthWeight ? 3u : 4u;
    float sum = 0.0f;
    for (std::size_t j = 0; j < explicitCount; ++j)
    {
        if (!std::isfinite(v.weight[j]) || v.weight[j] < 0.0f)
        {
            v.weight[j] = 0.0f;
        }
        sum += v.weight[j];
    }
    if (deriveFourthWeight)
    {
        v.weight[3] = (sum < 1.0f - 1e-5f) ? (1.0f - sum) : 0.0f;
        sum += v.weight[3];
    }
    if (sum > 1e-6f)
    {
        if (std::fabs(sum - 1.0f) > 1e-5f)
        {
            const float inv = 1.0f / sum;
            for (std::size_t j = 0; j < 4u; ++j)
            {
                v.weight[j] *= inv;
            }
        }
    }
    else
    {
        v.weight = {1.0f, 0.0f, 0.0f, 0.0f};
    }
}

bool ReadRecord(core::ByteReader& reader, ObjectRecord& out)
{
    const std::span<const std::uint8_t> r = reader.ReadBytes(kObjectRecordBytes);
    if (reader.Failed())
    {
        return false;
    }
    out.name = Fixed(r.subspan(0, 100));
    out.parentName = Fixed(r.subspan(100, 100));
    std::memcpy(out.worldMatrix.data(), r.data() + 200, 64);
    std::memcpy(out.localMatrix.data(), r.data() + 264, 64);
    std::memcpy(out.thirdMatrix.data(), r.data() + 328, 64);
    out.vertexCount = U16(r, 392);
    out.triangleCount = U16(r, 394);
    out.weightCount = U16(r, 396);
    out.texturePath = Fixed(r.subspan(398, 100));
    out.effectPath = Fixed(r.subspan(498, 100));
    out.boundsMax = Vec(r, 598);
    out.boundsMin = Vec(r, 610);
    out.weightFlag = U32(r, 642);
    return true;
}

struct LegacyGeometry
{
    std::span<const std::uint8_t> vertices;
    std::span<const std::uint8_t> faces;
    std::vector<std::string> dictionary;
    std::span<const std::uint8_t> weights; // compact (40) or expanded (424) records
    bool compact = false;
};

core::Result<LegacyGeometry> ReadLegacyGeometry(core::ByteReader& reader, const ObjectRecord& record, std::size_t object)
{
    LegacyGeometry g;
    g.vertices = reader.ReadArrayBytes(record.vertexCount, kLegacyVertexBytes);
    g.faces = reader.ReadArrayBytes(record.triangleCount, kLegacyFaceBytes);
    if (record.weightFlag != 0)
    {
        const std::uint32_t dictCount = reader.ReadOr<std::uint32_t>();
        if (dictCount != 0)
        {
            const std::span<const std::uint8_t> names = reader.ReadArrayBytes(dictCount, 100);
            for (std::uint32_t i = 0; !reader.Failed() && i < dictCount; ++i)
            {
                g.dictionary.push_back(Fixed(names.subspan(static_cast<std::size_t>(i) * 100, 100)));
            }
            g.weights = reader.ReadArrayBytes(record.weightCount, kCompactWeightBytes);
            g.compact = true;
        }
    }
    else
    {
        g.weights = reader.ReadArrayBytes(record.weightCount, kExpandedWeightBytes);
    }
    if (reader.Failed())
    {
        return core::MakeError(std::format("object {} '{}': geometry runs past the end of the file", object, record.name));
    }
    return g;
}

core::Result<void> RequireEnd(const core::ByteReader& reader, const char* kind)
{
    if (reader.Remaining() != 0)
    {
        return core::MakeError(std::format("{}: {} bytes left after offset {}", kind, reader.Remaining(), reader.Position()));
    }
    return {};
}

std::uint16_t InternName(std::vector<std::string>& names, std::string_view name)
{
    for (std::size_t i = 0; i < names.size(); ++i)
    {
        if (names[i] == name)
        {
            return static_cast<std::uint16_t>(i);
        }
    }
    names.emplace_back(name);
    return static_cast<std::uint16_t>(names.size() - 1);
}

core::Result<void> BuildLegacyObject(const LegacyGeometry& g, MeshObject& object, std::size_t index)
{
    const ObjectRecord& r = object.record;
    struct Skin
    {
        std::array<std::uint16_t, 4> bone{};
        std::array<float, 4> weight{};
        bool present = false;
    };
    std::vector<Skin> skin(r.vertexCount);
    const std::size_t stride = g.compact ? kCompactWeightBytes : kExpandedWeightBytes;
    const std::size_t weightRecords = g.weights.size() / stride;
    if (g.compact)
    {
        object.boneNames = g.dictionary;
    }
    for (std::size_t w = 0; w < weightRecords; ++w)
    {
        const std::span<const std::uint8_t> rec = g.weights.subspan(w * stride, stride);
        const std::uint32_t vertex = U32(rec, 0);
        const std::uint32_t influences = U32(rec, 4);
        if (vertex >= r.vertexCount || influences > 4)
        {
            return core::MakeError(std::format("object {} '{}': weight record {} has vertex {} / influence count {} out of range",
                                               index, r.name, w, vertex, influences));
        }
        Skin& s = skin[vertex];
        s.present = true;
        for (std::uint32_t j = 0; j < influences; ++j)
        {
            const float weight = F32(rec, g.compact ? 24 + 4 * j : 408 + 4 * j);
            if (g.compact)
            {
                const auto bone = static_cast<std::int32_t>(U32(rec, 8 + 4 * j));
                if (bone < 0 || static_cast<std::size_t>(bone) >= g.dictionary.size())
                {
                    return core::MakeError(std::format("object {} '{}': weight record {} bone index {} outside the {}-name dictionary",
                                                       index, r.name, w, bone, g.dictionary.size()));
                }
                s.bone[j] = static_cast<std::uint16_t>(bone);
            }
            else
            {
                const std::string name = Fixed(rec.subspan(8 + 100 * j, 100));
                if (IsNoBone(name))
                {
                    if (weight != 0.0f)
                    {
                        ++object.invalidInfluenceCount;
                    }
                    continue;
                }
                s.bone[j] = InternName(object.boneNames, name);
            }
            s.weight[j] = weight;
        }
    }
    object.skinned = r.weightCount != 0;
    if (object.skinned)
    {
        for (const Skin& s : skin)
        {
            object.unweightedVertexCount += s.present ? 0u : 1u;
        }
    }
    object.vertices.reserve(static_cast<std::size_t>(r.triangleCount) * 3);
    object.indices.reserve(static_cast<std::size_t>(r.triangleCount) * 3);
    for (std::size_t f = 0; f < r.triangleCount; ++f)
    {
        const std::span<const std::uint8_t> face = g.faces.subspan(f * kLegacyFaceBytes, kLegacyFaceBytes);
        for (std::size_t c = 0; c < 3; ++c)
        {
            const std::uint32_t base = U32(face, 4 * c);
            if (base >= r.vertexCount)
            {
                return core::MakeError(std::format("object {} '{}': triangle {} uses vertex {} of {}", index, r.name, f, base, r.vertexCount));
            }
            SkinnedVertex v;
            v.position = Vec(g.vertices, base * kLegacyVertexBytes);
            v.normal = Vec(face, 12 + 12 * c);
            v.u = F32(face, 48 + 12 * c);
            v.v = F32(face, 52 + 12 * c);
            v.bone = skin[base].bone;
            v.weight = skin[base].weight;
            if (object.skinned)
            {
                NormalizeSkinnedVertexWeights(v, false);
            }
            object.indices.push_back(static_cast<std::uint32_t>(object.vertices.size()));
            object.vertices.push_back(v);
        }
    }
    return {};
}

core::Result<void> ReadMesh08Object(core::ByteReader& reader, MeshObject& object, std::size_t index)
{
    const ObjectRecord& r = object.record;
    const std::uint16_t vertexCount = reader.ReadOr<std::uint16_t>();
    const std::span<const std::uint8_t> vertices = reader.ReadArrayBytes(vertexCount, kMesh08VertexBytes);
    const std::uint16_t indexCount = reader.ReadOr<std::uint16_t>();
    const std::span<const std::uint8_t> indices = reader.ReadArrayBytes(indexCount, 2);
    const std::uint16_t groupCount = reader.ReadOr<std::uint16_t>();
    const std::span<const std::uint8_t> groups = reader.ReadArrayBytes(groupCount, kMesh08GroupBytes);
    if (reader.Failed())
    {
        return core::MakeError(std::format("MESH08 object {} '{}': arrays run past the end of the file", index, r.name));
    }
    if (indexCount % 3 != 0)
    {
        return core::MakeError(std::format("MESH08 object {} '{}': index count {} is not a multiple of 3", index, r.name, indexCount));
    }
    for (std::size_t gi = 0; gi < groupCount; ++gi)
    {
        const std::span<const std::uint8_t> group = groups.subspan(gi * kMesh08GroupBytes, kMesh08GroupBytes);
        const std::uint32_t names = U32(group, 0);
        if (names > 4)
        {
            return core::MakeError(std::format("MESH08 object {} '{}': group {} names {} bones (limit 4)", index, r.name, gi, names));
        }
        for (std::uint32_t n = 0; n < names; ++n)
        {
            (void)InternName(object.boneNames, Fixed(group.subspan(4 + 100 * n, 100)));
        }
    }
    object.skinned = r.weightCount != 0;
    object.vertices.resize(vertexCount);
    for (std::size_t i = 0; i < vertexCount; ++i)
    {
        const std::span<const std::uint8_t> src = vertices.subspan(i * kMesh08VertexBytes, kMesh08VertexBytes);
        SkinnedVertex& v = object.vertices[i];
        v.position = Vec(src, 0);
        v.normal = Vec(src, 32);
        v.u = F32(src, 44);
        v.v = F32(src, 48);
        if (!object.skinned)
        {
            continue;
        }
        for (std::size_t j = 0; j < 3; ++j)
        {
            v.weight[j] = F32(src, 12 + 4 * j);
        }
        NormalizeSkinnedVertexWeights(v, true);
        for (std::size_t j = 0; j < 4; ++j)
        {
            v.bone[j] = U16(src, 24 + 2 * j);
            if (v.weight[j] > 0.0f && v.bone[j] >= object.boneNames.size())
            {
                ++object.invalidInfluenceCount;
            }
        }
    }
    object.indices.resize(indexCount);
    for (std::size_t i = 0; i < indexCount; ++i)
    {
        object.indices[i] = U16(indices, 2 * i);
        if (object.indices[i] >= vertexCount)
        {
            return core::MakeError(std::format("MESH08 object {} '{}': index {} = {} outside {} vertices", index, r.name, i, object.indices[i], vertexCount));
        }
    }
    return {};
}
} // namespace

core::Result<Skeleton> ParseSkeleton(std::span<const std::uint8_t> file)
{
    core::ByteReader reader(file);
    const std::uint16_t count = reader.ReadOr<std::uint16_t>();
    if (reader.Failed())
    {
        return core::MakeError("BN: file shorter than the bone count");
    }
    Skeleton skeleton;
    skeleton.bones.resize(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        Bone& bone = skeleton.bones[i];
        if (!ReadRecord(reader, bone.record))
        {
            return core::MakeError(std::format("BN: bone {} record runs past the end of the file", i));
        }
        core::Result<LegacyGeometry> geometry = ReadLegacyGeometry(reader, bone.record, i);
        if (!geometry)
        {
            return core::MakeError("BN: " + geometry.GetError().message);
        }
    }
    if (auto end = RequireEnd(reader, "BN"); !end)
    {
        return end.GetError();
    }
    for (Bone& bone : skeleton.bones)
    {
        if (IsNoBone(bone.record.parentName))
        {
            continue;
        }
        for (std::size_t j = 0; j < skeleton.bones.size(); ++j)
        {
            if (skeleton.bones[j].record.name == bone.record.parentName)
            {
                bone.parent = static_cast<std::int32_t>(j);
                break;
            }
        }
        skeleton.unresolvedParentCount += bone.parent < 0 ? 1u : 0u;
    }
    return skeleton;
}

core::Result<BoundingBoxFile> ParseBbx(std::span<const std::uint8_t> file)
{
    if (file.size() != 280)
    {
        return core::MakeError(std::format("BBX: {} bytes, expected 280", file.size()));
    }
    BoundingBoxFile box;
    box.name = Fixed(file.subspan(0, 256));
    box.max = Vec(file, 256);
    box.min = Vec(file, 268);
    return box;
}

core::Result<MeshFile> ParseMesh(std::span<const std::uint8_t> file)
{
    MeshFile mesh;
    core::ByteReader reader(file);
    mesh.mesh08 = file.size() >= 6 && std::memcmp(file.data(), "MESH08", 6) == 0;
    if (mesh.mesh08)
    {
        (void)reader.Skip(6);
    }
    const std::uint16_t count = reader.ReadOr<std::uint16_t>();
    if (reader.Failed() || count == 0)
    {
        return core::MakeError(std::string(kEmptyMeshError) + (reader.Failed() ? ": no object count" : ": object count 0"));
    }
    mesh.objects.resize(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        MeshObject& object = mesh.objects[i];
        if (!ReadRecord(reader, object.record))
        {
            return core::MakeError(std::format("MSH: object {} record runs past the end of the file", i));
        }
        core::Result<void> built = [&]() -> core::Result<void>
        {
            if (mesh.mesh08)
            {
                return ReadMesh08Object(reader, object, i);
            }
            core::Result<LegacyGeometry> geometry = ReadLegacyGeometry(reader, object.record, i);
            if (!geometry)
            {
                return geometry.GetError();
            }
            return BuildLegacyObject(geometry.Value(), object, i);
        }();
        if (!built)
        {
            return core::MakeError("MSH: " + built.GetError().message);
        }
    }
    if (auto end = RequireEnd(reader, "MSH"); !end)
    {
        return end.GetError();
    }
    return mesh;
}

core::Result<AnimationFile> ParseAnimation(std::span<const std::uint8_t> file)
{
    if (file.size() >= 12 && std::memcmp(file.data(), "RIFF", 4) == 0 && std::memcmp(file.data() + 8, "ACON", 4) == 0)
    {
        return core::MakeError(std::string(kCursorAnimationError) + " (RIFF/ACON)");
    }
    core::ByteReader reader(file);
    AnimationFile animation;
    animation.storedTrackCount = reader.ReadOr<std::uint16_t>();
    if (reader.Failed())
    {
        return core::MakeError("ANI: file shorter than the track count");
    }
    animation.tracks.resize(animation.storedTrackCount);
    for (std::size_t i = 0; i < animation.tracks.size(); ++i)
    {
        AnimationTrack& track = animation.tracks[i];
        const std::span<const std::uint8_t> header = reader.ReadBytes(140);
        if (reader.Failed())
        {
            return core::MakeError(std::format("ANI: track {} header runs past the end of the file", i));
        }
        track.name = Fixed(header.subspan(0, 100));
        track.bindGate = U16(header, 100);
        track.maxTick = U16(header, 102);
        std::memcpy(track.reserved.data(), header.data() + 104, 36);
        const auto readKeys = [&](auto& keys)
        {
            using Key = typename std::remove_reference_t<decltype(keys)>::value_type;
            const std::uint16_t n = reader.ReadOr<std::uint16_t>();
            const std::span<const std::uint8_t> bytes = reader.ReadArrayBytes(n, sizeof(Key));
            if (!reader.Failed() && n != 0)
            {
                keys.resize(n);
                std::memcpy(keys.data(), bytes.data(), bytes.size());
            }
        };
        readKeys(track.rotation);
        readKeys(track.position);
        readKeys(track.scale);
        readKeys(track.alpha);
        if (reader.Failed())
        {
            return core::MakeError(std::format("ANI: track {} '{}' keys run past the end of the file", i, track.name));
        }
    }
    if (auto end = RequireEnd(reader, "ANI"); !end)
    {
        return end.GetError();
    }
    return animation;
}

std::string_view PlayerSkeletonFilenameForRace(std::uint8_t raceSexCode) noexcept
{
    switch (raceSexCode)
    {
    case 0u:
        return "BELMALE.BN";
    case 1u:
        return "BELFEMALE.BN";
    case 2u:
        return "CORMALE.BN";
    case 3u:
        return "CORFEMALE.BN";
    case 4u:
        return "ACCRETIA.BN";
    default:
        return "BELMALE.BN";
    }
}

ResolvedAssetLocation ResolveCharacterOrMountAsset(const std::filesystem::path& assetRoot, std::string_view relativeDir,
                                                   std::string_view fileName)
{
    ResolvedAssetLocation out{};
    if (assetRoot.empty() || fileName.empty())
    {
        return out;
    }

    std::string dir(relativeDir);
    std::replace(dir.begin(), dir.end(), '\\', '/');
    while (dir.starts_with("./"))
    {
        dir.erase(0, 2);
    }
    while (!dir.empty() && dir.front() == '/')
    {
        dir.erase(0, 1);
    }

    const std::filesystem::path folder = dir.empty() ? assetRoot : (assetRoot / dir);
    std::error_code ec;

    // 1. Loose file check first (matches native priority).
    const std::filesystem::path loosePath = folder / std::string(fileName);
    if (std::filesystem::is_regular_file(loosePath, ec) && !ec)
    {
        out.found = true;
        out.fromArchive = false;
        out.filePath = loosePath;
        return out;
    }

    if (!std::filesystem::is_directory(folder, ec) || ec)
    {
        return out;
    }

    // 2. Build ordered .RFS search list: RFSINFO.DAT entries first (native sub_91FDE0), then remaining .RFS files.
    std::vector<std::filesystem::path> archivePaths;
    if (std::ifstream rfsInfo(folder / "RFSINFO.DAT"); rfsInfo)
    {
        for (std::string archiveName; rfsInfo >> archiveName;)
        {
            const std::filesystem::path p = folder / archiveName;
            if (std::filesystem::is_regular_file(p, ec) && !ec)
            {
                archivePaths.push_back(p);
            }
        }
    }

    std::vector<std::filesystem::path> extraArchives;
    for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
    {
        if (!it->is_regular_file(ec) || ec)
        {
            continue;
        }
        if (!core::EqualsIgnoreCaseAscii(it->path().extension().string(), ".rfs"))
        {
            continue;
        }
        const std::string lowerName = core::ToLowerAscii(it->path().filename().string());
        const bool alreadyListed = std::any_of(archivePaths.begin(), archivePaths.end(),
                                               [&](const std::filesystem::path& p)
                                               { return core::ToLowerAscii(p.filename().string()) == lowerName; });
        if (!alreadyListed)
        {
            extraArchives.push_back(it->path());
        }
    }
    std::sort(extraArchives.begin(), extraArchives.end());
    archivePaths.insert(archivePaths.end(), extraArchives.begin(), extraArchives.end());

    for (const std::filesystem::path& archivePath : archivePaths)
    {
        const auto archive = RfsArchive::Open(archivePath);
        if (!archive)
        {
            continue;
        }
        if (const auto idx = archive.Value().Find(fileName); idx.has_value())
        {
            out.found = true;
            out.fromArchive = true;
            out.filePath = archivePath;
            out.archiveEntryName = std::string(archive.Value().Entry(*idx).name);
            return out;
        }
    }
    return out;
}

core::Result<std::vector<std::uint8_t>> LoadResolvedAssetBytes(const ResolvedAssetLocation& location)
{
    if (!location.found || location.filePath.empty())
    {
        return core::MakeError("LoadResolvedAssetBytes: location was not found");
    }
    if (!location.fromArchive)
    {
        return core::ReadFile(location.filePath);
    }
    const auto archive = RfsArchive::Open(location.filePath);
    if (!archive)
    {
        return archive.GetError();
    }
    const std::optional<std::size_t> idx = archive.Value().Find(location.archiveEntryName);
    if (!idx.has_value())
    {
        return core::MakeError(
            std::format("LoadResolvedAssetBytes: '{}' missing from '{}'", location.archiveEntryName,
                        location.filePath.filename().string()));
    }
    const std::span<const std::uint8_t> data = archive.Value().Data(*idx);
    return std::vector<std::uint8_t>(data.begin(), data.end());
}
} // namespace synaptix::assets
