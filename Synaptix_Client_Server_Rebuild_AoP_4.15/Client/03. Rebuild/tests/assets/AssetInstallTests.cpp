#include "TestHarness.h"

#include "assets/DdsFile.h"
#include "assets/EffectTimelineEvaluator.h"
#include "assets/MapFiles.h"
#include "assets/MiscAssets.h"
#include "assets/ModelFiles.h"
#include "assets/MstMaterialParser.h"
#include "assets/RfsArchive.h"
#include "assets/SkeletalPose.h"
#include "core/File.h"
#include "data/ResourceTable.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <format>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

using namespace synaptix;
using namespace synaptix::assets;

namespace
{
std::string Lower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::vector<std::filesystem::path> FilesWithExtension(const std::filesystem::path& root, const std::set<std::string>& extensions)
{
    std::vector<std::filesystem::path> files;
    std::error_code error;
    for (std::filesystem::recursive_directory_iterator it(root, error), end; !error && it != end; it.increment(error))
    {
        if (it->is_regular_file(error) && extensions.contains(Lower(it->path().extension().string())))
        {
            files.push_back(it->path());
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

enum class Kind
{
    Mesh,
    Animation,
    Texture,
    Other
};

Kind KindOfName(std::string_view name)
{
    const std::string lower = Lower(std::string(name));
    const auto ends = [&](const char* suffix) { return lower.ends_with(suffix); };
    if (ends(".msh"))
    {
        return Kind::Mesh;
    }
    if (ends(".ani"))
    {
        return Kind::Animation;
    }
    if (ends(".rft") || ends(".dds"))
    {
        return Kind::Texture;
    }
    return Kind::Other;
}

// Entries whose name has no recognised extension are identified by body (R-XREF-01 #6).
Kind KindOfEntry(const RfsArchive& archive, std::size_t index)
{
    const RfsEntry entry = archive.Entry(index);
    const Kind byName = entry.nameTruncated ? Kind::Other : KindOfName(entry.name);
    if (byName != Kind::Other)
    {
        return byName;
    }
    const std::span<const std::uint8_t> data = archive.Data(index);
    if (data.size() >= 6 && std::memcmp(data.data(), "MESH08", 6) == 0)
    {
        return Kind::Mesh;
    }
    return ParseAnimation(data).Ok() ? Kind::Animation : Kind::Other;
}

std::string Rel(const std::filesystem::path& file, const std::filesystem::path& root)
{
    return std::filesystem::relative(file, root).generic_string();
}

template <class Visit>
void ForEachArchiveEntry(const std::filesystem::path& root, Kind kind, Visit visit)
{
    for (const std::filesystem::path& file : FilesWithExtension(root, {".rfs"}))
    {
        const auto archive = RfsArchive::Open(file);
        if (!archive)
        {
            continue;
        }
        for (std::size_t i = 0; i < archive.Value().EntryCount(); ++i)
        {
            if (KindOfEntry(archive.Value(), i) == kind)
            {
                visit(Rel(file, root) + "::" + std::string(archive.Value().Entry(i).name), archive.Value().Data(i));
            }
        }
    }
}
} // namespace

SYN_TEST(AssetInstall, EveryRfsOpens)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path root = *ctx.AssetRoot();
    std::size_t archives = 0, entries = 0, truncated = 0, failures = 0;
    std::map<Kind, std::size_t> kinds;
    for (const std::filesystem::path& file : FilesWithExtension(root, {".rfs"}))
    {
        const auto archive = RfsArchive::Open(file);
        if (!archive)
        {
            ++failures;
            ctx.Note("OPEN FAILED: " + archive.GetError().message);
            continue;
        }
        ++archives;
        for (std::size_t i = 0; i < archive.Value().EntryCount(); ++i)
        {
            ++entries;
            const RfsEntry entry = archive.Value().Entry(i);
            if (entry.nameTruncated)
            {
                ++truncated;
            }
            ++kinds[KindOfEntry(archive.Value(), i)];
        }
    }
    ctx.Note(std::format("archives {}, entries {} (mesh {}, animation {}, texture {}, other {}), names with non-printable bytes {}",
                         archives, entries, kinds[Kind::Mesh], kinds[Kind::Animation], kinds[Kind::Texture], kinds[Kind::Other], truncated));
    SYN_CHECK_EQ(failures, std::size_t(0));
    SYN_CHECK(archives > 0);
}

SYN_TEST(AssetInstall, EverySkeletonAndBbxParses)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path root = *ctx.AssetRoot();
    std::size_t files = 0, bones = 0, maxBones = 0, unresolved = 0, compactFlag = 0;
    std::vector<std::string> failures;
    for (const std::filesystem::path& file : FilesWithExtension(root, {".bn"}))
    {
        ++files;
        const auto bytes = core::ReadFile(file);
        const auto skeleton = bytes ? ParseSkeleton(bytes.Value()) : core::Result<Skeleton>(bytes.GetError());
        if (!skeleton)
        {
            failures.push_back(Rel(file, root) + ": " + skeleton.GetError().message);
            continue;
        }
        bones += skeleton.Value().bones.size();
        maxBones = std::max(maxBones, skeleton.Value().bones.size());
        unresolved += skeleton.Value().unresolvedParentCount;
        for (const Bone& bone : skeleton.Value().bones)
        {
            compactFlag += bone.record.weightFlag != 0 ? 1 : 0;
        }
    }
    std::size_t boxes = 0, boxFailures = 0;
    for (const std::filesystem::path& file : FilesWithExtension(root, {".bbx"}))
    {
        ++boxes;
        const auto bytes = core::ReadFile(file);
        if (!bytes || !ParseBbx(bytes.Value()))
        {
            ++boxFailures;
            failures.push_back(Rel(file, root) + ": BBX parse failed");
        }
    }
    for (const std::string& failure : failures)
    {
        ctx.Note("FAILED: " + failure);
    }
    ctx.Note(std::format("BN files {}, bones {}, max bones {}, unresolved parents {}, bones with weight flag {}; BBX files {}, failures {}",
                         files, bones, maxBones, unresolved, compactFlag, boxes, boxFailures));
    SYN_CHECK(files > 0);
    SYN_CHECK(failures.empty());
}

SYN_TEST(AssetInstall, EveryMeshParses)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path root = *ctx.AssetRoot();
    std::size_t total = 0, parsed = 0, empty = 0, mesh08 = 0, objects = 0, skinned = 0, vertices = 0, unweighted = 0, invalid = 0,
                badSum = 0;
    std::vector<std::string> failures;
    const auto visit = [&](const std::string& where, std::span<const std::uint8_t> data)
    {
        ++total;
        const auto mesh = ParseMesh(data);
        if (!mesh)
        {
            if (mesh.GetError().message.starts_with(kEmptyMeshError))
            {
                ++empty;
                ctx.Note("empty: " + where);
            }
            else
            {
                failures.push_back(where + ": " + mesh.GetError().message);
            }
            return;
        }
        ++parsed;
        mesh08 += mesh.Value().mesh08 ? 1 : 0;
        for (const MeshObject& object : mesh.Value().objects)
        {
            ++objects;
            skinned += object.skinned ? 1 : 0;
            vertices += object.vertices.size();
            unweighted += object.unweightedVertexCount;
            invalid += object.invalidInfluenceCount;
            if (object.skinned)
            {
                for (const SkinnedVertex& v : object.vertices)
                {
                    const float sum = v.weight[0] + v.weight[1] + v.weight[2] + v.weight[3];
                    badSum += std::fabs(sum - 1.0f) > 0.01f ? 1 : 0;
                }
            }
        }
    };
    for (const std::filesystem::path& file : FilesWithExtension(root, {".msh"}))
    {
        const auto bytes = core::ReadFile(file);
        visit(Rel(file, root), bytes ? std::span<const std::uint8_t>(bytes.Value()) : std::span<const std::uint8_t>{});
    }
    ForEachArchiveEntry(root, Kind::Mesh, visit);
    for (const std::string& failure : failures)
    {
        ctx.Note("FAILED: " + failure);
    }
    ctx.Note(std::format("meshes {}: parsed {} (MESH08 {}, legacy {}), empty {}, failed {}; objects {}, skinned {}, vertices {}, "
                         "unweighted skinned vertices {}, invalid influences {}, skinned vertices with weight sum outside 1+-0.01: {}",
                         total, parsed, mesh08, parsed - mesh08, empty, failures.size(), objects, skinned, vertices, unweighted,
                         invalid, badSum));
    SYN_CHECK(total > 0);
    SYN_CHECK(empty * 100 < total);
    SYN_CHECK_EQ(badSum, std::size_t(0));
    // Known data exceptions (R-XREF-01 #9/#10) fail by design; anything beyond 0.1% means the reader is wrong.
    SYN_CHECK(failures.size() * 1000 < total);
}

