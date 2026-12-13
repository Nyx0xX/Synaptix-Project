#include "app/modes/PlayerAssetLoader.h"

#include "assets/DdsFile.h"
#include "assets/ModelFiles.h"
#include "assets/RfsArchive.h"
#include "core/File.h"
#include "core/Log.h"
#include "core/Text.h"
#include "data/ResourceTable.h"
#include "render/ModularCharacterRenderer.h"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_set>

namespace synaptix::app
{
namespace
{
struct PlayerRaceSpec
{
    std::uint8_t raceCode;
    const char* name;
    const char* boneFile;
    const char* defaultTag;
    const char* aniUpperPrefix;
    const char* rfsAniPrefix;
    const char* fallbackMesh;
    const char* sampleWeaponMesh;
};

constexpr PlayerRaceSpec kPlayerRaceSpecs[5] = {
    {0, "BelMale", "BelMale.bn", "BM", "BELMALE_", "BM", "BelMale_Upper_001.msh", "COM_WEAPON_TSWORD_004.msh"},
    {1, "BelFemale", "BelFemale.bn", "BF", "BELFEMALE_", "BF", "BelFemale_Upper_001.msh", "COM_WEAPON_TSWORD_004.msh"},
    {2, "CorMale", "CorMale.bn", "CM", "CORMALE_", "CM", "CorMale_Upper_001.msh", "BELCOR_WEAPON_TSTAFF_007.msh"},
    {3, "CorFemale", "CorFemale.bn", "CF", "CORFEMALE_", "CF", "CorFemale_Upper_001.msh", "BELCOR_WEAPON_TSTAFF_007.msh"},
    {4, "Accretia", "Accretia.bn", "AA", "ACCRETIA_", "AC", "Accretia_Upper_001.msh", "ACCRETIA_WEAPON_TLAUNCHER_007.msh"},
};

[[nodiscard]] std::string ToUpperAscii(std::string_view text)
{
    std::string out(text);
    for (char& ch : out)
    {
        if (ch >= 'a' && ch <= 'z')
        {
            ch = static_cast<char>(ch - 'a' + 'A');
        }
    }
    return out;
}

void OpenArchivesRecursive(const std::filesystem::path& dir, std::vector<assets::RfsArchive>& outArchives)
{
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec))
    {
        return;
    }
    for (const auto& entry : std::filesystem::recursive_directory_iterator(
             dir, std::filesystem::directory_options::skip_permission_denied, ec))
    {
        if (entry.is_regular_file(ec) && core::EqualsIgnoreCaseAscii(entry.path().extension().string(), ".rfs"))
        {
            if (auto ar = assets::RfsArchive::Open(entry.path()))
            {
                outArchives.push_back(std::move(ar).TakeValue());
            }
        }
    }
}

void OpenNumberedArchives(const std::filesystem::path& dir, std::string_view prefix, std::uint32_t maxIndex,
                          std::vector<assets::RfsArchive>& outArchives)
{
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec))
    {
        return;
    }
    for (std::uint32_t i = 0; i <= maxIndex; ++i)
    {
        const char d0 = static_cast<char>('0' + (i / 10u));
        const char d1 = static_cast<char>('0' + (i % 10u));
        std::string name(prefix);
        name.push_back(d0);
        name.push_back(d1);
        name += ".RFS";
        const std::filesystem::path p = dir / name;
        if (std::filesystem::exists(p, ec))
        {
            if (auto ar = assets::RfsArchive::Open(p))
            {
                outArchives.push_back(std::move(ar).TakeValue());
            }
        }
    }
}

[[nodiscard]] std::int32_t ClassifyPlayerSlot(std::string_view lowerName) noexcept
{
    if (lowerName.find("upper") != std::string_view::npos || lowerName.find("body") != std::string_view::npos)
    {
        return 0;
    }
    if (lowerName.find("lower") != std::string_view::npos || lowerName.find("pants") != std::string_view::npos)
    {
        return 1;
    }
    if (lowerName.find("glove") != std::string_view::npos || lowerName.find("gauntlet") != std::string_view::npos ||
        lowerName.find("hand") != std::string_view::npos || lowerName.find("arm") != std::string_view::npos)
    {
        return 2;
    }
    if (lowerName.find("shoe") != std::string_view::npos || lowerName.find("boot") != std::string_view::npos ||
        lowerName.find("foot") != std::string_view::npos)
    {
        return 3;
    }
    if (lowerName.find("default_face") != std::string_view::npos)
    {
        return 4;
    }
    if (lowerName.find("default_helmet") != std::string_view::npos)
    {
        return 8;
    }
    if (lowerName.find("helmet") != std::string_view::npos || lowerName.find("head") != std::string_view::npos ||
        lowerName.find("face") != std::string_view::npos)
    {
        return 9;
    }
    return -1;
}

