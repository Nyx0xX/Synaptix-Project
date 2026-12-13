#include "audio/detail/AudioInternal.h"

#include "core/File.h"
#include "core/Text.h"

#include <algorithm>
#include <array>
#include <format>
#include <unordered_set>

namespace synaptix::audio
{
void AudioEngine::RegisterWave(std::uint32_t id, std::string_view relativePath, bool loop)
{
    WaveEntry entry;
    entry.id = id;
    entry.path = detail::NormalizeRelativeAssetPath(relativePath);
    entry.loop = loop;
    const std::string normalizedPath = entry.path;
    waves_[id] = std::move(entry);

    if (detail::ContainsAsciiCaseInsensitive(normalizedPath, "snd/weapon/") ||
        detail::ContainsAsciiCaseInsensitive(normalizedPath, "snd/sweep/"))
    {
        detail::InsertSortedUnique(weaponWaveIds_, id);
    }
    if (detail::ContainsAsciiCaseInsensitive(normalizedPath, "snd/skill/") ||
        detail::ContainsAsciiCaseInsensitive(normalizedPath, "snd/cskill/"))
    {
        detail::InsertSortedUnique(skillWaveIds_, id);
    }
    if (detail::ContainsAsciiCaseInsensitive(normalizedPath, "snd/force/"))
    {
        detail::InsertSortedUnique(forceWaveIds_, id);
    }
    if (detail::ContainsAsciiCaseInsensitive(normalizedPath, "snd/mob/"))
    {
        detail::InsertSortedUnique(mobAllWaveIds_, id);
        if (detail::ContainsAsciiCaseInsensitive(normalizedPath, "scream") ||
            detail::ContainsAsciiCaseInsensitive(normalizedPath, "idle") ||
            detail::ContainsAsciiCaseInsensitive(normalizedPath, "waid") ||
            detail::ContainsAsciiCaseInsensitive(normalizedPath, "peid"))
        {
            detail::InsertSortedUnique(mobAggroWaveIds_, id);
        }
        if (detail::ContainsAsciiCaseInsensitive(normalizedPath, "attack") ||
            detail::ContainsAsciiCaseInsensitive(normalizedPath, "waat"))
        {
            detail::InsertSortedUnique(mobAttackWaveIds_, id);
        }
        if (detail::ContainsAsciiCaseInsensitive(normalizedPath, "damage") ||
            detail::ContainsAsciiCaseInsensitive(normalizedPath, "wada"))
        {
            detail::InsertSortedUnique(mobHitWaveIds_, id);
        }
        if (detail::ContainsAsciiCaseInsensitive(normalizedPath, "die") ||
            detail::ContainsAsciiCaseInsensitive(normalizedPath, "wadi"))
        {
            detail::InsertSortedUnique(mobDieWaveIds_, id);
        }
    }
}

void AudioEngine::RebuildSfxCategoryPools()
{
    weaponWaveIds_.clear();
    skillWaveIds_.clear();
    forceWaveIds_.clear();
    mobAllWaveIds_.clear();
    mobAggroWaveIds_.clear();
    mobAttackWaveIds_.clear();
    mobHitWaveIds_.clear();
    mobDieWaveIds_.clear();

    for (const auto& [id, entry] : waves_)
    {
        const std::string_view p = entry.path;
        if (detail::ContainsAsciiCaseInsensitive(p, "snd/weapon/") ||
            detail::ContainsAsciiCaseInsensitive(p, "snd/sweep/"))
        {
            weaponWaveIds_.push_back(id);
        }
        if (detail::ContainsAsciiCaseInsensitive(p, "snd/skill/") ||
            detail::ContainsAsciiCaseInsensitive(p, "snd/cskill/"))
        {
            skillWaveIds_.push_back(id);
        }
        if (detail::ContainsAsciiCaseInsensitive(p, "snd/force/"))
        {
            forceWaveIds_.push_back(id);
        }
        if (detail::ContainsAsciiCaseInsensitive(p, "snd/mob/"))
        {
            mobAllWaveIds_.push_back(id);
            if (detail::ContainsAsciiCaseInsensitive(p, "scream") ||
                detail::ContainsAsciiCaseInsensitive(p, "idle") ||
                detail::ContainsAsciiCaseInsensitive(p, "waid") ||
                detail::ContainsAsciiCaseInsensitive(p, "peid"))
            {
                mobAggroWaveIds_.push_back(id);
            }
            if (detail::ContainsAsciiCaseInsensitive(p, "attack") ||
                detail::ContainsAsciiCaseInsensitive(p, "waat"))
            {
                mobAttackWaveIds_.push_back(id);
            }
            if (detail::ContainsAsciiCaseInsensitive(p, "damage") ||
                detail::ContainsAsciiCaseInsensitive(p, "wada"))
            {
                mobHitWaveIds_.push_back(id);
            }
            if (detail::ContainsAsciiCaseInsensitive(p, "die") ||
                detail::ContainsAsciiCaseInsensitive(p, "wadi"))
            {
                mobDieWaveIds_.push_back(id);
            }
        }
    }

    std::sort(weaponWaveIds_.begin(), weaponWaveIds_.end());
    std::sort(skillWaveIds_.begin(), skillWaveIds_.end());
    std::sort(forceWaveIds_.begin(), forceWaveIds_.end());
    std::sort(mobAllWaveIds_.begin(), mobAllWaveIds_.end());
    std::sort(mobAggroWaveIds_.begin(), mobAggroWaveIds_.end());
    std::sort(mobAttackWaveIds_.begin(), mobAttackWaveIds_.end());
    std::sort(mobHitWaveIds_.begin(), mobHitWaveIds_.end());
    std::sort(mobDieWaveIds_.begin(), mobDieWaveIds_.end());
}

void AudioEngine::RegisterBgm(std::uint32_t id, std::string_view relativePath)
{
    bgms_[id] = detail::NormalizeRelativeAssetPath(relativePath);
}

bool AudioEngine::IsWaveLooping(std::uint32_t id) const noexcept
{
    const auto it = waves_.find(id);
    return it != waves_.end() && it->second.loop;
}

std::uint32_t AudioEngine::ActiveLoopingVoiceCount() const noexcept
{
    std::uint32_t count = 0;
    for (const ActiveVoice& voice : activeVoices_)
    {
        if (voice.loop)
        {
            ++count;
        }
    }
    return count;
}

void AudioEngine::ScanBgmDirectory()
{
    discoveredBgms_.clear();
    if (assetRoot_.empty())
    {
        return;
    }
    const std::filesystem::path bgmDir = assetRoot_ / "Snd" / "BGM";
    std::error_code ec;
    if (!std::filesystem::is_directory(bgmDir, ec))
    {
        return;
    }
    for (const auto& entry : std::filesystem::directory_iterator(bgmDir, ec))
    {
        if (ec)
        {
            break;
        }
        std::error_code fileEc;
        if (!entry.is_regular_file(fileEc))
        {
            continue;
        }
        const std::string ext = core::WideToUtf8(entry.path().extension().wstring());
        if (core::EqualsIgnoreCaseAscii(ext, ".mp3") || core::EqualsIgnoreCaseAscii(ext, ".wav"))
        {
            discoveredBgms_.push_back("Snd/BGM/" + core::WideToUtf8(entry.path().filename().wstring()));
        }
    }
    std::sort(discoveredBgms_.begin(), discoveredBgms_.end());
}

bool AudioEngine::AssetFileExists(std::string_view relativePath) const noexcept
{
    if (assetRoot_.empty() || relativePath.empty())
    {
        return false;
    }
    std::error_code ec;
    return std::filesystem::exists(assetRoot_ / relativePath, ec);
}

std::size_t AudioEngine::LoadInstallSoundLists()
{
    if (assetRoot_.empty())
    {
        return 0u;
    }
    ScanBgmDirectory();

    std::size_t loadedCount = 0u;
    std::error_code ec;

    const std::filesystem::path wavePath = assetRoot_ / "Snd" / "waveList.spt";
    if (std::filesystem::exists(wavePath, ec))
    {
        if (const auto bytes = core::ReadFile(wavePath); bytes)
        {
            const std::vector<detail::ParsedSoundEntry> entries =
                detail::ParseSoundListText(bytes.Value(), "[WaveList]", /*acceptLoop*/ true);
            std::unordered_set<std::uint32_t> seenIds;
            seenIds.reserve(entries.size());
            for (const detail::ParsedSoundEntry& e : entries)
            {
                if (!seenIds.insert(e.id).second)
                {
                    continue; // Native R-AUDIO-01: first entry with matching ID wins
                }
                WaveEntry we;
                we.id = e.id;
                we.path = e.path;
                we.loop = e.loop;
                waves_.try_emplace(e.id, std::move(we));
                ++loadedCount;
            }
        }
    }

    ec.clear();
    const std::filesystem::path bgmPath = assetRoot_ / "Snd" / "BGMList.spt";
    if (std::filesystem::exists(bgmPath, ec))
    {
        if (const auto bytes = core::ReadFile(bgmPath); bytes)
        {
            const std::vector<detail::ParsedSoundEntry> entries =
                detail::ParseSoundListText(bytes.Value(), "[BGMList]", /*acceptLoop*/ false);
            std::unordered_set<std::uint32_t> seenIds;
            seenIds.reserve(entries.size());
            for (const detail::ParsedSoundEntry& e : entries)
            {
                if (!seenIds.insert(e.id).second)
                {
                    continue;
                }
                bgms_.try_emplace(e.id, e.path);
                ++loadedCount;
            }
        }
    }

    // Rebind Transport Ship horn IDs (2744021/2744022) to real Snd/ambience/Ship_00/01.wav when Snd/Real/Ship_00 is absent.
    const auto ensureFallbackWave = [&](UiSoundId id, std::string_view fallbackPath)
    {
        const std::uint32_t raw = static_cast<std::uint32_t>(id);
        const auto it = waves_.find(raw);
        const bool existingOk = (it != waves_.end()) && AssetFileExists(it->second.path);
        if (!existingOk && AssetFileExists(fallbackPath))
        {
            WaveEntry we;
            we.id = raw;
            we.path = std::string(fallbackPath);
            we.loop = false;
            waves_[raw] = std::move(we);
        }
    };
    ensureFallbackWave(UiSoundId::TransportShipDepart, "Snd/ambience/Ship_00.wav");
    ensureFallbackWave(UiSoundId::TransportShipArrive, "Snd/ambience/Ship_01.wav");

    // Bind distinct on-disk surface footstep WAVs (Stone/Metal/Grass) over WaveList.spt placeholder slots.
    const auto bindFootstepWave = [&](std::uint32_t id, std::string_view preferredPath)
    {
        if (AssetFileExists(preferredPath))
        {
            WaveEntry we;
            we.id = id;
            we.path = std::string(preferredPath);
            we.loop = false;
            waves_[id] = std::move(we);
        }
    };
    bindFootstepWave(277003u, "Snd/Character/Move/GravelWalk_01.wav"); // Stone walk
    bindFootstepWave(277013u, "Snd/Character/Move/GravelRun_01.wav");  // Stone run
    bindFootstepWave(277006u, "Snd/Character/Move/AWalk_00.wav");      // Metal walk
    bindFootstepWave(277014u, "Snd/Character/Move/AWalk_00.wav");      // Metal run
    bindFootstepWave(277009u, "Snd/Character/Move/CWALK_00.wav");      // Grass walk
    bindFootstepWave(277011u, "Snd/Character/Move/BWalk_00.wav");      // Grass run

    // Register looping weather ambient waves from verified on-disk Snd/ambience/* WAVs.
    const auto bindWeatherWave = [&](WeatherAudioType type, std::string_view path)
    {
        const std::uint32_t id = ResolveWeatherWaveId(type);
        if (id != 0u && AssetFileExists(path))
        {
            WaveEntry we;
            we.id = id;
            we.path = std::string(path);
            we.loop = true;
            waves_[id] = std::move(we);
        }
    };
    bindWeatherWave(WeatherAudioType::Rain, "Snd/ambience/Rain_00.wav");
    bindWeatherWave(WeatherAudioType::Snow, "Snd/ambience/Snow_Wind_00.wav");
    bindWeatherWave(WeatherAudioType::Wind, "Snd/ambience/Wind_00.wav");
    bindWeatherWave(WeatherAudioType::Ash, "Snd/ambience/Volcano_00.wav");

    // Bind CUnitProc MAU model-156 thruster IDs (101508/101504/101505 sub_764790) to real on-disk Unit booster WAVs.
    const auto bindMau156Wave = [&](std::uint32_t id, std::string_view path, bool loop)
    {
        if (!waves_.contains(id) && AssetFileExists(path))
        {
            WaveEntry we;
            we.id = id;
            we.path = std::string(path);
            we.loop = loop;
            waves_[id] = std::move(we);
        }
    };
    bindMau156Wave(kMau156ThrusterLoopSoundId, "Snd/Unit/CLASS02/GOLIATH_COMBAT_BOOSTER.wav", true);
    bindMau156Wave(kMau156ThrusterBurstSoundId, "Snd/Unit/CATAPULT/CATAPULT_COMBAT_BOOSTER.wav", false);
    bindMau156Wave(kMau156SiegeImpactSoundId, "Snd/Unit/CLASS02/GOLIATH_PEACE_GETOFF.wav", false);

    RebuildSfxCategoryPools();
    return loadedCount;
}

std::string AudioEngine::ResolveTitleBgmPath() const
{
    static constexpr std::array<std::string_view, 4> kTitleCandidates = {
        "Snd/BGM/Title.mp3",
        "Snd/BGM/Title_00.mp3",
        "Snd/BGM/Title_Login_00.mp3",
        "Snd/BGM/1_RF_Online_ONE.mp3",
    };
    if (!assetRoot_.empty())
    {
        for (const std::string_view candidate : kTitleCandidates)
        {
            if (AssetFileExists(candidate))
            {
                return std::string(candidate);
            }
        }
        for (const std::string& path : discoveredBgms_)
        {
            if (detail::ContainsAsciiCaseInsensitive(path, "title"))
            {
                return path;
            }
        }
        if (!discoveredBgms_.empty())
        {
            return discoveredBgms_.front();
        }
    }
    return "Snd/BGM/Title.mp3";
}

std::string AudioEngine::ResolveZoneBgmPath(std::uint16_t mapIndex, bool inTownBox) const
{
    const std::uint32_t lookupId = inTownBox ? 0u : static_cast<std::uint32_t>(mapIndex + 1u);
    if (const auto it = bgms_.find(lookupId); it != bgms_.end())
    {
        if (assetRoot_.empty() || AssetFileExists(it->second))
        {
            return it->second;
        }
    }

    if (assetRoot_.empty())
    {
        return std::format("Snd/BGM/Zone_{:02}.mp3", mapIndex);
    }

    if (inTownBox)
    {
        static constexpr std::array<std::array<std::string_view, 2>, 3> kTownCandidates = {{
            {"Snd/BGM/Belato_Base_00.mp3", "Snd/BGM/Belato_Base01.mp3"},
            {"Snd/BGM/Cora_Base_00.mp3", "Snd/BGM/Cora_Base01.mp3"},
            {"Snd/BGM/Accretia_Base_00.mp3", "Snd/BGM/ACCRETIA_Base01.mp3"},
        }};
        for (const std::string_view candidate : kTownCandidates[mapIndex % 3u])
        {
            if (AssetFileExists(candidate))
            {
                return std::string(candidate);
            }
        }
        for (const std::string& path : discoveredBgms_)
        {
            if (detail::ContainsAsciiCaseInsensitive(path, "base"))
            {
                return path;
            }
        }
    }
    else
    {
        static constexpr std::array<std::array<std::string_view, 2>, 11> kFieldCandidates = {{
            {"Snd/BGM/Belato_Field_00.mp3", "Snd/BGM/Belato_Field01.mp3"},
            {"Snd/BGM/Cora_Base_00.mp3", "Snd/BGM/NeutralCS2_00.mp3"},
            {"Snd/BGM/Accretia_Field_00.mp3", "Snd/BGM/ACCRETIA_Field01.mp3"},
            {"Snd/BGM/NeutralBS2_00.mp3", "Snd/BGM/Belato_Neutrality_00.mp3"},
            {"Snd/BGM/NeutralCS2_00.mp3", "Snd/BGM/neutralCS2.mp3"},
            {"Snd/BGM/NeutralAS2_00.mp3", "Snd/BGM/neutralAS2.mp3"},
            {"Snd/BGM/Sette_Field.mp3", "Snd/BGM/Sette_Battle_00.mp3"},
            {"Snd/BGM/Cauldron_Field_00.mp3", "Snd/BGM/Cauldron_Field.mp3"},
            {"Snd/BGM/Platform_00.mp3", "Snd/BGM/Platform01.mp3"},
            {"Snd/BGM/Transport_00.mp3", "Snd/BGM/Transport01.mp3"},
            {"Snd/BGM/Battle_Dungeon_Field_00.mp3", "Snd/BGM/Quest_Field_00.mp3"},
        }};
        const auto& pair = kFieldCandidates[mapIndex % kFieldCandidates.size()];
        for (const std::string_view candidate : pair)
        {
            if (AssetFileExists(candidate))
            {
                return std::string(candidate);
            }
        }
    }

    if (!discoveredBgms_.empty())
    {
        return discoveredBgms_[mapIndex % discoveredBgms_.size()];
    }
    return std::format("Snd/BGM/Zone_{:02}.mp3", mapIndex);
}

std::string AudioEngine::ResolveBattleBgmPath() const
{
    if (assetRoot_.empty())
    {
        return "Snd/BGM/Battle.mp3";
    }
    static constexpr std::array<std::string_view, 8> kBattleCandidates = {
        "Snd/BGM/Battle.mp3",
        "Snd/BGM/Battle_00.mp3",
        "Snd/BGM/Battle00.mp3",
        "Snd/BGM/Battle_01.mp3",
        "Snd/BGM/Battle01.mp3",
        "Snd/BGM/Sette_Battle_00.mp3",
        "Snd/BGM/Belato_Battle_00.mp3",
        "Snd/BGM/Battle_Dungeon_00.mp3",
    };
    for (const std::string_view candidate : kBattleCandidates)
    {
        if (AssetFileExists(candidate))
        {
            return std::string(candidate);
        }
    }
    for (const auto& [id, path] : bgms_)
    {
        (void)id;
        if (detail::ContainsAsciiCaseInsensitive(path, "battle") && AssetFileExists(path))
        {
            return path;
        }
    }
    for (const std::string& path : discoveredBgms_)
    {
        if (detail::ContainsAsciiCaseInsensitive(path, "battle"))
        {
            return path;
        }
    }
    if (!discoveredBgms_.empty())
    {
        return discoveredBgms_.front();
    }
    return "Snd/BGM/Battle_00.mp3";
}

bool AudioEngine::PlayWindowSound(bool open, float nowSec)
{
    return PlayUiSound(open ? UiSoundId::WindowOpen : UiSoundId::WindowClose, nowSec);
}

bool AudioEngine::PlayEquipSound(bool equip, float nowSec)
{
    return PlayUiSound(equip ? UiSoundId::EquipItem : UiSoundId::ItemHold, nowSec);
}

bool AudioEngine::PlayUpgradeSound(bool success, float nowSec)
{
    return PlayUiSound(success ? UiSoundId::UpgradeSuccess : UiSoundId::UpgradeFail, nowSec);
}

bool AudioEngine::PlayCraftSound(bool success, float nowSec)
{
    return PlayUiSound(success ? UiSoundId::CraftSuccess : UiSoundId::CraftFail, nowSec);
}

bool AudioEngine::PlayCombineSound(bool success, float nowSec)
{
    return PlayUiSound(success ? UiSoundId::CombineSuccess : UiSoundId::CombineFail, nowSec);
}

bool AudioEngine::PlayLevelUpSound(std::uint8_t raceCode, float nowSec)
{
    const bool played = PlayUiSound(static_cast<UiSoundId>(ResolveLevelUpSoundId(raceCode)), nowSec);
    if (played)
    {
        TriggerBgmDuck(AudioDuckReason::LevelUpFanfare);
    }
    return played;
}

bool AudioEngine::PlayTradeSound(bool completed, float nowSec)
{
    return PlayUiSound(completed ? UiSoundId::LootItem : UiSoundId::TradeOrInvite, nowSec);
}

bool AudioEngine::PlayUtsChimeSound(bool completed, float nowSec)
{
    return PlayUiSound(completed ? UiSoundId::LootItem : UiSoundId::TradeOrInvite, nowSec);
}

bool AudioEngine::PlayMailChimeSound(float nowSec)
{
    return PlayUiSound(UiSoundId::MessengerAlert, nowSec);
}

bool AudioEngine::PlayLootSound(bool rare, float nowSec)
{
    return PlayUiSound(rare ? UiSoundId::RareLootItem : UiSoundId::LootItem, nowSec);
}

bool AudioEngine::PlayItemDropSound(std::uint8_t itemTableCode, bool isUnique, const core::Vec3& pos,
                                    const core::Vec3& listenerPos, float nowSec)
{
    UiSoundId id = UiSoundId::DropMiscItem;
    if (isUnique)
    {
        id = UiSoundId::DropUniqueItem;
    }
    else if (itemTableCode == 6u)
    {
        id = UiSoundId::DropWeapon;
    }
    else if ((itemTableCode >= 1u && itemTableCode <= 5u) || itemTableCode == 7u || itemTableCode == 8u)
    {
        id = UiSoundId::DropArmor;
    }
    else if (itemTableCode == 13u || itemTableCode == 17u)
    {
        id = UiSoundId::DropConsumable;
    }
    else if (itemTableCode == 14u)
    {
        id = UiSoundId::DropForceScroll;
    }
    return Play3dSoundWithPriority(static_cast<std::uint32_t>(id), pos, listenerPos, nowSec, 0.55f,
                                   isUnique ? VoicePriority::Critical : VoicePriority::Combat);
}

std::uint32_t AudioEngine::ResolveWeaponSwingSoundId(std::uint8_t weaponType) const noexcept
{
    // Verified native RF Online 4.15 WaveList.spt weapon swing IDs indexed by weaponType:
    // 0=Knife, 1=Sword, 2=Axe, 3=Mace, 4=Spear, 5=Bow, 6=Gun, 7=Launcher,
    // 8=Throw, 9=Staff, 10=Crossbow, 11=Mining, 12=BeamMelee, 13=BeamGun, 14=Rifle, 15=Machinegun
    static constexpr std::array<std::uint32_t, 16> kWeaponPrimaryIds = {
        260150u,     // Snd/Weapon/knife/RKNIFE_00.WAV
        260050u,     // Snd/Weapon/sword/TSWORD_00.WAV
        260300u,     // Snd/Weapon/axe/RAXE_00.WAV
        260500u,     // Snd/Weapon/mace/RMACE_00.WAV
        260700u,     // Snd/Weapon/spear/TSPEAR_00.WAV
        265550u,     // Snd/Weapon/bow/BOW_00.WAV
        260850u,     // Snd/Weapon/Gun/Gun_00.wav
        0x31410ED3u, // Snd/Weapon/Launcher/launcher_00.wav
        260250u,     // Snd/Weapon/thow/knifethow_00.wav
        260600u,     // Snd/Weapon/staff/RSTAFF_00.WAV
        0xEFFF0007u, // Snd/Weapon/Crossbow/Crossbow_00.wav
        261400u,     // Snd/Weapon/mining/Mining_00.WAV
        261500u,     // Snd/Weapon/m_Beam/BeamAxe_00.wav
        100520u,     // Snd/Weapon/S_Beam/beamgun_00.wav
        260950u,     // Snd/Weapon/Rifle/Rifle_00.WAV
        261100u,     // Snd/Weapon/Machinegun/Machinegun_00.WAV
    };

    const std::uint32_t primary = kWeaponPrimaryIds[weaponType % kWeaponPrimaryIds.size()];
    if (waves_.contains(primary))
    {
        return primary;
    }
    if (!weaponWaveIds_.empty())
    {
        return weaponWaveIds_[weaponType % weaponWaveIds_.size()];
    }
    return primary;
}

std::uint32_t AudioEngine::ResolveSkillCastSoundId(std::uint32_t skillCode) const noexcept
{
    if (waves_.contains(skillCode))
    {
        return skillCode;
    }

    // Native WaveList.spt skill block: 0x30000000 + (index * 0x10)
    const std::uint32_t hexSkillCandidate = 0x30000000u + (skillCode & 0xFFFFu) * 0x10u;
    if (waves_.contains(hexSkillCandidate))
    {
        return hexSkillCandidate;
    }

    // Native WaveList.spt force block: 100..3999 (stride 6)
    const std::uint32_t forceCandidate = 100u + (skillCode & 0xFFu) * 6u;
    if (skillCode >= 100u && skillCode < 4000u)
    {
        if (waves_.contains(forceCandidate))
        {
            return forceCandidate;
        }
        if (!forceWaveIds_.empty())
        {
            return forceWaveIds_[skillCode % forceWaveIds_.size()];
        }
    }

    if (!skillWaveIds_.empty())
    {
        return skillWaveIds_[skillCode % skillWaveIds_.size()];
    }
    if (!forceWaveIds_.empty())
    {
        return forceWaveIds_[skillCode % forceWaveIds_.size()];
    }
    return hexSkillCandidate;
}

std::uint32_t AudioEngine::ResolveMonsterVoiceSoundId(std::uint32_t monsterModelCode,
                                                      std::uint8_t kind) const noexcept
{
    // Native WaveList.spt Mob block starts at 95000 (stride 40/120):
    // +0/+1 = attack, +9/+10 = hit/damage, +11/+12/+13 = die, +30/+33 = aggro/waridle/peaceidle
    static constexpr std::array<std::array<std::uint32_t, 3>, 4> kKindOffsets = {{
        {30u, 33u, 0u},  // 0 = aggro
        {0u, 1u, 2u},    // 1 = attack
        {9u, 10u, 0u},   // 2 = hit
        {11u, 12u, 13u}, // 3 = die
    }};
    const std::uint8_t k = static_cast<std::uint8_t>(kind & 3u);
    const auto& offsets = kKindOffsets[k];

    const std::uint32_t slot = monsterModelCode & 0xFFFFu;
    const std::uint32_t base40 = 95000u + slot * 40u;
    for (const std::uint32_t off : offsets)
    {
        if (waves_.contains(base40 + off))
        {
            return base40 + off;
        }
    }
    const std::uint32_t base120 = 95000u + slot * 120u;
    for (const std::uint32_t off : offsets)
    {
        if (waves_.contains(base120 + off))
        {
            return base120 + off;
        }
    }

    const std::vector<std::uint32_t>* pool = nullptr;
    switch (k)
    {
    case 0u: pool = &mobAggroWaveIds_; break;
    case 1u: pool = &mobAttackWaveIds_; break;
    case 2u: pool = &mobHitWaveIds_; break;
    default: pool = &mobDieWaveIds_; break;
    }
    if (pool != nullptr && !pool->empty())
    {
        return (*pool)[monsterModelCode % pool->size()];
    }
    if (!mobAllWaveIds_.empty())
    {
        return mobAllWaveIds_[(monsterModelCode * 4u + k) % mobAllWaveIds_.size()];
    }
    return 95000u + (monsterModelCode % 256u) * 40u + offsets[0];
}

bool AudioEngine::PlayWeaponSwingSound(std::uint8_t weaponType, const core::Vec3& pos, const core::Vec3& listenerPos,
                                       float nowSec)
{
    const std::uint32_t soundId = ResolveWeaponSwingSoundId(weaponType);
    return Play3dSoundWithPriority(soundId, pos, listenerPos, nowSec, 0.45f, VoicePriority::Combat);
}

std::uint32_t AudioEngine::ResolveSkillHitSoundId(std::uint32_t skillCode) const noexcept
{
    // Native WaveList.spt skill hit/impact offset is +3 (e.g. 0x30000003 SHININGCUT_02, 0x30000013 BLOW_02).
    const std::uint32_t directHit = skillCode + 3u;
    if (waves_.contains(directHit))
    {
        return directHit;
    }
    const std::uint32_t hexHit = 0x30000003u + (skillCode & 0xFFFFu) * 0x10u;
    if (waves_.contains(hexHit))
    {
        return hexHit;
    }
    if (!skillWaveIds_.empty())
    {
        return skillWaveIds_[(skillCode + 3u) % skillWaveIds_.size()];
    }
    return hexHit;
}

std::uint32_t AudioEngine::ResolveForceCastSoundId(std::uint32_t forceCode) const noexcept
{
    // Native WaveList.spt force block: 100..3999 (stride 6; +0 cast, +1 activate/buff).
    if (forceCode >= 100u && forceCode < 4000u && waves_.contains(forceCode))
    {
        return forceCode;
    }
    const std::uint32_t candidate = 100u + (forceCode & 0xFFu) * 6u;
    if (waves_.contains(candidate))
    {
        return candidate;
    }
    if (!forceWaveIds_.empty())
    {
        return forceWaveIds_[forceCode % forceWaveIds_.size()];
    }
    return candidate;
}

std::uint32_t AudioEngine::ResolveForceBuffSoundId(std::uint32_t forceCode) const noexcept
{
    // Native WaveList.spt force activate/buff offset is +1 (e.g. 101 BroadOutlook_02, 119 Sacrifice_02).
    const std::uint32_t castId = ResolveForceCastSoundId(forceCode);
    const std::uint32_t buffId = castId + 1u;
    if (waves_.contains(buffId))
    {
        return buffId;
    }
    if (!forceWaveIds_.empty())
    {
        return forceWaveIds_[(forceCode + 1u) % forceWaveIds_.size()];
    }
    return buffId;
}

bool AudioEngine::PlaySkillCastSound(std::uint32_t skillCode, const core::Vec3& pos, const core::Vec3& listenerPos,
                                     float nowSec)
{
    const std::uint32_t soundId = ResolveSkillCastSoundId(skillCode);
    return Play3dSoundWithPriority(soundId, pos, listenerPos, nowSec, 0.70f, VoicePriority::Skill);
}

bool AudioEngine::PlaySkillHitSound(std::uint32_t skillCode, const core::Vec3& pos, const core::Vec3& listenerPos,
                                    float nowSec)
{
    const std::uint32_t soundId = ResolveSkillHitSoundId(skillCode);
    return Play3dSoundWithPriority(soundId, pos, listenerPos, nowSec, 0.65f, VoicePriority::Skill);
}

bool AudioEngine::PlayForceCastSound(std::uint32_t forceCode, const core::Vec3& pos, const core::Vec3& listenerPos,
                                     float nowSec)
{
    const std::uint32_t soundId = ResolveForceCastSoundId(forceCode);
    return Play3dSoundWithPriority(soundId, pos, listenerPos, nowSec, 0.70f, VoicePriority::Skill);
}

bool AudioEngine::PlayForceBuffSound(std::uint32_t forceCode, const core::Vec3& pos, const core::Vec3& listenerPos,
                                     float nowSec)
{
    const std::uint32_t soundId = ResolveForceBuffSoundId(forceCode);
    return Play3dSoundWithPriority(soundId, pos, listenerPos, nowSec, 0.65f, VoicePriority::Skill);
}

bool AudioEngine::PlayMonsterVoiceSound(std::uint32_t monsterModelCode, std::uint8_t kind, const core::Vec3& pos,
                                        const core::Vec3& listenerPos, float nowSec)
{
    const std::uint32_t soundId = ResolveMonsterVoiceSoundId(monsterModelCode, kind);
    const VoicePriority prio = (kind == 3u) ? VoicePriority::Critical : VoicePriority::Combat;
    return Play3dSoundWithPriority(soundId, pos, listenerPos, nowSec, 0.65f, prio);
}

std::uint32_t AudioEngine::ResolveFootstepSoundId(bool running, bool inWater) const noexcept
{
    // Verified native RF Online 4.15 WaveList.spt Snd/Character/Move/* IDs:
    // 277000=GravelWalk_00, 277012=GravelRun_00, 277090=WaterWalk_00, 277078=WaterRun_00
    if (inWater)
    {
        return running ? 277078u : 277090u;
    }
    return running ? 277012u : 277000u;
}

std::uint32_t AudioEngine::ResolveMountSoundId(std::uint8_t raceCode, std::uint8_t kind) const noexcept
{
    // Verified native RF Online 4.15 WaveList.spt Snd/Item/Manteau/* booster/mount IDs:
    // Bellato=0x50006000..5, Cora=0x52006000..5, Accretia=0x54006000..5
    // +0=default/idle, +1=equip/summon, +2=unequip/dismount, +3=dash/move, +4=boost_on, +5=boost_off
    const std::uint32_t raceBase = (raceCode == 1u) ? 0x52006000u : (raceCode == 2u) ? 0x54006000u : 0x50006000u;
    return raceBase + static_cast<std::uint32_t>(kind % 6u);
}

std::uint32_t AudioEngine::ResolveAnimusSoundId(std::uint8_t animusType, std::uint8_t kind) const noexcept
{
    // Verified native RF Online 4.15 WaveList.spt Snd/recall/* Animus IDs:
    // animusType: 0=Paimon, 1=Hecate, 2=Inanna, 3=Isis
    // kind: 0=summon/recall, 1=attack, 2=critical, 3=die, 4=dismiss/rest
    static constexpr std::array<std::array<std::uint32_t, 5>, 4> kAnimusIds = {{
        {0x7F000010u, 0x7F000050u, 0x7F000030u, 0x7F000000u, 0x300F14A0u}, // Paimon
        {0x7F010080u, 0x7F0100C0u, 0x7F010030u, 0x7F010000u, 0x300F14A0u}, // Hecate
        {0x7F020080u, 0x7F020050u, 0x7F020030u, 0x7F020000u, 0x300F14A0u}, // Inanna
        {0x7F000080u, 0x7F000050u, 0x7F000030u, 0x7F000000u, 0x300F14A0u}, // Isis
    }};
    return kAnimusIds[animusType % kAnimusIds.size()][kind % 5u];
}

std::uint32_t AudioEngine::ResolveMauSoundId(std::uint8_t unitClass, std::uint8_t kind) const noexcept
{
    // Verified native RF Online 4.15 WaveList.spt Snd/Unit/* MAU IDs:
    // unitClass: 0=Goliath, 1=Catapult, 2=Engineer, 3=Nomad
    // kind: 0=ride/stand, 1=walk, 2=attack, 3=critical, 4=destroy/die
    static constexpr std::array<std::array<std::uint32_t, 5>, 4> kMauIds = {{
        {0x6F000000u, 0x6F00000Fu, 0x60005005u, 0x6F000004u, 0x6F000001u}, // Goliath
        {0x6F100100u, 0x6F10000Fu, 0x60005005u, 0x6F100004u, 0x6F100001u}, // Catapult
        {0x6F200200u, 0x6F20000Fu, 0x60005005u, 0x6F200004u, 0x6F200001u}, // Engineer
        {0x6F300300u, 0x6F30000Fu, 0x60005005u, 0x6F300004u, 0x6F300001u}, // Nomad
    }};
    return kMauIds[unitClass % kMauIds.size()][kind % 5u];
}

std::uint32_t AudioEngine::ResolveSiegeSoundId(std::uint8_t kind) const noexcept
{
    // Verified native RF Online 4.15 WaveList.spt Snd/Cskill/{AimingLauncher,S_mode,D_launcher}:
    // 0=deploy/aim, 1=fire, 2=launcher_blast, 3=undeploy
    static constexpr std::array<std::uint32_t, 4> kSiegeIds = {
        0x30010EB0u, // AimingLauncher_00.wav
        0x30010EC0u, // ACCRETIA_SIEGE_ATTACK_01.wav
        0x31410ED0u, // D_launcher_00.wav
        0x30010EB2u, // AimingLauncher_02.wav
    };
    return kSiegeIds[kind % kSiegeIds.size()];
}

std::uint32_t AudioEngine::ResolveNuclearSoundId(std::uint8_t phase) const noexcept
{
    // Verified native RF Online 4.15 sub_8A73C0 (L293722..L293755) & WaveList.spt Snd/Character/Newclear/*:
    // 0=warning/siren (277034 Radar_00), 1=launch (277036 Missile_00), 2=impact (277038 Newclear_00)
    static constexpr std::array<std::uint32_t, 3> kNuclearIds = {
        static_cast<std::uint32_t>(UiSoundId::NuclearWarning),
        static_cast<std::uint32_t>(UiSoundId::NuclearLaunch),
        static_cast<std::uint32_t>(UiSoundId::NuclearImpact),
    };
    return kNuclearIds[phase % kNuclearIds.size()];
}

std::uint32_t AudioEngine::ResolveTransportShipHornSoundId(bool departing) const noexcept
{
    return static_cast<std::uint32_t>(departing ? UiSoundId::TransportShipDepart : UiSoundId::TransportShipArrive);
}

bool AudioEngine::PlayFootstepSound(bool running, bool inWater, const core::Vec3& pos, const core::Vec3& listenerPos,
                                    float nowSec)
{
    const FootstepSurface surface = inWater ? FootstepSurface::Water : FootstepSurface::Dirt;
    return PlaySurfaceFootstepSound(surface, running, pos, listenerPos, nowSec);
}

bool AudioEngine::PlayMountSound(std::uint8_t raceCode, std::uint8_t kind, const core::Vec3& pos,
                                 const core::Vec3& listenerPos, float nowSec)
{
    const VoicePriority prio = (kind == 1u) ? VoicePriority::Skill : VoicePriority::Combat;
    return Play3dSoundWithPriority(ResolveMountSoundId(raceCode, kind), pos, listenerPos, nowSec, 0.55f, prio);
}

bool AudioEngine::PlayAnimusSound(std::uint8_t animusType, std::uint8_t kind, const core::Vec3& pos,
                                  const core::Vec3& listenerPos, float nowSec)
{
    const VoicePriority prio = (kind == 0u || kind == 3u) ? VoicePriority::Critical : VoicePriority::Skill;
    return Play3dSoundWithPriority(ResolveAnimusSoundId(animusType, kind), pos, listenerPos, nowSec, 0.70f, prio);
}

bool AudioEngine::PlayMauSound(std::uint8_t unitClass, std::uint8_t kind, const core::Vec3& pos,
                               const core::Vec3& listenerPos, float nowSec)
{
    const VoicePriority prio = (kind == 4u) ? VoicePriority::Critical : VoicePriority::Skill;
    return Play3dSoundWithPriority(ResolveMauSoundId(unitClass, kind), pos, listenerPos, nowSec, 0.65f, prio);
}

bool AudioEngine::PlaySiegeSound(std::uint8_t kind, const core::Vec3& pos, const core::Vec3& listenerPos, float nowSec)
{
    return Play3dSoundWithPriority(ResolveSiegeSoundId(kind), pos, listenerPos, nowSec, 0.70f, VoicePriority::Skill);
}

bool AudioEngine::PlayNuclearSirenSound(std::uint8_t phase, float nowSec)
{
    const UiSoundId id = (phase == 1u)   ? UiSoundId::NuclearLaunch
                         : (phase == 2u) ? UiSoundId::NuclearImpact
                                         : UiSoundId::NuclearWarning;
    const bool played = PlayUiSound(id, nowSec);
    if (played)
    {
        TriggerBgmDuck(AudioDuckReason::NuclearWarning);
    }
    return played;
}

bool AudioEngine::PlayTransportShipHornSound(bool departing, float nowSec)
{
    return PlayUiSound(departing ? UiSoundId::TransportShipDepart : UiSoundId::TransportShipArrive, nowSec);
}

bool AudioEngine::PlayTransportShipHornSound(bool departing, const core::Vec3& pos, const core::Vec3& listenerPos,
                                             float nowSec)
{
    return Play3dSoundWithPriority(ResolveTransportShipHornSoundId(departing), pos, listenerPos, nowSec, 1.5f,
                                   VoicePriority::Critical);
}
} // namespace synaptix::audio