SYN_TEST(AssetInstall, EveryAnimationParses)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path root = *ctx.AssetRoot();
    std::size_t total = 0, parsed = 0, cursors = 0, tracks = 0, rotKeys = 0, posKeys = 0, scaleKeys = 0, alphaKeys = 0, unordered = 0,
                countHighByte = 0, singleKeyRotation = 0, tickNot160 = 0;
    std::vector<std::string> failures;
    const auto visit = [&](const std::string& where, std::span<const std::uint8_t> data)
    {
        ++total;
        const auto ani = ParseAnimation(data);
        if (!ani)
        {
            if (ani.GetError().message.starts_with(kCursorAnimationError))
            {
                ++cursors;
            }
            else
            {
                failures.push_back(where + ": " + ani.GetError().message);
            }
            return;
        }
        ++parsed;
        countHighByte += ani.Value().storedTrackCount > 0xFF ? 1 : 0;
        for (const AnimationTrack& track : ani.Value().tracks)
        {
            ++tracks;
            rotKeys += track.rotation.size();
            posKeys += track.position.size();
            scaleKeys += track.scale.size();
            alphaKeys += track.alpha.size();
            singleKeyRotation += track.rotation.size() == 1 ? 1 : 0;
            tickNot160 += track.maxTick % kAnimationTicksPerFrame != 0 ? 1 : 0;
            for (std::size_t k = 1; k < track.rotation.size(); ++k)
            {
                if (track.rotation[k].tick < track.rotation[k - 1].tick)
                {
                    ++unordered;
                    break;
                }
            }
        }
    };
    for (const std::filesystem::path& file : FilesWithExtension(root, {".ani"}))
    {
        const auto bytes = core::ReadFile(file);
        visit(Rel(file, root), bytes ? std::span<const std::uint8_t>(bytes.Value()) : std::span<const std::uint8_t>{});
    }
    ForEachArchiveEntry(root, Kind::Animation, visit);
    for (const std::string& failure : failures)
    {
        ctx.Note("FAILED: " + failure);
    }
    ctx.Note(std::format("animations {}: parsed {}, cursors {}, failed {}; tracks {}, keys rot {} pos {} scale {} alpha {}; tracks with "
                         "decreasing rotation ticks {}, single-key rotation tracks {}, maxTick not a multiple of 160: {}, track count "
                         "above 255 (native reads the low byte): {}",
                         total, parsed, cursors, failures.size(), tracks, rotKeys, posKeys, scaleKeys, alphaKeys, unordered,
                         singleKeyRotation, tickNot160, countHighByte));
    SYN_CHECK(total > 0);
    SYN_CHECK_EQ(parsed + cursors, total);
    SYN_CHECK_EQ(countHighByte, std::size_t(0));
}

SYN_TEST(AssetInstall, EveryTextureInspects)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path root = *ctx.AssetRoot();
    std::size_t total = 0, valid = 0, zero = 0, locked = 0, longer = 0;
    std::map<std::string, std::size_t> formats;
    std::vector<std::string> invalid;
    const auto visit = [&](const std::string& where, std::span<const std::uint8_t> data)
    {
        ++total;
        if (data.empty())
        {
            ++zero;
            return;
        }
        const auto info = InspectDds(data);
        if (!info)
        {
            invalid.push_back(where + ": " + info.GetError().message);
            return;
        }
        ++valid;
        locked += info.Value().wasLocked ? 1 : 0;
        longer += data.size() > kDdsHeaderBytes + info.Value().expectedDataBytes ? 1 : 0;
        const std::uint32_t f = info.Value().fourCC;
        ++formats[f != 0 ? std::string{static_cast<char>(f), static_cast<char>(f >> 8), static_cast<char>(f >> 16), static_cast<char>(f >> 24)}
                         : std::format("rgb{}", info.Value().rgbBitCount)];
    };
    for (const std::filesystem::path& file : FilesWithExtension(root, {".rft", ".dds"}))
    {
        const auto bytes = core::ReadFile(file);
        visit(Rel(file, root), bytes ? std::span<const std::uint8_t>(bytes.Value()) : std::span<const std::uint8_t>{});
    }
    ForEachArchiveEntry(root, Kind::Texture, visit);
    std::string histogram;
    for (const auto& [name, count] : formats)
    {
        histogram += std::format(" {}={}", name, count);
    }
    for (const std::string& entry : invalid)
    {
        ctx.Note("not DDS / invalid: " + entry);
    }
    ctx.Note(std::format("textures {}: valid {} (locked {}, plain {}, body longer than declared {}), zero-size {}, invalid {};{}", total,
                         valid, locked, valid - locked, longer, zero, invalid.size(), histogram));
    SYN_CHECK(total > zero);
    SYN_CHECK(valid * 100 >= (total - zero) * 99);
}