[[nodiscard]] bool MatchesRaceMesh(std::uint8_t raceCode, std::string_view lowerName) noexcept
{
    switch (raceCode)
    {
    case 0:
        return lowerName.find("belmale") != std::string_view::npos || lowerName.find("bm_") != std::string_view::npos;
    case 1:
        return lowerName.find("belfemale") != std::string_view::npos || lowerName.find("bf_") != std::string_view::npos;
    case 2:
        return lowerName.find("cormale") != std::string_view::npos || lowerName.find("cm_") != std::string_view::npos;
    case 3:
        return lowerName.find("corfemale") != std::string_view::npos || lowerName.find("cf_") != std::string_view::npos;
    default:
        return lowerName.find("acc") != std::string_view::npos;
    }
}

[[nodiscard]] bool FindAndParseMesh(const std::vector<assets::RfsArchive>& archives, std::string_view fileName,
                                    assets::MeshFile& outMesh)
{
    for (const assets::RfsArchive& ar : archives)
    {
        if (const auto idx = ar.Find(fileName))
        {
            if (auto m = assets::ParseMesh(ar.Data(*idx)))
            {
                outMesh = std::move(m).TakeValue();
                return !outMesh.objects.empty();
            }
        }
    }
    return false;
}

// Returns priority rank (1 = best, 0 = no match) for a given animation slot [0..8].
[[nodiscard]] std::uint8_t MatchAnimPriority(std::size_t slot, std::string_view upperName) noexcept
{
    switch (slot)
    {
    case 0: // PeaceIdle
        if (upperName.find("PEACE_STAND_NONE") != std::string_view::npos)
        {
            return 1;
        }
        if (upperName.find("COMBAT_STAND_NONE") != std::string_view::npos)
        {
            return 2;
        }
        return 0;
    case 1: // Move
        if (upperName.find("PEACE_FWRUN_NONE") != std::string_view::npos)
        {
            return 1;
        }
        if (upperName.find("PEACE_FWWALK_NONE") != std::string_view::npos)
        {
            return 2;
        }
        if (upperName.find("FWRUN") != std::string_view::npos)
        {
            return 3;
        }
        return 0;
    case 2: // Attack
        if (upperName.find("COMBAT_ATTACK_TSWORD") != std::string_view::npos)
        {
            return 1;
        }
        if (upperName.find("COMBAT_ATTACK_") != std::string_view::npos)
        {
            return 2;
        }
        return 0;
    case 3: // SkillCast
        return (upperName.find("COMBAT_SKILL_") != std::string_view::npos) ? 1 : 0;
    case 4: // Hit
        return (upperName.find("DAMAGE") != std::string_view::npos) ? 1 : 0;
    case 5: // Death
        if (upperName.find("_DEAD") != std::string_view::npos)
        {
            return 1;
        }
        if (upperName.find("DIE") != std::string_view::npos || upperName.find("DEAD") != std::string_view::npos)
        {
            return 2;
        }
        return 0;
    case 6: // Sit
        if (upperName.find("COMMON_SIT") != std::string_view::npos)
        {
            return 1;
        }
        return (upperName.find("SIT") != std::string_view::npos) ? 2 : 0;
    case 7: // Mount
        return (upperName.find("MOUNTIDLE") != std::string_view::npos) ? 1 : 0;
    case 8: // LobbyStand
        if (upperName.find("LOBBYSTAND") != std::string_view::npos)
        {
            return 1;
        }
        if (upperName.find("PEACE_STAND_NONE") != std::string_view::npos)
        {
            return 2;
        }
        return 0;
    default:
        return 0;
    }
}