SYN_TEST(AssetInstall, ResourceTableFilesResolve)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path root = *ctx.AssetRoot();
    const auto table = data::LoadResourceTable(root / "DataTable" / "Resource.edf");
    SYN_REQUIRE(table);

    struct DirectoryIndex
    {
        std::set<std::string> anyArchive;
        std::set<std::string> selectedArchive; // RFSINFO.DAT list, else DATA0.RFS.. until the first missing (91FDE0)
    };
    std::map<std::string, DirectoryIndex> indexes;
    const auto indexFor = [&](const std::string& directory) -> const DirectoryIndex&
    {
        const std::string key = Lower(directory);
        if (auto it = indexes.find(key); it != indexes.end())
        {
            return it->second;
        }
        DirectoryIndex index;
        const std::filesystem::path folder = root / directory;
        std::set<std::string> selected;
        if (std::ifstream list(folder / "RFSINFO.DAT"); list)
        {
            for (std::string name; list >> name;)
            {
                selected.insert(Lower(name));
            }
        }
        else
        {
            for (int i = 0; i < 1024 && std::filesystem::exists(folder / std::format("DATA{}.RFS", i)); ++i)
            {
                selected.insert(std::format("data{}.rfs", i));
            }
        }
        std::error_code error;
        for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
        {
            if (Lower(it->path().extension().string()) != ".rfs")
            {
                continue;
            }
            const auto archive = RfsArchive::Open(it->path());
            if (!archive)
            {
                continue;
            }
            const bool isSelected = selected.contains(Lower(it->path().filename().string()));
            for (std::size_t i = 0; i < archive.Value().EntryCount(); ++i)
            {
                const std::string name = Lower(std::string(archive.Value().Entry(i).name));
                index.anyArchive.insert(name);
                if (isSelected)
                {
                    index.selectedArchive.insert(name);
                }
            }
        }
        return indexes.emplace(key, std::move(index)).first->second;
    };

    std::size_t loose = 0, selected = 0, unselected = 0, missing = 0;
    std::vector<std::string> missingNames;
    const auto resolve = [&](std::string_view directory, std::string_view file, std::string& line)
    {
        std::string dir(directory);
        std::replace(dir.begin(), dir.end(), '\\', '/');
        if (dir.starts_with("./"))
        {
            dir = dir.substr(2);
        }
        std::error_code error;
        if (std::filesystem::exists(root / dir / std::string(file), error))
        {
            ++loose;
            line += "L";
            return;
        }
        const DirectoryIndex& index = indexFor(dir);
        const std::string key = Lower(std::string(file));
        if (index.selectedArchive.contains(key))
        {
            ++selected;
        }
        else if (index.anyArchive.contains(key))
        {
            ++unselected;
        }
        else
        {
            ++missing;
            if (missingNames.size() < 20)
            {
                missingNames.push_back(dir + std::string(file));
            }
        }
    };
    for (std::size_t g = 0; g < data::kResourceGroupCount; ++g)
    {
        const auto group = static_cast<data::ResourceGroup>(g);
        const data::ResourceTable& t = table.Value()->table;
        const std::size_t before[4] = {loose, selected, unselected, missing};
        std::string unused;
        for (std::size_t i = 0; i < t.BoneCount(group); ++i)
        {
            resolve(t.Bone(group, i).directory, t.Bone(group, i).boneFile, unused);
        }
        for (std::size_t i = 0; i < t.MeshCount(group); ++i)
        {
            resolve(t.Mesh(group, i).directory, t.Mesh(group, i).meshFile, unused);
        }
        for (std::size_t i = 0; i < t.AniCount(group); ++i)
        {
            resolve(t.Ani(group, i).directory, t.Ani(group, i).aniFile, unused);
        }
        ctx.Note(std::format("{}: loose {}, selected archive {}, unselected archive only {}, missing {}", data::ResourceGroupName(group),
                             loose - before[0], selected - before[1], unselected - before[2], missing - before[3]));
    }
    ctx.Note(std::format("Resource.edf rows resolved: loose {}, selected archive {}, unselected archive only {}, missing {}", loose,
                         selected, unselected, missing));
    for (const std::string& name : missingNames)
    {
        ctx.Note("missing: " + name);
    }
}

SYN_TEST(AssetInstall, EveryBspAndEbpParses)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path root = *ctx.AssetRoot();
    std::size_t bspCount = 0, bspCanonical = 0, bspPlanesTotal = 0, bspFacesTotal = 0;
    std::map<std::string, std::size_t> bspLeafCounts;
    std::vector<std::string> failures;

    for (const std::filesystem::path& file : FilesWithExtension(root / "Map", {".bsp"}))
    {
        ++bspCount;
        const auto bytes = core::ReadFile(file);
        const auto bsp = bytes ? ParseBsp(bytes.Value()) : core::Result<BspFile>(bytes.GetError());
        if (!bsp)
        {
            failures.push_back(Rel(file, root) + ": " + bsp.GetError().message);
            continue;
        }
        bspCanonical += bsp.Value().hasCanonicalOffsets ? 1u : 0u;
        bspPlanesTotal += bsp.Value().planes.size();
        bspFacesTotal += bsp.Value().faces.size();
        std::filesystem::path stem = file;
        stem.replace_extension();
        bspLeafCounts[Lower(stem.string())] = bsp.Value().leaves.size();
    }

    std::size_t ebpCount = 0, ebpMatchedBsp = 0, ebpLeafParity = 0, ebpPlacements = 0;
    for (const std::filesystem::path& file : FilesWithExtension(root / "Map", {".ebp"}))
    {
        ++ebpCount;
        const auto bytes = core::ReadFile(file);
        const auto ebp = bytes ? ParseEbp(bytes.Value()) : core::Result<EbpFile>(bytes.GetError());
        if (!ebp)
        {
            failures.push_back(Rel(file, root) + ": " + ebp.GetError().message);
            continue;
        }
        ebpPlacements += ebp.Value().placements.size();
        std::filesystem::path stem = file;
        stem.replace_extension();
        if (const auto it = bspLeafCounts.find(Lower(stem.string())); it != bspLeafCounts.end())
        {
            ++ebpMatchedBsp;
            if (ebp.Value().cfLeaves.size() == it->second && ebp.Value().leafEntities.size() == it->second)
            {
                ++ebpLeafParity;
            }
            else
            {
                ctx.Note("leaf mismatch: " + Rel(file, root) + ": EBP leaf count does not match paired BSP");
            }
        }
    }

    for (const std::string& f : failures)
    {
        ctx.Note("FAILED: " + f);
    }
    ctx.Note(std::format("BSP {}: canonical {}, planes {}, faces {}; EBP {}: matched BSP {}, leaf-parity {}, placements {}",
                         bspCount, bspCanonical, bspPlanesTotal, bspFacesTotal, ebpCount, ebpMatchedBsp, ebpLeafParity,
                         ebpPlacements));
    SYN_CHECK(bspCount > 0);
    SYN_CHECK(ebpCount > 0);
    SYN_CHECK(ebpLeafParity >= 46);
    SYN_CHECK(failures.empty());
}

SYN_TEST(AssetInstall, EveryR3mR3tR3xR3eCamParses)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path root = *ctx.AssetRoot();
    std::vector<std::string> failures;

    std::size_t r3mCount = 0, r3mMaterials = 0;
    for (const std::filesystem::path& file : FilesWithExtension(root, {".r3m"}))
    {
        ++r3mCount;
        const auto bytes = core::ReadFile(file);
        const auto r3m = bytes ? ParseR3m(bytes.Value()) : core::Result<R3mFile>(bytes.GetError());
        if (!r3m) failures.push_back(Rel(file, root) + ": " + r3m.GetError().message);
        else r3mMaterials += r3m.Value().materials.size();
    }

    std::size_t r3tCount = 0, r3tNamed = 0, r3tLgt = 0, r3tEmpty = 0, r3tEntries = 0;
    for (const std::filesystem::path& file : FilesWithExtension(root, {".r3t"}))
    {
        ++r3tCount;
        const auto bytes = core::ReadFile(file);
        if (!bytes)
        {
            failures.push_back(Rel(file, root) + ": " + bytes.GetError().message);
            continue;
        }
        const auto r3t = ParseR3t(bytes.Value());
        if (!r3t)
        {
            if (r3t.GetError().message.starts_with(kEmptyR3tError)) ++r3tEmpty;
            else failures.push_back(Rel(file, root) + ": " + r3t.GetError().message);
            continue;
        }
        r3tNamed += r3t.Value().hasNameTable ? 1u : 0u;
        r3tLgt += r3t.Value().hasNameTable ? 0u : 1u;
        r3tEntries += r3t.Value().entries.size();
    }

    std::size_t r3xCount = 0;
    for (const std::filesystem::path& file : FilesWithExtension(root, {".r3x"}))
    {
        ++r3xCount;
        const auto bytes = core::ReadFile(file);
        const auto r3x = bytes ? ParseR3x(bytes.Value()) : core::Result<R3xFile>(bytes.GetError());
        if (!r3x) failures.push_back(Rel(file, root) + ": " + r3x.GetError().message);
    }

    std::size_t r3eCount = 0, r3eVerts = 0;
    for (const std::filesystem::path& file : FilesWithExtension(root, {".r3e"}))
    {
        ++r3eCount;
        const auto bytes = core::ReadFile(file);
        const auto r3e = bytes ? ParseR3e(bytes.Value()) : core::Result<R3eFile>(bytes.GetError());
        if (!r3e) failures.push_back(Rel(file, root) + ": " + r3e.GetError().message);
        else r3eVerts += r3e.Value().vertices.size();
    }

    std::size_t camCount = 0, camTracks = 0, camDummies = 0;
    for (const std::filesystem::path& file : FilesWithExtension(root, {".cam"}))
    {
        ++camCount;
        const auto bytes = core::ReadFile(file);
        const auto cam = bytes ? ParseCam(bytes.Value()) : core::Result<CamFile>(bytes.GetError());
        if (!cam) failures.push_back(Rel(file, root) + ": " + cam.GetError().message);
        else
        {
            camTracks += cam.Value().cameras.size();
            camDummies += cam.Value().dummies.size();
        }
    }

    for (const std::string& f : failures)
    {
        ctx.Note("FAILED: " + f);
    }
    ctx.Note(std::format("R3M {} ({} mats), R3T {} (named {}, lgt {}, empty {}, {} DDS), R3X {}, R3E {} ({} verts), CAM {} ({} cams, {} dummies)",
                         r3mCount, r3mMaterials, r3tCount, r3tNamed, r3tLgt, r3tEmpty, r3tEntries, r3xCount, r3eCount,
                         r3eVerts, camCount, camTracks, camDummies));
    SYN_CHECK(r3mCount > 0 && r3tCount > 0 && r3xCount > 0 && r3eCount > 0 && camCount > 0);
    SYN_CHECK(r3tEmpty * 100 < r3tCount);
    SYN_CHECK(failures.empty());
}

SYN_TEST(AssetInstall, EverySprParses)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path root = *ctx.AssetRoot();
    std::size_t sprCount = 0, sprRadar = 0, sprFrames = 0;
    std::vector<std::string> failures;

    for (const std::filesystem::path& file : FilesWithExtension(root, {".spr"}))
    {
        ++sprCount;
        const auto bytes = core::ReadFile(file);
        const auto spr = bytes ? ParseSpr(bytes.Value()) : core::Result<SprFile>(bytes.GetError());
        if (!spr)
        {
            failures.push_back(Rel(file, root) + ": " + spr.GetError().message);
            continue;
        }
        sprRadar += spr.Value().synaptixRadarFormat ? 1u : 0u;
        for (const SprAction& act : spr.Value().actions)
        {
            sprFrames += act.frames.size();
        }
    }

    for (const std::string& f : failures)
    {
        ctx.Note("FAILED: " + f);
    }
    ctx.Note(std::format("SPR {}: native {}, radar {}, total frames {}", sprCount, sprCount - sprRadar, sprRadar,
                         sprFrames));
    SYN_CHECK(sprCount > 0);
    SYN_CHECK(failures.empty());
}

SYN_TEST(AssetInstall, SoundListsEffectScriptsAndEffParse)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path root = *ctx.AssetRoot();
    std::vector<std::string> failures;

    const auto waveBytes = core::ReadFile(root / "Snd" / "waveList.spt");
    const auto wave = waveBytes ? ParseWaveListSpt(waveBytes.Value()) : core::Result<SoundListFile>(waveBytes.GetError());
    if (!wave) failures.push_back("waveList.spt: " + wave.GetError().message);

    const auto bgmBytes = core::ReadFile(root / "Snd" / "BGMList.spt");
    const auto bgm = bgmBytes ? ParseBgmListSpt(bgmBytes.Value()) : core::Result<SoundListFile>(bgmBytes.GetError());
    if (!bgm) failures.push_back("BGMList.spt: " + bgm.GetError().message);

    const auto effListBytes = core::ReadFile(root / "Chef" / "EffectFileList.txt");
    const auto effList = effListBytes ? ParseEffectFileListTxt(effListBytes.Value())
                                      : core::Result<std::vector<EffectFileListEntry>>(effListBytes.GetError());
    if (!effList) failures.push_back("EffectFileList.txt: " + effList.GetError().message);

    std::map<SptScriptKind, std::size_t> sptCounts;
    for (const std::filesystem::path& file : FilesWithExtension(root, {".spt"}))
    {
        const auto bytes = core::ReadFile(file);
        if (!bytes)
        {
            failures.push_back(Rel(file, root) + ": " + bytes.GetError().message);
            continue;
        }
        const SptScriptKind kind = ClassifySptScript(bytes.Value());
        ++sptCounts[kind];
        switch (kind)
        {
        case SptScriptKind::MapHelper:
            if (const auto r = ParseMapHelperSpt(bytes.Value()); !r)
                failures.push_back(Rel(file, root) + ": " + r.GetError().message);
            break;
        case SptScriptKind::LevelDummy:
            if (const auto r = ParseLevelDummySpt(bytes.Value()); !r)
                failures.push_back(Rel(file, root) + ": " + r.GetError().message);
            break;
        case SptScriptKind::EffectEntityList:
            if (const auto r = ParseEffectEntityListSpt(bytes.Value()); !r)
                failures.push_back(Rel(file, root) + ": " + r.GetError().message);
            break;
        case SptScriptKind::MagicSptList:
            if (const auto r = ParseMagicSptListSpt(bytes.Value()); !r)
                failures.push_back(Rel(file, root) + ": " + r.GetError().message);
            break;
        case SptScriptKind::Particle:
            if (const auto r = ParseParticleSpt(bytes.Value()); !r)
                failures.push_back(Rel(file, root) + ": " + r.GetError().message);
            break;
        case SptScriptKind::MagicTrack:
            if (const auto r = ParseMagicTrackSpt(bytes.Value()); !r)
                failures.push_back(Rel(file, root) + ": " + r.GetError().message);
            break;
        case SptScriptKind::WaveList:
        case SptScriptKind::BgmList:
            break;
        case SptScriptKind::Unknown:
            failures.push_back(Rel(file, root) + ": unknown .spt kind");
            break;
        }
    }

    std::size_t effCount = 0, effEmpty = 0, effRecords = 0;
    for (const std::filesystem::path& file : FilesWithExtension(root, {".eff"}))
    {
        ++effCount;
        const auto bytes = core::ReadFile(file);
        if (!bytes)
        {
            failures.push_back(Rel(file, root) + ": " + bytes.GetError().message);
            continue;
        }
        const auto eff = ParseEffFile(bytes.Value());
        if (!eff)
        {
            if (eff.GetError().message.starts_with(kEmptyEffError)) ++effEmpty;
            else failures.push_back(Rel(file, root) + ": " + eff.GetError().message);
            continue;
        }
        effRecords += eff.Value().records.size();
    }

    std::size_t waveExists = 0;
    if (wave)
    {
        for (const SoundListEntry& e : wave.Value().entries)
        {
            std::string p = e.path;
            std::replace(p.begin(), p.end(), '\\', '/');
            if (p.starts_with("./")) p = p.substr(2);
            std::error_code ec;
            if (std::filesystem::exists(root / p, ec)) ++waveExists;
        }
    }

    for (const std::string& f : failures)
    {
        ctx.Note("FAILED: " + f);
    }
    ctx.Note(std::format("WaveList {} ({} on disk), BGMList {}, EffectFileList {}; SPT: mapHelper {}, levelDummy {}, particle {}, magicTrack {}, entityList {}, magicList {}, unknown {}; EFF {} (empty {}, records {})",
                         wave ? wave.Value().entries.size() : 0, waveExists, bgm ? bgm.Value().entries.size() : 0,
                         effList ? effList.Value().size() : 0, sptCounts[SptScriptKind::MapHelper],
                         sptCounts[SptScriptKind::LevelDummy], sptCounts[SptScriptKind::Particle],
                         sptCounts[SptScriptKind::MagicTrack], sptCounts[SptScriptKind::EffectEntityList],
                         sptCounts[SptScriptKind::MagicSptList], sptCounts[SptScriptKind::Unknown], effCount, effEmpty,
                         effRecords));
    SYN_CHECK(wave && !wave.Value().entries.empty());
    SYN_CHECK(bgm && !bgm.Value().entries.empty());
    SYN_CHECK(effList && !effList.Value().empty());
    SYN_CHECK(effCount > 0 && effEmpty * 100 < effCount);
    SYN_CHECK(failures.empty());
}