void LoadRaceAnimations(const std::filesystem::path& aniDir, const PlayerRaceSpec& spec,
                        render::ModularRaceAsset& raceAsset, core::Log* log)
{
    std::error_code ec;
    if (!std::filesystem::exists(aniDir, ec))
    {
        return;
    }

    std::array<std::uint8_t, render::kMaxAnimStates> bestPrio{};
    bestPrio.fill(255u);

    const auto tryCandidate = [&](std::string_view upperName, std::span<const std::uint8_t> bytes)
    {
        if (!upperName.starts_with(spec.aniUpperPrefix))
        {
            return;
        }
        for (std::size_t slot = 0; slot < render::kMaxAnimStates; ++slot)
        {
            const std::uint8_t prio = MatchAnimPriority(slot, upperName);
            if (prio == 0 || prio >= bestPrio[slot])
            {
                continue;
            }
            if (auto parsed = assets::ParseAnimation(bytes))
            {
                if (!parsed.Value().tracks.empty())
                {
                    raceAsset.animations[slot] = std::move(parsed).TakeValue();
                    bestPrio[slot] = prio;
                }
            }
        }
    };

    for (const auto& entry : std::filesystem::directory_iterator(aniDir, ec))
    {
        if (!entry.is_regular_file(ec))
        {
            continue;
        }
        const std::string ext = core::ToLowerAscii(entry.path().extension().string());
        const std::string upperStem = ToUpperAscii(entry.path().filename().string());
        if (ext == ".rfs" && upperStem.starts_with(spec.rfsAniPrefix))
        {
            if (auto ar = assets::RfsArchive::Open(entry.path()))
            {
                const assets::RfsArchive& archive = ar.Value();
                for (std::size_t k = 0; k < archive.EntryCount(); ++k)
                {
                    const auto rfsEntry = archive.Entry(k);
                    const std::string upperEntry = ToUpperAscii(rfsEntry.name);
                    if (upperEntry.ends_with(".ANI"))
                    {
                        tryCandidate(upperEntry, archive.Data(k));
                    }
                }
            }
        }
        else if (ext == ".ani" && upperStem.starts_with(spec.aniUpperPrefix))
        {
            if (auto f = core::MappedFile::Open(entry.path()))
            {
                tryCandidate(upperStem, f.Value().Bytes());
            }
        }
    }

    if (raceAsset.animations[3].tracks.empty() && !raceAsset.animations[2].tracks.empty())
    {
        raceAsset.animations[3] = raceAsset.animations[2];
    }

    if (log != nullptr)
    {
        std::size_t loadedAnims = 0;
        for (const auto& anim : raceAsset.animations)
        {
            if (!anim.tracks.empty())
            {
                ++loadedAnims;
            }
        }
        if (raceAsset.animations[0].tracks.empty() || raceAsset.animations[1].tracks.empty() ||
            raceAsset.animations[2].tracks.empty() || raceAsset.animations[8].tracks.empty())
        {
            log->Format(core::LogLevel::Warn, "netprobe",
                        "race {} missing core animations (idle={} move={} atk={} lobby={})", spec.name,
                        raceAsset.animations[0].tracks.size(), raceAsset.animations[1].tracks.size(),
                        raceAsset.animations[2].tracks.size(), raceAsset.animations[8].tracks.size());
        }
        else
        {
            log->Format(core::LogLevel::Info, "netprobe", "race {} loaded {}/{} real .ANI slots", spec.name,
                        loadedAnims, render::kMaxAnimStates);
        }
    }
}