SYN_TEST(AssetInstall, ParsesMapEntityRpkArchives)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path root = *ctx.AssetRoot();
    const std::filesystem::path rpkPath = root / "Map" / "Entity" / "MapEntity6.rpk";
    SYN_REQUIRE(std::filesystem::exists(rpkPath));

    const auto mapped = core::MappedFile::Open(rpkPath);
    SYN_REQUIRE(mapped);
    const auto rpk = ParseRpk(mapped.Value().Bytes());
    SYN_REQUIRE(rpk);
    SYN_CHECK(!rpk.Value().files.empty());

    const RpkEntry* r3eEntry = nullptr;
    const RpkEntry* r3mEntry = nullptr;
    const RpkEntry* r3tEntry = nullptr;
    for (const RpkEntry& e : rpk.Value().files)
    {
        if (e.path == "e_neutralc/a_01/a_01.r3e") r3eEntry = &e;
        else if (e.path == "e_neutralc/a_01/a_01.r3m") r3mEntry = &e;
        else if (e.path == "e_neutralc/a_01/a_01.r3t") r3tEntry = &e;
    }
    SYN_REQUIRE(r3eEntry != nullptr);
    SYN_REQUIRE(r3mEntry != nullptr);
    SYN_REQUIRE(r3tEntry != nullptr);

    const auto bytes = mapped.Value().Bytes();
    const auto r3e = ParseR3e(rpk.Value().Slice(bytes, *r3eEntry));
    const auto r3m = ParseR3m(rpk.Value().Slice(bytes, *r3mEntry));
    const auto r3t = ParseR3t(rpk.Value().Slice(bytes, *r3tEntry), R3tPackageMode::Auto);
    SYN_CHECK(r3e.Ok());
    SYN_CHECK(r3m.Ok());
    SYN_CHECK(r3t.Ok());
}

SYN_TEST(AssetInstall, EveryBspVisibilityBitsetValidatesAllMaps)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path root = *ctx.AssetRoot();
    std::size_t bspCount = 0;
    std::size_t ebpPairedCount = 0;
    std::size_t mapsWithVisibleMatGroups = 0;
    std::size_t totalVisibleLeaves = 0;
    std::size_t totalVisibleMatGroups = 0;
    std::size_t totalVisibleEntities = 0;
    std::vector<std::string> failures;

    for (const std::filesystem::path& file : FilesWithExtension(root / "Map", {".bsp"}))
    {
        ++bspCount;
        const auto bspBytes = core::ReadFile(file);
        const auto bspRes = bspBytes ? ParseBsp(bspBytes.Value()) : core::Result<BspFile>(bspBytes.GetError());
        if (!bspRes)
        {
            failures.push_back(Rel(file, root) + ": " + bspRes.GetError().message);
            continue;
        }
        const BspFile& bsp = bspRes.Value();

        std::optional<EbpFile> ebpOpt;
        std::filesystem::path ebpPath = file;
        ebpPath.replace_extension(".ebp");
        std::error_code ec;
        if (std::filesystem::is_regular_file(ebpPath, ec) && !ec)
        {
            const auto ebpBytes = core::ReadFile(ebpPath);
            if (ebpBytes)
            {
                auto ebpRes = ParseEbp(ebpBytes.Value());
                if (ebpRes)
                {
                    ebpOpt = std::move(ebpRes).TakeValue();
                    ++ebpPairedCount;
                }
            }
        }

        // Place camera looking at the root node's center from far enough back to capture the map volume.
        core::Vec3 center{0.0f, 0.0f, 0.0f};
        float radius = 1000.0f;
        if (bsp.nodes.size() > 1u)
        {
            const BspNode& rn = bsp.nodes[1];
            center = {
                0.5f * static_cast<float>(rn.bbMin[0] + rn.bbMax[0]),
                0.5f * static_cast<float>(rn.bbMin[1] + rn.bbMax[1]),
                0.5f * static_cast<float>(rn.bbMin[2] + rn.bbMax[2]),
            };
            const float dx = static_cast<float>(rn.bbMax[0] - rn.bbMin[0]);
            const float dy = static_cast<float>(rn.bbMax[1] - rn.bbMin[1]);
            const float dz = static_cast<float>(rn.bbMax[2] - rn.bbMin[2]);
            radius = (std::max)(100.0f, 0.5f * std::sqrt(dx * dx + dy * dy + dz * dz));
        }
        const core::Vec3 camPos{center.x, center.y + radius * 0.5f, center.z - radius * 2.2f};
        const core::Mat4 view = core::LookAtLH(camPos, center, {0.0f, 1.0f, 0.0f});
        const core::Mat4 proj = core::PerspectiveFovLH(1.4f, 1.333f, 1.0f, radius * 6.0f);
        const core::Frustum frustum = core::FrustumFromViewProjection(core::Multiply(view, proj));

        BspVisibilityBitset vis{};
        BuildBspVisibilityBitset(bsp, ebpOpt ? &(*ebpOpt) : nullptr, camPos, frustum, vis);

        SYN_CHECK_EQ(vis.leafBits.size(), bsp.leaves.size() / 8u + 1u);
        SYN_CHECK_EQ(vis.matGroupBits.size(), bsp.matGroups.size() / 8u + 1u);
        SYN_CHECK(!vis.IsLeafVisible(0u));
        SYN_CHECK(vis.visibleMatGroupCount <= bsp.matGroups.size());
        if (ebpOpt)
        {
            SYN_CHECK_EQ(vis.entityPlacementBits.size(), ebpOpt->placements.size() / 8u + 1u);
            SYN_CHECK(vis.visibleEntityCount <= ebpOpt->placements.size());
        }
        if (vis.visibleMatGroupCount > 0u)
        {
            ++mapsWithVisibleMatGroups;
        }
        totalVisibleLeaves += vis.visibleLeaves.size();
        totalVisibleMatGroups += vis.visibleMatGroupCount;
        totalVisibleEntities += vis.visibleEntityCount;
    }

    ctx.Note(std::format("BSP visibility validated: {} maps ({} paired EBP, {} with visible matGroups), visible leaves {}, matGroups {}, entities {}",
                         bspCount, ebpPairedCount, mapsWithVisibleMatGroups, totalVisibleLeaves, totalVisibleMatGroups,
                         totalVisibleEntities));
    SYN_CHECK(bspCount >= 46u);
    SYN_CHECK(mapsWithVisibleMatGroups >= 46u);
    SYN_CHECK(failures.empty());
}