void LoadDefaultBodyParts(const std::filesystem::path& playerDir, const PlayerRaceSpec& spec,
                          const std::vector<assets::RfsArchive>& generalArchives,
                          render::ModularRaceAsset& raceAsset, std::unordered_set<std::string>& loadedMeshes,
                          std::uint32_t& outPartsLoaded)
{
    const std::string rfsName = std::string("DEFAULT") + spec.defaultTag + ".RFS";
    const std::filesystem::path meshRfsPath = playerDir / "Mesh" / rfsName;
    const std::filesystem::path texRfsPath = playerDir / "Tex" / rfsName;

    std::vector<assets::RfsArchive> texArchives;
    std::error_code ec;
    if (std::filesystem::exists(texRfsPath, ec))
    {
        if (auto tar = assets::RfsArchive::Open(texRfsPath))
        {
            texArchives.push_back(std::move(tar).TakeValue());
        }
    }

    if (!std::filesystem::exists(meshRfsPath, ec))
    {
        return;
    }
    auto mar = assets::RfsArchive::Open(meshRfsPath);
    if (!mar)
    {
        return;
    }

    const assets::RfsArchive& meshArchive = mar.Value();
    const std::filesystem::path playerTexDir = playerDir / "Tex";
    for (std::size_t k = 0; k < meshArchive.EntryCount(); ++k)
    {
        const auto entry = meshArchive.Entry(k);
        const std::string lowerName = core::ToLowerAscii(entry.name);
        if (!lowerName.ends_with(".msh"))
        {
            continue;
        }
        std::uint8_t slot = 0u;
        std::uint16_t baseId = 0u;
        if (lowerName.find("default_upper_") != std::string::npos)
        {
            slot = 0u;
            baseId = 8200u;
        }
        else if (lowerName.find("default_lower_") != std::string::npos)
        {
            slot = 1u;
            baseId = 8300u;
        }
        else if (lowerName.find("default_gloves_") != std::string::npos ||
                 lowerName.find("default_glove_") != std::string::npos)
        {
            slot = 2u;
            baseId = 8400u;
        }
        else if (lowerName.find("default_shoes_") != std::string::npos ||
                 lowerName.find("default_shoe_") != std::string::npos)
        {
            slot = 3u;
            baseId = 8500u;
        }
        else if (lowerName.find("default_face_") != std::string::npos)
        {
            slot = 4u;
            baseId = 8000u;
        }
        else if (lowerName.find("default_helmet_") != std::string::npos)
        {
            slot = 8u;
            baseId = 8100u;
        }
        else
        {
            continue;
        }
        auto parsed = assets::ParseMesh(meshArchive.Data(k));
        if (!parsed || parsed.Value().objects.empty())
        {
            continue;
        }

        render::ModularPartAsset part{};
        part.itemId = static_cast<std::uint16_t>(baseId + static_cast<std::uint16_t>(spec.raceCode) * 16u +
                                                 static_cast<std::uint16_t>(raceAsset.parts.size()));
        part.slot = slot;
        part.mesh = std::move(parsed).TakeValue();
        if (!ResolveTextureForMesh(part.mesh, texArchives, playerTexDir, part))
        {
            (void)ResolveTextureForMesh(part.mesh, generalArchives, playerTexDir, part);
        }

        const std::int32_t partIdx = static_cast<std::int32_t>(raceAsset.parts.size());
        const bool isDefault000 = lowerName.find("_000.") != std::string::npos;
        if (raceAsset.defaultPartIndices[slot] < 0 || isDefault000)
        {
            raceAsset.defaultPartIndices[slot] = partIdx;
        }
        loadedMeshes.insert(lowerName);
        raceAsset.parts.push_back(std::move(part));
        ++outPartsLoaded;
    }
}
} // namespace

bool DecodeDdsBytesToPart(std::span<const std::uint8_t> rawBytes, render::ModularPartAsset& outPart)
{
    const std::vector<std::uint8_t> dds = assets::UnlockedCopy(rawBytes);
    const auto info = assets::InspectDds(dds);
    if (!info)
    {
        return false;
    }
    const auto& di = info.Value();
    const std::uint32_t bw = std::max(1u, (di.width + 3u) / 4u);
    const std::uint32_t bh = std::max(1u, (di.height + 3u) / 4u);
    std::uint32_t fmt = 0;
    std::uint32_t pitch = 0;
    std::size_t mipBytes = 0;
    if (di.fourCC == assets::MakeFourCC('D', 'X', 'T', '1'))
    {
        fmt = 71;
        pitch = bw * 8u;
        mipBytes = static_cast<std::size_t>(pitch) * bh;
    }
    else if (di.fourCC == assets::MakeFourCC('D', 'X', 'T', '3'))
    {
        fmt = 74;
        pitch = bw * 16u;
        mipBytes = static_cast<std::size_t>(pitch) * bh;
    }
    else if (di.fourCC == assets::MakeFourCC('D', 'X', 'T', '5'))
    {
        fmt = 77;
        pitch = bw * 16u;
        mipBytes = static_cast<std::size_t>(pitch) * bh;
    }
    else if (di.fourCC == 0 && di.rgbBitCount == 32)
    {
        fmt = (di.rMask == 0x00FF0000u) ? 87u : 28u;
        pitch = di.width * 4u;
        mipBytes = static_cast<std::size_t>(pitch) * di.height;
    }
    if (fmt == 0 || di.dataOffset + mipBytes > dds.size())
    {
        return false;
    }
    outPart.texWidth = di.width;
    outPart.texHeight = di.height;
    outPart.texDxgiFormat = fmt;
    outPart.texRowPitch = pitch;
    outPart.texRgba8.assign(dds.begin() + static_cast<std::ptrdiff_t>(di.dataOffset),
                            dds.begin() + static_cast<std::ptrdiff_t>(di.dataOffset + mipBytes));
    return true;
}