SYN_TEST(AssetInstall, EveryMstAndMantaMountChainVerify)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path root = *ctx.AssetRoot();

    // 1. Parse every shipped .MST script across the install
    std::size_t mainCount = 0;
    std::size_t matCount = 0;
    std::size_t totalLayers = 0;
    std::vector<std::string> failures;
    for (const std::filesystem::path& file : FilesWithExtension(root, {".mst"}))
    {
        const auto bytes = core::ReadFile(file);
        if (!bytes)
        {
            failures.push_back(Rel(file, root) + ": " + bytes.GetError().message);
            continue;
        }
        if (Lower(file.filename().string()) == "mainmaterial.mst")
        {
            ++mainCount;
            const auto mainMst = ParseMainMaterialMst(bytes.Value());
            if (!mainMst)
            {
                failures.push_back(Rel(file, root) + ": " + mainMst.GetError().message);
            }
        }
        else
        {
            ++matCount;
            const auto matMst = ParseMaterialMst(bytes.Value());
            if (!matMst)
            {
                failures.push_back(Rel(file, root) + ": " + matMst.GetError().message);
            }
            else
            {
                totalLayers += matMst.Value().layers.size();
            }
        }
    }
    for (const std::string& f : failures)
    {
        ctx.Note("FAILED MST: " + f);
    }
    ctx.Note(std::format("MST parsed: {} MainMaterial.mst, {} per-material .mst ({} layers), failures {}",
                         mainCount, matCount, totalLayers, failures.size()));
    SYN_CHECK(mainCount >= 700u);
    SYN_CHECK(matCount >= 1500u);
    SYN_CHECK(failures.empty());

    // 2. Verify full Custom Creature Mount GRDHOVER_011 chain (implementation_manta_011.md)
    const auto mountMeshBytes = core::ReadFile(root / "Item" / "Mount" / "Mesh" / "ACCRETIA_MOUNTITEM_GRDHOVER_011.msh");
    SYN_REQUIRE(mountMeshBytes);
    const auto mountMesh = ParseMesh(mountMeshBytes.Value());
    SYN_REQUIRE(mountMesh);
    const auto mountBnBytes = core::ReadFile(root / "Item" / "Mount" / "Bone" / "ACCRETIA_MOUNTITEM_GRDHOVER_011.bn");
    SYN_REQUIRE(mountBnBytes);
    const auto mountBn = ParseSkeleton(mountBnBytes.Value());
    SYN_REQUIRE(mountBn);
    const auto mountTexBytes = core::ReadFile(root / "Item" / "Mount" / "Tex" / "Synaptix_Manta_01.dds");
    SYN_REQUIRE(mountTexBytes);
    SYN_CHECK(InspectDds(mountTexBytes.Value()).Ok());

    const auto reg = EffectLookupRegistry::Load(root);
    SYN_REQUIRE(reg);
    const auto effRelOpt = reg.Value().FindEffectPath(1153u);
    SYN_REQUIRE(effRelOpt.has_value());

    const auto normalizeRel = [](std::string_view p)
    {
        std::string s(p);
        std::replace(s.begin(), s.end(), '\\', '/');
        while (s.starts_with("./"))
        {
            s.erase(0, 2);
        }
        return s;
    };

    const auto effBytes = core::ReadFile(root / normalizeRel(*effRelOpt));
    SYN_REQUIRE(effBytes);
    const auto eff = ParseEffFile(effBytes.Value());
    SYN_REQUIRE(eff);

    std::set<std::uint32_t> mantaParticleIds;
    for (const EffRecord& rec : eff.Value().records)
    {
        for (const EffParticleSlot& slot : rec.particleSlots)
        {
            if (slot.particleId != 0u)
            {
                mantaParticleIds.insert(slot.particleId);
            }
        }
    }
    SYN_CHECK(mantaParticleIds.size() >= 6u);

    std::size_t verifiedChains = 0;
    for (const std::uint32_t pid : mantaParticleIds)
    {
        const auto sptRel = reg.Value().FindChefParticlePath(pid);
        SYN_REQUIRE(sptRel.has_value());
        const auto sptBytes = core::ReadFile(root / normalizeRel(*sptRel));
        SYN_REQUIRE(sptBytes);
        const auto particle = ParseParticleSpt(sptBytes.Value());
        SYN_REQUIRE(particle);
        SYN_REQUIRE(!particle.Value().entityFile.empty());

        const std::filesystem::path r3ePath = root / normalizeRel(particle.Value().entityFile);
        const auto r3eBytes = core::ReadFile(r3ePath);
        SYN_REQUIRE(r3eBytes);
        SYN_CHECK(ParseR3e(r3eBytes.Value()).Ok());

        const std::filesystem::path r3eDir = r3ePath.parent_path();
        const auto mainBytes = core::ReadFile(r3eDir / "MainMaterial.mst");
        SYN_REQUIRE(mainBytes);
        const auto mainMst = ParseMainMaterialMst(mainBytes.Value());
        SYN_REQUIRE(mainMst);
        SYN_REQUIRE(!mainMst.Value().materials.empty());

        const std::filesystem::path matMstPath = r3eDir / (mainMst.Value().materials[0].name + ".mst");
        const auto matBytes = core::ReadFile(matMstPath);
        SYN_REQUIRE(matBytes);
        const auto matMst = ParseMaterialMst(matBytes.Value());
        SYN_REQUIRE(matMst);
        SYN_REQUIRE(!matMst.Value().layers.empty());

        const auto texBytes = core::ReadFile(r3eDir / normalizeRel(matMst.Value().layers[0].mapName));
        SYN_REQUIRE(texBytes);
        SYN_CHECK(InspectDds(texBytes.Value()).Ok());
        ++verifiedChains;
    }
    SYN_CHECK(verifiedChains >= 6u);
}