bool ResolveTextureForMesh(const assets::MeshFile& mesh, const std::vector<assets::RfsArchive>& rfsList,
                           const std::filesystem::path& texDir, render::ModularPartAsset& outPart)
{
    std::error_code ec;
    for (const assets::MeshObject& obj : mesh.objects)
    {
        if (obj.record.texturePath.empty())
        {
            continue;
        }
        const std::filesystem::path tp(obj.record.texturePath);
        const std::string exactName = tp.filename().string();
        const std::string stem = core::ToLowerAscii(tp.stem().string());
        if (stem.empty())
        {
            continue;
        }
        const std::array<std::string, 5> candidates{stem + ".rft", stem + ".RFT", stem + ".dds", stem + ".DDS",
                                                    exactName};
        for (const assets::RfsArchive& ar : rfsList)
        {
            for (const std::string& cand : candidates)
            {
                if (const auto tIdx = ar.Find(cand))
                {
                    if (DecodeDdsBytesToPart(ar.Data(*tIdx), outPart))
                    {
                        return true;
                    }
                }
            }
        }
        for (const assets::RfsArchive& ar : rfsList)
        {
            for (std::size_t k = 0; k < ar.EntryCount(); ++k)
            {
                const auto entry = ar.Entry(k);
                const std::string estem = core::ToLowerAscii(std::filesystem::path(entry.name).stem().string());
                if (estem == stem && DecodeDdsBytesToPart(ar.Data(k), outPart))
                {
                    return true;
                }
            }
        }
        if (!texDir.empty() && std::filesystem::exists(texDir, ec))
        {
            for (const std::string& cand : candidates)
            {
                const std::filesystem::path loosePath = texDir / cand;
                if (std::filesystem::exists(loosePath, ec))
                {
                    if (auto f = core::MappedFile::Open(loosePath))
                    {
                        if (DecodeDdsBytesToPart(f.Value().Bytes(), outPart))
                        {
                            return true;
                        }
                    }
                }
            }
        }
    }
    return false;
}

void LoadPlayerRacesFromInstall(const std::filesystem::path& clientRoot, const data::LoadedResourceTable* resTable,
                                render::ModularCharacterRenderer& renderer, std::uint32_t& outRacesLoaded,
                                std::uint32_t& outPartsLoaded, core::Log* log)
{
    const std::filesystem::path playerDir = clientRoot / "Character" / "Player";
    const std::filesystem::path boneDir = playerDir / "Bone";
    const std::filesystem::path aniDir = playerDir / "Ani";

    std::vector<assets::RfsArchive> archives;
    OpenArchivesRecursive(playerDir / "Mesh", archives);
    OpenArchivesRecursive(playerDir / "Tex", archives);
    OpenArchivesRecursive(clientRoot / "item" / "Armor", archives);

    std::vector<assets::RfsArchive> weaponArchives;
    OpenNumberedArchives(clientRoot / "item" / "Weapon" / "Mesh", "WEM", 5u, weaponArchives);
    OpenNumberedArchives(clientRoot / "item" / "Weapon" / "Tex", "WET", 5u, weaponArchives);
    OpenArchivesRecursive(clientRoot / "item" / "Shield", weaponArchives);

    std::error_code ec;
    for (const PlayerRaceSpec& spec : kPlayerRaceSpecs)
    {
        render::ModularRaceAsset raceAsset;
        raceAsset.name = spec.name;

        std::filesystem::path bnPath = boneDir / spec.boneFile;
        if (!std::filesystem::exists(bnPath, ec))
        {
            bnPath = boneDir / "BelMale.bn";
        }
        if (auto f = core::MappedFile::Open(bnPath))
        {
            if (auto skel = assets::ParseSkeleton(f.Value().Bytes()))
            {
                raceAsset.skeleton = std::move(skel).TakeValue();
            }
        }
        if (raceAsset.skeleton.bones.empty())
        {
            renderer.RegisterSyntheticTestRace(spec.raceCode);
            continue;
        }

        LoadRaceAnimations(aniDir, spec, raceAsset, log);

        std::unordered_set<std::string> loadedMeshes;
        LoadDefaultBodyParts(playerDir, spec, archives, raceAsset, loadedMeshes, outPartsLoaded);

        if (resTable != nullptr)
        {
            std::size_t loadedForRace = 0;
            constexpr std::size_t kMaxArmorPartsPerRace = 80;
            for (const data::ResourceGroup grp : {data::ResourceGroup::Player, data::ResourceGroup::Item})
            {
                const std::size_t itemCount = resTable->table.MeshCount(grp);
                for (std::size_t i = 0; i < itemCount && loadedForRace < kMaxArmorPartsPerRace; ++i)
                {
                    const data::ResourceMesh rm = resTable->table.Mesh(grp, i);
                    if (rm.meshFile.empty())
                    {
                        continue;
                    }
                    const std::string mf = core::ToLowerAscii(rm.meshFile);
                    if (!MatchesRaceMesh(spec.raceCode, mf) || loadedMeshes.contains(mf))
                    {
                        continue;
                    }
                    const std::int32_t slot = ClassifyPlayerSlot(mf);
                    if (slot < 0)
                    {
                        continue;
                    }
                    render::ModularPartAsset part{};
                    part.itemId = static_cast<std::uint16_t>(rm.id);
                    part.slot = static_cast<std::uint8_t>(slot);
                    if (FindAndParseMesh(archives, rm.meshFile, part.mesh))
                    {
                        const std::filesystem::path texDir =
                            !rm.textureDirectory.empty() ? (clientRoot / rm.textureDirectory) : (playerDir / "Tex");
                        (void)ResolveTextureForMesh(part.mesh, archives, texDir, part);
                        const std::size_t uSlot = static_cast<std::size_t>(slot);
                        if (slot != 5 && slot != 9 && raceAsset.defaultPartIndices[uSlot] < 0)
                        {
                            raceAsset.defaultPartIndices[uSlot] = static_cast<std::int32_t>(raceAsset.parts.size());
                        }
                        loadedMeshes.insert(mf);
                        raceAsset.parts.push_back(std::move(part));
                        ++loadedForRace;
                        ++outPartsLoaded;
                    }
                }
            }
        }

        if (raceAsset.parts.empty())
        {
            render::ModularPartAsset fallback{};
            fallback.itemId = 1;
            if (!FindAndParseMesh(archives, spec.fallbackMesh, fallback.mesh))
            {
                for (const assets::RfsArchive& ar : archives)
                {
                    bool done = false;
                    for (std::size_t k = 0; k < ar.EntryCount() && !done; ++k)
                    {
                        const auto entry = ar.Entry(k);
                        if (entry.name.ends_with(".msh") || entry.name.ends_with(".MSH"))
                        {
                            if (auto m = assets::ParseMesh(ar.Data(k)))
                            {
                                fallback.mesh = std::move(m).TakeValue();
                                done = !fallback.mesh.objects.empty();
                            }
                        }
                    }
                    if (done)
                    {
                        break;
                    }
                }
            }
            if (!fallback.mesh.objects.empty())
            {
                (void)ResolveTextureForMesh(fallback.mesh, archives, playerDir / "Tex", fallback);
                raceAsset.defaultPartIndices[0] = 0;
                raceAsset.parts.push_back(std::move(fallback));
                ++outPartsLoaded;
            }
        }

        // Load sample 3D weapon in slot 5 (leave defaultPartIndices[5] = -1 so unarmed characters stay unarmed).
        {
            assets::MeshFile wpnMesh;
            if (FindAndParseMesh(weaponArchives, spec.sampleWeaponMesh, wpnMesh))
            {
                render::ModularPartAsset wpart{};
                wpart.itemId = static_cast<std::uint16_t>(9000u + spec.raceCode);
                wpart.slot = 5u;
                wpart.mesh = std::move(wpnMesh);
                (void)ResolveTextureForMesh(wpart.mesh, weaponArchives, clientRoot / "item" / "Weapon" / "Tex", wpart);
                raceAsset.parts.push_back(std::move(wpart));
                ++outPartsLoaded;
            }
            raceAsset.defaultPartIndices[5] = -1;
        }

        if (raceAsset.parts.empty())
        {
            renderer.RegisterSyntheticTestRace(spec.raceCode);
        }
        else
        {
            renderer.RegisterRace(spec.raceCode, std::move(raceAsset));
            ++outRacesLoaded;
        }
    }
}
} // namespace synaptix::app