SYN_TEST(AssetInstall, Wave4RealSptTimelinesSprSequencesBspEbpAndAll7ModelCategories)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path root = *ctx.AssetRoot();

    // 1. Evaluate all real [Particle] & [MagicTrack] .spt scripts across install deterministically
    std::size_t particleEvaluated = 0;
    std::size_t magicTrackEvaluated = 0;
    for (const std::filesystem::path& file : FilesWithExtension(root, {".spt"}))
    {
        const auto bytes = core::ReadFile(file);
        if (!bytes)
        {
            continue;
        }
        const SptScriptKind kind = ClassifySptScript(bytes.Value());
        if (kind == SptScriptKind::Particle)
        {
            const auto p = ParseParticleSpt(bytes.Value());
            SYN_REQUIRE(p);
            for (const float t : {0.0f, 0.25f, 0.5f})
            {
                const ParticleTimelineSample s = EvaluateParticleSpt(p.Value(), t, 0u, 7u);
                SYN_CHECK(std::isfinite(s.scale) && s.scale >= 0.0f);
                SYN_CHECK(std::isfinite(s.alpha) && s.alpha >= 0.0f && s.alpha <= 1.0f);
                SYN_CHECK(std::isfinite(s.localOffset.x) && std::isfinite(s.localOffset.y) &&
                          std::isfinite(s.localOffset.z));
            }
            ++particleEvaluated;
        }
        else if (kind == SptScriptKind::MagicTrack)
        {
            const auto mt = ParseMagicTrackSpt(bytes.Value());
            SYN_REQUIRE(mt);
            const MagicTrackTimelineSample s = EvaluateMagicTrackSpt(mt.Value(), 0.25f);
            for (const MagicTrackActiveSpawn& sp : s.activeSpawns)
            {
                SYN_CHECK(std::isfinite(sp.alpha) && sp.alpha >= 0.0f && sp.alpha <= 1.0f);
                SYN_CHECK(std::isfinite(sp.scale));
            }
            ++magicTrackEvaluated;
        }
    }
    SYN_CHECK(particleEvaluated >= 900u);
    SYN_CHECK(magicTrackEvaluated >= 25u);

    // 2. SPR per-action sequence ranges and sampling on real install sprite
    {
        const std::filesystem::path mainSprPath = ResolveSpriteImagePath(root, "main.spr");
        SYN_REQUIRE(!mainSprPath.empty());
        const auto sprBytes = core::ReadFile(mainSprPath);
        SYN_REQUIRE(sprBytes);
        const auto spr = ParseSpr(sprBytes.Value());
        SYN_REQUIRE(spr);
        const std::vector<SprActionSequenceInfo> seq = BuildSprActionSequences(spr.Value(), kDefaultSprFps);
        SYN_CHECK_EQ(seq.size(), spr.Value().actions.size());
        SYN_REQUIRE(!seq.empty());
        const SprSampledFrame sample = SampleSprActionFrame(spr.Value(), 0u, 0.2f, kDefaultSprFps, true);
        SYN_CHECK(sample.valid);
    }

    // 3. BSP leaf lighting/ambient & EBP entity/sound volume queries on real maps (sphere + box volumes)
    for (const char* mapSub : {"accretia/accretia", "bastiellar_lotronA/bastiellar_lotronA"})
    {
        const auto bspBytes = core::ReadFile(root / "Map" / (std::string(mapSub) + ".bsp"));
        const auto ebpBytes = core::ReadFile(root / "Map" / (std::string(mapSub) + ".ebp"));
        SYN_REQUIRE(bspBytes && ebpBytes);
        const auto bsp = ParseBsp(bspBytes.Value());
        const auto ebp = ParseEbp(ebpBytes.Value());
        SYN_REQUIRE(bsp && ebp);

        // Verify leaf lighting on the first non-empty leaf
        bool checkedLighting = false;
        for (std::size_t li = 1u; li < bsp.Value().leaves.size(); ++li)
        {
            if (bsp.Value().leaves[li].matGroupNum > 0u)
            {
                const BspLeafLightingInfo light = QueryBspLeafLighting(bsp.Value(), static_cast<std::int32_t>(li));
                SYN_CHECK_EQ(light.leafIndex, static_cast<std::int32_t>(li));
                SYN_CHECK(std::isfinite(light.averageVertexAmbient.x));
                checkedLighting = true;
                break;
            }
        }
        SYN_CHECK(checkedLighting);

        // Verify EBP sound volume containment at the first sound placement's center
        SYN_REQUIRE(!ebp.Value().soundPlacements.empty());
        const EbpSoundPlacement& firstSnd = ebp.Value().soundPlacements[0];
        const core::Vec3 sndPos{firstSnd.pos[0], firstSnd.pos[1], firstSnd.pos[2]};
        std::vector<EbpSoundVolumeSample> sounds;
        QueryEbpSoundVolumesAtPoint(ebp.Value(), -1, sndPos, sounds);
        SYN_CHECK(!sounds.empty());
        SYN_CHECK(sounds[0].attenuation >= 0.99f);
    }

    // 4. Validate .RFS / loose -> .MSH/.BN/.ANI lookup & parsing across all 7 model categories
    const std::array<ModelAssetCategory, 7> categories = {
        ModelAssetCategory::Player, ModelAssetCategory::Monster,   ModelAssetCategory::Npc,
        ModelAssetCategory::Mau,    ModelAssetCategory::Animus,    ModelAssetCategory::GuardTower,
        ModelAssetCategory::Mount,
    };

    const auto findSampleFile = [&](std::string_view relDir, std::string_view extLower) -> std::string
    {
        const std::filesystem::path dir = root / std::string(relDir);
        std::error_code ec;
        for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        {
            if (it->is_regular_file(ec) && Lower(it->path().extension().string()) == extLower &&
                it->file_size(ec) >= 2u)
            {
                return it->path().filename().string();
            }
        }
        for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        {
            if (!it->is_regular_file(ec) || Lower(it->path().extension().string()) != ".rfs")
            {
                continue;
            }
            const auto archive = RfsArchive::Open(it->path());
            if (!archive)
            {
                continue;
            }
            for (std::size_t i = 0; i < archive.Value().EntryCount(); ++i)
            {
                const RfsEntry e = archive.Value().Entry(i);
                if (!e.nameTruncated && Lower(std::string(e.name)).ends_with(extLower) && e.size >= 2u)
                {
                    return std::string(e.name);
                }
            }
        }
        return {};
    };

    std::size_t verifiedCategories = 0;
    for (const ModelAssetCategory cat : categories)
    {
        const ModelAssetDirs dirs = GetModelAssetDirs(cat);
        const std::string meshName = findSampleFile(dirs.meshDir, ".msh");
        const std::string boneName = findSampleFile(dirs.boneDir, ".bn");
        const std::string aniName = findSampleFile(dirs.aniDir, ".ani");
        SYN_REQUIRE(!meshName.empty() && !boneName.empty() && !aniName.empty());

        const ResolvedAssetLocation mLoc = ResolveCharacterOrMountAsset(root, dirs.meshDir, meshName);
        const ResolvedAssetLocation bLoc = ResolveCharacterOrMountAsset(root, dirs.boneDir, boneName);
        const ResolvedAssetLocation aLoc = ResolveCharacterOrMountAsset(root, dirs.aniDir, aniName);
        SYN_REQUIRE(mLoc.found && bLoc.found && aLoc.found);

        const auto mBytes = LoadResolvedAssetBytes(mLoc);
        const auto bBytes = LoadResolvedAssetBytes(bLoc);
        const auto aBytes = LoadResolvedAssetBytes(aLoc);
        SYN_REQUIRE(mBytes && bBytes && aBytes);

        SYN_CHECK(ParseMesh(mBytes.Value()).Ok());
        SYN_CHECK(ParseSkeleton(bBytes.Value()).Ok());
        SYN_CHECK(ParseAnimation(aBytes.Value()).Ok());
        ++verifiedCategories;
    }
    SYN_CHECK_EQ(verifiedCategories, std::size_t(7));
    ctx.Note(std::format("Wave4 install verified: {} Particle SPT, {} MagicTrack SPT, {}/7 model categories parsed",
                         particleEvaluated, magicTrackEvaluated, verifiedCategories));
}

SYN_TEST(AssetInstall, Wave5EffectListsMapExtR3xAndEntityBoundsPicking)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path root = *ctx.AssetRoot();

    // 1. Chef/ItemEffectList.txt
    const auto itemEffBytes = core::ReadFile(root / "Chef" / "ItemEffectList.txt");
    SYN_REQUIRE(itemEffBytes);
    const auto itemEff = ParseItemEffectListTxt(itemEffBytes.Value());
    SYN_REQUIRE(itemEff);
    SYN_CHECK(itemEff.Value().size() > 10u);

    // 2. EffectEntityList.spt & MagicSptList.spt (supports Chef/ override or stock Effect/ path)
    const auto pickFirstExisting = [&](const std::filesystem::path& a, const std::filesystem::path& b)
    {
        std::error_code ec;
        return (std::filesystem::is_regular_file(a, ec) && !ec) ? a : b;
    };
    const auto entListPath =
        pickFirstExisting(root / "Chef" / "EffectEntityList.spt", root / "Effect" / "EffectEntityList.spt");
    const auto entListBytes = core::ReadFile(entListPath);
    SYN_REQUIRE(entListBytes);
    const auto entList = ParseEffectEntityListSpt(entListBytes.Value());
    SYN_REQUIRE(entList);
    SYN_CHECK(entList.Value().size() > 100u);

    const auto magicListPath =
        pickFirstExisting(root / "Chef" / "MagicSptList.spt", root / "Effect" / "MagicSptList.spt");
    const auto magicListBytes = core::ReadFile(magicListPath);
    SYN_REQUIRE(magicListBytes);
    const auto magicList = ParseMagicSptListSpt(magicListBytes.Value());
    SYN_REQUIRE(magicList);
    SYN_CHECK(magicList.Value().size() > 10u);

    // 3. Every Map/**/*EXT.spt parses cleanly via ParseMapHelperSpt
    std::size_t extCount = 0;
    std::size_t extRecordsTotal = 0;
    std::vector<std::string> failures;
    for (const std::filesystem::path& file : FilesWithExtension(root / "Map", {".spt"}))
    {
        if (!Lower(file.filename().string()).ends_with("ext.spt"))
        {
            continue;
        }
        ++extCount;
        const auto bytes = core::ReadFile(file);
        const auto ext = bytes ? ParseMapHelperSpt(bytes.Value()) : core::Result<MapHelperSpt>(bytes.GetError());
        if (!ext)
        {
            failures.push_back(Rel(file, root) + ": " + ext.GetError().message);
        }
        else
        {
            extRecordsTotal += ext.Value().records.size();
        }
    }
    SYN_CHECK(extCount >= 40u);

    // 4. Every Map/**/*.r3x parses cleanly via ParseR3x
    std::size_t r3xCount = 0;
    for (const std::filesystem::path& file : FilesWithExtension(root / "Map", {".r3x"}))
    {
        ++r3xCount;
        const auto bytes = core::ReadFile(file);
        const auto r3x = bytes ? ParseR3x(bytes.Value()) : core::Result<R3xFile>(bytes.GetError());
        if (!r3x)
        {
            failures.push_back(Rel(file, root) + ": " + r3x.GetError().message);
        }
        else
        {
            SYN_CHECK(std::fabs(r3x.Value().version - 1.1f) < 1e-3f);
            SYN_CHECK(std::isfinite(r3x.Value().fogStart) && std::isfinite(r3x.Value().fogEnd));
        }
    }
    SYN_CHECK(r3xCount >= 45u);
    SYN_CHECK(failures.empty());

    // 5. Real-install EvaluateEntityBoundsAtTick + IntersectRayEntityBounds across MAU, Animus, and Monster
    {
        const auto mauBbxBytes = core::ReadFile(root / "Character" / "Unit" / "Bone" / "BALLISTA.BBX");
        const auto mauBnBytes = core::ReadFile(root / "Character" / "Unit" / "Bone" / "BALLISTA.bn");
        const auto mauAniBytes =
            core::ReadFile(root / "Character" / "Unit" / "Ani" / "BALLISTA_COMBAT_ATTACK_ARMS_47_03_00.ANI");
        SYN_REQUIRE(mauBbxBytes && mauBnBytes && mauAniBytes);
        const auto mauBbx = ParseBbx(mauBbxBytes.Value());
        const auto mauBn = ParseSkeleton(mauBnBytes.Value());
        const auto mauAni = ParseAnimation(mauAniBytes.Value());
        SYN_REQUIRE(mauBbx && mauBn && mauAni);

        const EntityBoundsSample mauBounds =
            EvaluateEntityBoundsAtTick(&mauBbx.Value(), &mauBn.Value(), &mauAni.Value(), 160.0f);
        SYN_REQUIRE(mauBounds.valid && mauBounds.fromBbx && mauBounds.animated);
        SYN_CHECK(mauBounds.radius > 10.0f);

        float hitDist = 0.0f;
        const core::Vec3 rayOrigin{mauBounds.center.x, mauBounds.center.y, mauBounds.center.z - 200.0f};
        SYN_CHECK(IntersectRayEntityBounds(rayOrigin, {0.0f, 0.0f, 1.0f}, mauBounds, hitDist));
        SYN_CHECK(hitDist > 100.0f && hitDist < 200.0f);

        // Fallback .BN-only evaluation on real Monster (ACCSHIP.bn)
        const auto monBnBytes = core::ReadFile(root / "Character" / "Monster" / "Bone" / "ACCSHIP.bn");
        SYN_REQUIRE(monBnBytes);
        const auto monBn = ParseSkeleton(monBnBytes.Value());
        SYN_REQUIRE(monBn);
        const EntityBoundsSample monBounds = EvaluateEntityBoundsAtTick(nullptr, &monBn.Value(), nullptr, 0.0f);
        SYN_REQUIRE(monBounds.valid && !monBounds.fromBbx);
        SYN_CHECK(monBounds.radius > 1.0f);
    }

    ctx.Note(std::format("Wave5 install verified: ItemEffectList {}, EffectEntityList {}, MagicSptList {}, Map *EXT.spt {} ({} helpers), Map .r3x {}, MAU+Monster bounds picking OK",
                         itemEff.Value().size(), entList.Value().size(), magicList.Value().size(), extCount,
                         extRecordsTotal, r3xCount));
}
