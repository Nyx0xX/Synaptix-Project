#include "TestHarness.h"

#include "core/File.h"
#include "data/EdfContainer.h"
#include "data/GameTables.h"
#include "data/ItemNames.h"
#include "data/ItemTables.h"
#include "data/LocaleTexts.h"
#include "data/MapTable.h"
#include "data/RecordArray.h"
#include "data/ResourceTable.h"
#include "data/StringTable.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <random>
#include <set>
#include <string>
#include <vector>

using namespace synaptix;
using namespace synaptix::data;

namespace
{
std::string Lower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::vector<std::filesystem::path> AllEdf(const std::filesystem::path& dataTable)
{
    std::vector<std::filesystem::path> files;
    std::error_code error;
    for (std::filesystem::recursive_directory_iterator it(dataTable, error), end; !error && it != end; it.increment(error))
    {
        if (it->is_regular_file(error) && Lower(it->path().extension().string()) == ".edf")
        {
            files.push_back(it->path());
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

std::filesystem::path Find(const std::filesystem::path& folder, const std::string& name)
{
    std::error_code error;
    for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
    {
        if (it->is_regular_file(error) && Lower(it->path().filename().string()) == Lower(name))
        {
            return it->path();
        }
    }
    return {};
}

std::uint32_t RecordArrayRows(const std::filesystem::path& file, std::size_t block)
{
    const auto edf = LoadEdf(file);
    if (!edf)
    {
        return ~0u;
    }
    const RecordArrayWalk walk = WalkRecordArrays(edf.Value().payload);
    return block < walk.blocks.size() ? walk.blocks[block].count : ~0u;
}

const std::set<std::string> kTyped = {"item.edf",     "nditem.edf",     "ndlanguage.edf",   "resource.edf",
                                      "ndstore.edf",  "ndquest.edf",    "map.edf",          "ndmap.edf",
                                      "ndeventship.edf", "ndmsgmonster.edf", "uihelp.edf"};
const std::set<std::string> kRecordArrays = {
    "character.edf", "eventship.edf",  "itemcombine.edf", "itempremium.edf", "itemseteffect.edf", "itemtimer.edf",
    "msgevent.edf",  "playercharacter.edf", "itemcash.edf", "store.edf",     "quest.edf",         "skillforce.edf",
    "ndcharacter.edf", "nditemcash.edf", "ndmsgevent.edf", "ndskillforce.edf", "pcroom.edf"};
const std::set<std::string> kNoReader = {"exp.edf", "hint.edf", "player.edf", "gamedata.edf"};

// Returns an empty string when the typed reader consumes the file exactly, else the reason.
std::string CheckTyped(const std::filesystem::path& file, const std::filesystem::path& dataTable)
{
    const std::string name = Lower(file.filename().string());
    const auto edf = LoadEdf(file);
    if (!edf)
    {
        return "decode: " + edf.GetError().message;
    }
    const std::vector<std::uint8_t>& payload = edf.Value().payload;
    const auto describe = [](const auto& result) { return result ? std::string() : result.GetError().message; };
    if (name == "item.edf")
    {
        const auto tables = ItemTables::Parse(payload);
        if (!tables)
        {
            return tables.GetError().message;
        }
        return tables.Value().ConsumedBytes() == payload.size() ? std::string() : "not consumed exactly";
    }
    if (name == "nditem.edf")
    {
        return describe(ItemNames::Parse(payload));
    }
    if (name == "ndlanguage.edf")
    {
        const auto table = StringTable::Parse(payload);
        return !table ? table.GetError().message : table.Value().ConsumedExactly() ? std::string() : "not consumed exactly";
    }
    if (name == "resource.edf")
    {
        return describe(ResourceTable::Parse(payload));
    }
    if (name == "ndstore.edf")
    {
        return describe(ParseStoreTexts(payload));
    }
    if (name == "ndquest.edf")
    {
        return describe(ParseQuestTexts(payload));
    }
    if (name == "ndeventship.edf")
    {
        return describe(ParseEventShipTexts(payload));
    }
    if (name == "ndmsgmonster.edf")
    {
        return describe(ParseMonsterMessages(payload));
    }
    if (name == "uihelp.edf")
    {
        return describe(ParseUiHelp(payload));
    }
    if (name == "map.edf" || name == "ndmap.edf")
    {
        // Map.edf pairs with locale NDMap.edf files; patched installs may update primary locale (en-ph)
        // before secondary locales (e.g. ru-ru), so require at least one matching locale and allow count-only mismatch on secondary ones.
        const std::filesystem::path map = (name == "map.edf") ? file : Find(dataTable, "Map.edf");
        std::vector<std::filesystem::path> ndMaps;
        for (const std::filesystem::path& other : AllEdf(dataTable))
        {
            if (Lower(other.filename().string()) == "ndmap.edf")
            {
                ndMaps.push_back(other);
            }
        }
        if (ndMaps.empty())
        {
            return "no NDMap.edf to pair with";
        }
        std::size_t matchedLocales = 0;
        std::string firstError;
        for (const std::filesystem::path& n : ndMaps)
        {
            const auto loaded = LoadMapTable(map, n);
            if (loaded)
            {
                ++matchedLocales;
            }
            else if (firstError.empty())
            {
                firstError = loaded.GetError().message;
            }
        }
        if (name == "map.edf")
        {
            if (matchedLocales == 0)
            {
                return firstError.empty() ? "no locale NDMap.edf matched Map.edf" : firstError;
            }
            for (const std::filesystem::path& n : ndMaps)
            {
                const auto loaded = LoadMapTable(map, n);
                if (!loaded && !loaded.GetError().message.starts_with("Map.edf holds "))
                {
                    return loaded.GetError().message;
                }
            }
            return {};
        }
        const auto selfLoaded = LoadMapTable(map, file);
        if (selfLoaded)
        {
            return {};
        }
        if (selfLoaded.GetError().message.starts_with("Map.edf holds ") && matchedLocales > 0)
        {
            return {};
        }
        return selfLoaded.GetError().message;
    }
    return "no typed reader";
}
} // namespace

SYN_TEST(EdfInstall, EveryFileHasAnExactReader)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path dataTable = *ctx.AssetRoot() / "DataTable";
    const std::vector<std::filesystem::path> files = AllEdf(dataTable);
    SYN_REQUIRE(!files.empty());
    int typed = 0, arrays = 0, decodeOnly = 0, failures = 0;
    for (const std::filesystem::path& file : files)
    {
        const std::string relative = std::filesystem::relative(file, dataTable).generic_string();
        const std::string name = Lower(file.filename().string());
        std::string klass;
        std::string problem;
        if (kTyped.contains(name))
        {
            klass = "typed";
            ++typed;
            problem = CheckTyped(file, dataTable);
        }
        else if (kRecordArrays.contains(name))
        {
            klass = "record arrays";
            ++arrays;
            const auto edf = LoadEdf(file);
            if (!edf)
            {
                problem = edf.GetError().message;
            }
            else
            {
                const RecordArrayWalk walk = WalkRecordArrays(edf.Value().payload);
                if (!walk.consumedExactly)
                {
                    problem = std::format("walk stops at {} of {}", walk.consumedBytes, edf.Value().payload.size());
                }
                klass += std::format(" ({} blocks)", walk.blocks.size());
            }
        }
        else if (kNoReader.contains(name))
        {
            klass = "no 4.15 reader, decode only";
            ++decodeOnly;
            const auto edf = LoadEdf(file);
            problem = edf ? std::string() : edf.GetError().message;
        }
        else
        {
            klass = "UNCLASSIFIED";
            problem = "file name is in no class";
        }
        if (!problem.empty())
        {
            ++failures;
        }
        ctx.Note(std::format("{} | {} | {}", relative, klass, problem.empty() ? "exact" : "FAILED: " + problem));
    }
    ctx.Note(std::format("totals: {} files: {} typed, {} record-array, {} decode-only, {} failures", files.size(), typed,
                         arrays, decodeOnly, failures));
    SYN_CHECK_EQ(failures, 0);
}

SYN_TEST(EdfInstall, CustomLayoutRelations)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path dataTable = *ctx.AssetRoot() / "DataTable";
    const std::uint32_t storeRows = RecordArrayRows(Find(dataTable, "Store.edf"), 0);
    const std::uint32_t questNameRows = RecordArrayRows(Find(dataTable, "Quest.edf"), 8);
    SYN_REQUIRE(storeRows != ~0u && questNameRows != ~0u);

    const auto resource = LoadResourceTable(Find(dataTable, "Resource.edf"));
    SYN_REQUIRE(resource);
    std::size_t bones = 0, meshes = 0, anis = 0;
    for (std::size_t g = 0; g < kResourceGroupCount; ++g)
    {
        const auto group = static_cast<ResourceGroup>(g);
        const ResourceTable& t = resource.Value()->table;
        bones += t.BoneCount(group);
        meshes += t.MeshCount(group);
        anis += t.AniCount(group);
        ctx.Note(std::format("Resource {}: bones {} meshes {} anis {}", ResourceGroupName(group), t.BoneCount(group),
                             t.MeshCount(group), t.AniCount(group)));
    }
    ctx.Note(std::format("Resource totals: bones {} meshes {} anis {} (rows {})", bones, meshes, anis, bones + meshes + anis));

    std::size_t matchedMapLocales = 0;
    std::error_code error;
    for (std::filesystem::directory_iterator it(dataTable, error), end; !error && it != end; it.increment(error))
    {
        if (!it->is_directory(error))
        {
            continue;
        }
        const std::filesystem::path folder = it->path();
        const std::string locale = folder.filename().string();
        if (const std::filesystem::path f = Find(folder, "NDStore.edf"); !f.empty())
        {
            const auto edf = LoadEdf(f);
            SYN_REQUIRE(edf);
            const auto rows = ParseStoreTexts(edf.Value().payload);
            SYN_REQUIRE(rows);
            ctx.Note(std::format("{}/NDStore.edf: {} rows (Store.edf {})", locale, rows.Value().size(), storeRows));
            SYN_CHECK_EQ(rows.Value().size(), static_cast<std::size_t>(storeRows));
        }
        if (const std::filesystem::path f = Find(folder, "NDQuest.edf"); !f.empty())
        {
            const auto edf = LoadEdf(f);
            SYN_REQUIRE(edf);
            const auto texts = ParseQuestTexts(edf.Value().payload);
            SYN_REQUIRE(texts);
            ctx.Note(std::format("{}/NDQuest.edf: {} item names (Quest.edf array 8: {}), {} entries", locale,
                                 texts.Value().itemNames.size(), questNameRows, texts.Value().entryTexts.size()));
            SYN_CHECK_EQ(texts.Value().itemNames.size(), static_cast<std::size_t>(questNameRows));
        }
        if (const std::filesystem::path f = Find(folder, "NDMap.edf"); !f.empty())
        {
            const auto maps = LoadMapTable(Find(dataTable, "Map.edf"), f);
            if (!maps && maps.GetError().message.starts_with("Map.edf holds "))
            {
                ctx.Note(std::format("{}/NDMap.edf: unpatched secondary locale ({})", locale, maps.GetError().message));
            }
            else
            {
                SYN_REQUIRE(maps);
                ++matchedMapLocales;
                const MapTable& t = maps.Value()->table;
                std::size_t portals = 0;
                for (std::size_t i = 0; i < t.MapCount(); ++i)
                {
                    portals += t.Map(i).portals.size();
                }
                ctx.Note(std::format("{}/NDMap.edf: {} maps, {} portals, area blocks {} / {}; map 0 '{}' -> {}", locale,
                                     t.MapCount(), portals, t.AreaBlock(0).areas.size(), t.AreaBlock(1).areas.size(),
                                     t.MapCount() ? t.Map(0).code : "", t.MapCount() ? t.Map(0).bspPath : ""));
                SYN_CHECK(t.MapCount() > 0);
            }
        }
        if (const std::filesystem::path f = Find(folder, "UIHelp.edf"); !f.empty())
        {
            const auto edf = LoadEdf(f);
            SYN_REQUIRE(edf);
            const auto help = ParseUiHelp(edf.Value().payload);
            SYN_REQUIRE(help);
            ctx.Note(std::format("{}/UIHelp.edf: {} slots (4.15 reader loops over 114)", locale, help.Value().slots.size()));
        }
    }
    SYN_CHECK(matchedMapLocales > 0);
}

SYN_TEST(EdfInstall, CustomReadersSurviveCorruptRealPayloads)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path dataTable = *ctx.AssetRoot() / "DataTable";
    std::filesystem::path ndMap;
    for (const std::filesystem::path& file : AllEdf(dataTable))
    {
        if (Lower(file.filename().string()) == "ndmap.edf")
        {
            ndMap = file;
            break;
        }
    }
    SYN_REQUIRE(!ndMap.empty());
    const auto map = LoadEdf(Find(dataTable, "Map.edf"));
    const auto nd = LoadEdf(ndMap);
    const auto resource = LoadEdf(Find(dataTable, "Resource.edf"));
    SYN_REQUIRE(map && nd && resource);
    std::mt19937 random(0xC0FFEEu);
    int outcomes = 0;
    for (int i = 0; i < 64; ++i)
    {
        std::vector<std::uint8_t> m = map.Value().payload;
        std::vector<std::uint8_t> r = resource.Value().payload;
        m[random() % m.size()] ^= static_cast<std::uint8_t>(1u << (random() % 8));
        r[random() % 4096] ^= static_cast<std::uint8_t>(0xFF);
        (void)MapTable::Parse(m, nd.Value().payload);
        (void)MapTable::Parse(std::span<const std::uint8_t>(m.data(), m.size() * i / 64), nd.Value().payload);
        (void)ResourceTable::Parse(r);
        (void)ResourceTable::Parse(std::span<const std::uint8_t>(r.data(), r.size() * i / 64));
        ++outcomes;
    }
    SYN_CHECK_EQ(outcomes, 64);
}

SYN_TEST(EdfInstall, ItemBaseInfoAndMapPortalDecoding)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path dataTable = *ctx.AssetRoot() / "DataTable";
    const std::filesystem::path enPh = dataTable / "en-ph";

    const auto loadedItems = LoadItemTables(Find(dataTable, "Item.edf"));
    SYN_REQUIRE(loadedItems);
    const ItemTables& items = loadedItems.Value()->tables;

    // Out-of-bounds and recipe table safety
    SYN_CHECK(!items.ReadItemInfo(99, 0).valid);
    SYN_CHECK(!items.ReadItemInfo(44, 0).valid);
    SYN_CHECK(!items.ReadItemInfo(6, 999999).valid);

    // Weapon T06[0] (Dagger) and T06[800] (Short Staff)
    const ItemBaseInfo dagger = items.ReadItemInfo(6, 0);
    SYN_REQUIRE(dagger.valid);
    SYN_CHECK_EQ(dagger.modelCode, items.ModelCode(6, 0));
    SYN_CHECK_EQ(dagger.iconIndex, items.IconIndex(6, 0));
    SYN_CHECK(dagger.code != 0u);
    SYN_CHECK(dagger.civilMask != 0u);
    SYN_CHECK(dagger.gaMin > 0 && dagger.gaMax >= dagger.gaMin);
    SYN_CHECK(dagger.range > 0.0f);
    SYN_CHECK_EQ(dagger.weaponType, 0);
    const auto foundDagger = items.FindRowByCode(6, dagger.code);
    SYN_REQUIRE(foundDagger.has_value());
    SYN_CHECK_EQ(*foundDagger, 0u);

    if (items.Table(6).count > 800)
    {
        const ItemBaseInfo staff = items.ReadItemInfo(6, 800);
        SYN_REQUIRE(staff.valid);
        SYN_CHECK(staff.maMin > 0 && staff.maMax >= staff.maMin);
        SYN_CHECK(staff.range > dagger.range);
    }

    // Upper armor T01[100], Shield T07[0], Potion T13[0], GuardTower T25[0]
    if (items.Table(1).count > 100)
    {
        const ItemBaseInfo upper = items.ReadItemInfo(1, 100);
        SYN_REQUIRE(upper.valid);
        SYN_CHECK(upper.defFc > 0u);
        SYN_CHECK(upper.levelLimit > 0u);
    }
    const ItemBaseInfo shield = items.ReadItemInfo(7, 0);
    SYN_REQUIRE(shield.valid);
    SYN_CHECK(shield.defFc > 0u);

    const ItemBaseInfo potion = items.ReadItemInfo(13, 0);
    SYN_REQUIRE(potion.valid);
    SYN_CHECK(potion.delayMs > 0u);

    const ItemBaseInfo tower = items.ReadItemInfo(25, 0);
    SYN_REQUIRE(tower.valid);
    SYN_CHECK(tower.levelLimit > 0u);

    // MapPortal 288B decoding
    SYN_CHECK(!DecodeMapPortal(MapPortal{}).valid);
    const std::filesystem::path ndMapPath = Find(enPh, "NDMap.edf");
    SYN_REQUIRE(!ndMapPath.empty());
    const auto loadedMaps = LoadMapTable(Find(dataTable, "Map.edf"), ndMapPath);
    SYN_REQUIRE(loadedMaps);
    const MapTable& maps = loadedMaps.Value()->table;
    SYN_REQUIRE(maps.MapCount() >= 3);
    SYN_REQUIRE(maps.Map(0).portals.size() >= 3);

    const MapPortalInfo portal = maps.DecodePortal(0, 2);
    SYN_REQUIRE(portal.valid);
    SYN_CHECK(!portal.code.empty());
    SYN_CHECK(!portal.name.empty());
    SYN_CHECK(portal.usable);
    SYN_CHECK(portal.raceMask != 0u);
    SYN_CHECK(portal.decodedLinkCount >= 1u);
    SYN_CHECK(portal.destMapIndex < maps.MapCount());
    SYN_CHECK(!portal.destMapCode.empty());
    SYN_CHECK_EQ(portal.destMapCode, maps.Map(portal.destMapIndex).code);
    ctx.Note(std::format("Portal decoded: '{}' ('{}') -> map {} '{}' pos=({:.1f},{:.1f},{:.1f})", portal.code,
                         portal.name, portal.destMapIndex, portal.destMapCode, portal.position[0], portal.position[1],
                         portal.position[2]));
}

SYN_TEST(EdfInstall, GameTablesCharacterSkillStoreQuest)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path dataTable = *ctx.AssetRoot() / "DataTable";
    const std::filesystem::path enPh = dataTable / "en-ph";

    const auto loadedItems = LoadItemTables(Find(dataTable, "Item.edf"));
    SYN_REQUIRE(loadedItems);
    const ItemTables& items = loadedItems.Value()->tables;

    // 1. CharacterTables (Character.edf + en-ph/NDCharacter.edf)
    const auto loadedChar = LoadCharacterTables(Find(dataTable, "Character.edf"), Find(enPh, "NDCharacter.edf"));
    SYN_REQUIRE(loadedChar);
    const CharacterTables& chars = loadedChar.Value()->table;
    SYN_REQUIRE(chars.ClassCount() > 0);
    SYN_REQUIRE(chars.MonsterCount() > 0);
    SYN_REQUIRE(chars.AnimusCount() > 0);
    const auto warriorIdx = chars.FindClassByCode("bwb0");
    SYN_REQUIRE(warriorIdx.has_value());
    SYN_CHECK(!chars.Class(*warriorIdx).name.empty());
    const MonsterCharacterEntry& mon0 = chars.Entry(0);
    SYN_CHECK(!mon0.name.empty());
    SYN_CHECK(mon0.scale > 0.0f);
    SYN_CHECK(mon0.level > 0u);
    const auto foundMon = chars.FindByCode(mon0.modelCode);
    SYN_REQUIRE(foundMon.has_value());
    SYN_CHECK_EQ(chars.Monster(*foundMon).modelCode, mon0.modelCode);
    SYN_CHECK(chars.FindMonsterById(mon0.id).has_value());
    SYN_CHECK(chars.Animus(0).maxHp > 0u && chars.Animus(0).range > 0.0f);
    ctx.Note(std::format("CharacterTables: {} classes, {} monsters (row0='{}'), {} animus", chars.ClassCount(),
                         chars.MonsterCount(), mon0.name, chars.AnimusCount()));

    // 2. SkillForceTables (SkillForce.edf + en-ph/NDSkillForce.edf)
    const auto loadedSf = LoadSkillForceTables(Find(dataTable, "SkillForce.edf"), Find(enPh, "NDSkillForce.edf"));
    SYN_REQUIRE(loadedSf);
    const SkillForceTables& sf = loadedSf.Value()->table;
    SYN_REQUIRE(sf.Count() > 0);
    for (std::size_t g = 0; g < kSkillForceGroupCount; ++g)
    {
        SYN_CHECK(sf.Count(static_cast<SkillForceGroup>(g)) > 0);
    }
    const SkillForceEntry& force0 = sf.Entry(SkillForceGroup::Force, 0);
    SYN_CHECK(!force0.name.empty());
    SYN_CHECK(force0.actDelayMs > 0.0f);
    SYN_CHECK(force0.range > 0.0f);
    const auto foundForce = sf.FindByCode(SkillForceGroup::Force, force0.code);
    SYN_REQUIRE(foundForce.has_value());
    SYN_CHECK_EQ(*foundForce, std::size_t{0});
    const SkillForceEntry& skill0 = sf.Entry(SkillForceGroup::Skill, 0);
    SYN_CHECK(!skill0.name.empty());
    SYN_CHECK(skill0.needFp > 0u);
    SYN_CHECK(sf.FindByCode(skill0.code).has_value());
    ctx.Note(std::format("SkillForceTables: {} total (Force0='{}', Skill0='{}')", sf.Count(), force0.name, skill0.name));

    // 3. StoreTables (Store.edf + en-ph/NDStore.edf)
    const auto loadedStores = LoadStoreTables(Find(dataTable, "Store.edf"), Find(enPh, "NDStore.edf"));
    SYN_REQUIRE(loadedStores);
    const StoreTables& stores = loadedStores.Value()->table;
    SYN_REQUIRE(stores.Count() > 0);
    const StoreEntry& store0 = stores.Entry(0);
    SYN_CHECK(!store0.npcCode.empty());
    SYN_CHECK(!store0.storeName.empty());
    SYN_CHECK(!store0.items.empty());
    SYN_CHECK(store0.scale > 0.0f);
    const auto foundStore = stores.FindByCode(store0.storeCode);
    SYN_REQUIRE(foundStore.has_value());
    SYN_CHECK_EQ(stores.Entry(*foundStore).storeCode, store0.storeCode);
    SYN_CHECK(stores.FindByNpcCode(store0.npcCode).has_value());
    // Cross-verify first store item resolves inside Item.edf
    const StoreItemRef firstStoreItem = store0.items[0];
    SYN_CHECK(items.FindRowByCode(firstStoreItem.tableCode, firstStoreItem.itemCode).has_value());
    ctx.Note(std::format("StoreTables: {} stores (store0='{}' npc='{}' items={})", stores.Count(), store0.storeName,
                         store0.npcCode, store0.items.size()));

    // 4. QuestTables (Quest.edf + en-ph/NDQuest.edf)
    const auto loadedQuests = LoadQuestTables(Find(dataTable, "Quest.edf"), Find(enPh, "NDQuest.edf"));
    SYN_REQUIRE(loadedQuests);
    const QuestTables& quests = loadedQuests.Value()->table;
    SYN_REQUIRE(quests.Count() > 0);
    SYN_REQUIRE(quests.QuestItemCount() > 0);
    SYN_REQUIRE(quests.TextCount() > 0);
    for (std::size_t r = 0; r < kQuestRaceOrderBlocks; ++r)
    {
        SYN_CHECK(!quests.RaceQuestOrder(r).empty());
    }
    const QuestEntry& q0 = quests.Entry(0);
    const auto foundQuest = quests.FindByCode(q0.questCode);
    SYN_REQUIRE(foundQuest.has_value());
    SYN_CHECK_EQ(*foundQuest, std::size_t{0});
    SYN_CHECK(!q0.title.empty());
    SYN_CHECK(!q0.summary.empty());
    SYN_REQUIRE(q0.rewardItems[0].Valid());
    SYN_CHECK(items.FindRowByCode(q0.rewardItems[0].tableCode, q0.rewardItems[0].itemCode).has_value());
    const QuestItemEntry& qi0 = quests.QuestItem(0);
    SYN_CHECK(quests.FindQuestItemByCode(qi0.code).has_value());
    ctx.Note(std::format("QuestTables: {} quests, {} items, {} texts (q0='{}')", quests.Count(),
                         quests.QuestItemCount(), quests.TextCount(), q0.title));

    // 5. Truncated payload safety for all 4 new parsers
    const std::array<std::uint8_t, 12> junk{};
    SYN_CHECK(!CharacterTables::Parse(junk, {}).Ok());
    SYN_CHECK(!SkillForceTables::Parse(junk, {}).Ok());
    SYN_CHECK(!StoreTables::Parse(junk, {}).Ok());
    SYN_CHECK(!QuestTables::Parse(junk, {}).Ok());
}

SYN_TEST(EdfInstall, ItemRecipesAndMapIndexLookup)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path dataTable = *ctx.AssetRoot() / "DataTable";
    const std::filesystem::path enPh = dataTable / "en-ph";

    // Empty table safety
    SYN_CHECK(ParseItemRecipes(ItemTables{}).empty());

    // Live Item.edf recipes (T44 ItemMakeData + T45 ItemCombineData)
    const auto loadedItems = LoadItemTables(Find(dataTable, "Item.edf"));
    SYN_REQUIRE(loadedItems);
    const ItemTables& items = loadedItems.Value()->tables;
    const std::vector<ItemRecipeEntry> recipes = ParseItemRecipes(items);
    const std::size_t expectedTotal =
        static_cast<std::size_t>(items.Table(kItemMakeTableIndex).count) +
        static_cast<std::size_t>(items.Table(kItemCombineTableIndex).count);
    SYN_REQUIRE(!recipes.empty());
    SYN_CHECK_EQ(recipes.size(), expectedTotal);

    std::size_t makeCount = 0;
    std::size_t combineCount = 0;
    std::size_t verifiedOutputs = 0;
    std::size_t verifiedMaterials = 0;
    std::size_t totalMaterials = 0;
    for (const ItemRecipeEntry& recipe : recipes)
    {
        if (recipe.kind == ItemRecipeKind::Make)
        {
            ++makeCount;
        }
        else
        {
            ++combineCount;
        }
        const ItemBaseInfo outInfo = items.ReadItemInfo(recipe.outputTable, recipe.outputRowIndex);
        if (outInfo.valid && outInfo.code == recipe.outputItemCode)
        {
            ++verifiedOutputs;
        }
        for (std::uint8_t m = 0; m < recipe.materialCount; ++m)
        {
            ++totalMaterials;
            const ItemRecipeMaterial& mat = recipe.materials[m];
            const ItemBaseInfo matInfo = items.ReadItemInfo(mat.tableIndex, mat.rowIndex);
            if (matInfo.valid && matInfo.code == mat.itemCode && mat.count > 0u)
            {
                ++verifiedMaterials;
            }
        }
    }
    SYN_CHECK(makeCount > 0);
    SYN_CHECK(combineCount > 0);
    SYN_CHECK_EQ(verifiedOutputs, recipes.size());
    SYN_CHECK(totalMaterials > 0);
    SYN_CHECK_EQ(verifiedMaterials, totalMaterials);
    ctx.Note(std::format("ParseItemRecipes: {} total ({} Make, {} Combine), outputs {}/{}, materials {}/{}",
                         recipes.size(), makeCount, combineCount, verifiedOutputs, recipes.size(), verifiedMaterials,
                         totalMaterials));

    // Live Map.edf MapTable::FindMapByIndex
    const std::filesystem::path ndMapPath = Find(enPh, "NDMap.edf");
    SYN_REQUIRE(!ndMapPath.empty());
    const auto loadedMaps = LoadMapTable(Find(dataTable, "Map.edf"), ndMapPath);
    SYN_REQUIRE(loadedMaps);
    const MapTable& maps = loadedMaps.Value()->table;
    SYN_REQUIRE(maps.MapCount() > 0);

    for (std::size_t i = 0; i < maps.MapCount(); ++i)
    {
        const MapEntry& expected = maps.Map(i);
        const MapEntry* found = maps.FindMapByIndex(expected.index);
        SYN_REQUIRE(found != nullptr);
        SYN_CHECK_EQ(found->index, expected.index);
        SYN_CHECK_EQ(found->code, expected.code);
    }
    SYN_CHECK(maps.FindMapByIndex(999999u) == nullptr);
}

SYN_TEST(EdfInstall, Wave1SpecializedItemsAndSkillForceEffects)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path dataTable = *ctx.AssetRoot() / "DataTable";
    const std::filesystem::path enPh = dataTable / "en-ph";

    const auto loadedItems = LoadItemTables(Find(dataTable, "Item.edf"));
    SYN_REQUIRE(loadedItems);
    const ItemTables& items = loadedItems.Value()->tables;

    // 1. Ore (T16)
    const OreItemInfo ore = items.ReadOreInfo(0);
    SYN_REQUIRE(ore.valid);
    SYN_CHECK(ore.code != 0u);
    SYN_CHECK(ore.processPrice > 0u);
    SYN_CHECK(!items.ReadOreInfo(999999u).valid);

    // 2. UnitKey / MAU (T19)
    const UnitKeyItemInfo mauKey = items.ReadUnitKeyInfo(0);
    SYN_REQUIRE(mauKey.valid);
    SYN_CHECK(mauKey.maxHp > 0u);
    SYN_CHECK(mauKey.scaleX > 0.0f && mauKey.scaleZ > 0.0f);
    SYN_CHECK_EQ(items.ReadItemInfo(19, 0).durUnit, mauKey.maxHp);
    SYN_CHECK(!items.ReadUnitKeyInfo(999999u).valid);

    // 3. BattleDungeon (T23)
    const BattleDungeonItemInfo bd = items.ReadBattleDungeonInfo(0);
    SYN_REQUIRE(bd.valid);
    SYN_CHECK(bd.timeLimitSec > 0u);
    SYN_CHECK(bd.expReward > 0u);
    SYN_CHECK_EQ(items.ReadItemInfo(23, 0).timeLimitSec, bd.timeLimitSec);
    SYN_CHECK(!items.ReadBattleDungeonInfo(999999u).valid);

    // 4. GuardTower (T25)
    const GuardTowerItemInfo tower = items.ReadGuardTowerInfo(0);
    SYN_REQUIRE(tower.valid);
    SYN_CHECK(tower.maxHp > 0u);
    SYN_CHECK(tower.levelLimit > 0u);
    SYN_CHECK(tower.range > 0.0f);
    SYN_CHECK(tower.gaMin > 0u && tower.gaMax >= tower.gaMin);
    SYN_CHECK(tower.attackDelayMs > 0u);
    SYN_CHECK(!items.ReadGuardTowerInfo(999999u).valid);

    // 5. SiegeKit (T27)
    const SiegeKitItemInfo siege = items.ReadSiegeKitInfo(0);
    SYN_REQUIRE(siege.valid);
    SYN_CHECK(siege.durUnit > 0u);
    SYN_CHECK(siege.levelLimit > 0u);
    SYN_CHECK(siege.maxRange > siege.minRange);
    SYN_CHECK(siege.attackDelayMs != 0);
    SYN_CHECK(!items.ReadSiegeKitInfo(999999u).valid);

    // 6. Unit / MAU Parts (T37..T43)
    const UnitPartItemInfo arms = items.ReadUnitPartInfo(40, 0);
    SYN_REQUIRE(arms.valid);
    SYN_CHECK(arms.range > 0.0f);
    SYN_CHECK(arms.attackDelayMs > 0);
    SYN_CHECK(arms.gaMin > 0u && arms.gaMax >= arms.gaMin);
    const UnitPartItemInfo bullet = items.ReadUnitPartInfo(43, 1);
    SYN_REQUIRE(bullet.valid);
    SYN_CHECK(bullet.durability > 0u);
    SYN_CHECK(!items.ReadUnitPartInfo(6, 0).valid);

    // 7. SkillForce 7x40B mastery effects + targetClassLim
    const auto loadedSf = LoadSkillForceTables(Find(dataTable, "SkillForce.edf"), Find(enPh, "NDSkillForce.edf"));
    SYN_REQUIRE(loadedSf);
    const SkillForceTables& sf = loadedSf.Value()->table;
    const SkillForceEntry& force0 = sf.Entry(SkillForceGroup::Force, 0);
    SYN_CHECK(force0.effects[0].Active());
    SYN_CHECK(force0.effects[0].levelValues[0] != 0.0f);
    SYN_CHECK(!force0.effects[1].Active());
    const SkillForceEntry& skill0 = sf.Entry(SkillForceGroup::Skill, 0);
    SYN_CHECK(skill0.effects[0].Active());
    SYN_CHECK(skill0.effects[0].levelValues[0] > 0.0f);

    // 8. CharacterTables full blocks: Grade, Action, Exp (81 levels), FindAnimus (8x81)
    const auto loadedChar = LoadCharacterTables(Find(dataTable, "Character.edf"), Find(enPh, "NDCharacter.edf"));
    SYN_REQUIRE(loadedChar);
    const CharacterTables& chars = loadedChar.Value()->table;
    SYN_REQUIRE(chars.GradeCount() > 0);
    SYN_CHECK(!chars.Grade(0).raceTitles[0].empty());
    SYN_REQUIRE(chars.ActionCount() > 0);
    SYN_CHECK(!chars.Action(0).name.empty());
    SYN_REQUIRE(chars.ExpCount() >= 81);
    SYN_CHECK(chars.Exp(1).bellatoExp > 0.0);
    SYN_CHECK(chars.Exp(5).bellatoExp > chars.Exp(1).bellatoExp);
    const AnimusCharacterEntry* animusLv1 = chars.FindAnimus(0, 1);
    SYN_REQUIRE(animusLv1 != nullptr);
    SYN_CHECK_EQ(animusLv1->level, static_cast<std::uint8_t>(1));
    SYN_CHECK(animusLv1->maxHp > 0u);
    SYN_CHECK(chars.FindAnimus(0, 0) == nullptr);
    SYN_CHECK(chars.FindAnimus(99, 1) == nullptr);
}

SYN_TEST(EdfInstall, Wave1ExtendedEdfTables)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path dataTable = *ctx.AssetRoot() / "DataTable";
    const std::filesystem::path enPh = dataTable / "en-ph";

    const auto loadedItems = LoadItemTables(Find(dataTable, "Item.edf"));
    SYN_REQUIRE(loadedItems);
    const ItemTables& items = loadedItems.Value()->tables;

    // 1. Exp.edf (en-ph/Exp.edf)
    const auto loadedExp = LoadExpTable(Find(enPh, "Exp.edf"));
    SYN_REQUIRE(loadedExp);
    const ExpTable& exp = loadedExp.Value()->table;
    SYN_REQUIRE(exp.Count() >= 51);
    const ExpTableEntry* lv1 = exp.FindByLevel(1);
    const ExpTableEntry* lv4 = exp.FindByLevel(4);
    SYN_REQUIRE(lv1 != nullptr && lv4 != nullptr);
    SYN_CHECK(lv1->bellatoExp > 0u);
    SYN_CHECK(lv4->bellatoExp > lv1->bellatoExp);
    SYN_CHECK(exp.FindByLevel(9999u) == nullptr);

    // 2. PlayerCharacter.edf (5 race/sex presets)
    const auto loadedPc = LoadPlayerCharacterTable(Find(dataTable, "PlayerCharacter.edf"));
    SYN_REQUIRE(loadedPc);
    const PlayerCharacterTable& pc = loadedPc.Value()->table;
    SYN_REQUIRE(pc.Count() == 5u);
    for (std::uint32_t rs = 0; rs < 5u; ++rs)
    {
        const PlayerCharacterEntry* entry = pc.FindByRaceSex(rs);
        SYN_REQUIRE(entry != nullptr);
        SYN_CHECK(entry->width > 0.0f && entry->height > 0.0f);
        SYN_CHECK(entry->moveSpeed > 0.0f);
    }
    SYN_CHECK(pc.FindByRaceSex(99u) == nullptr);

    // 3. ItemSetEffect.edf
    const auto loadedSets = LoadItemSetEffectTable(Find(dataTable, "ItemSetEffect.edf"));
    SYN_REQUIRE(loadedSets);
    const ItemSetEffectTable& sets = loadedSets.Value()->table;
    SYN_REQUIRE(sets.Count() > 0);
    const ItemSetEffectEntry& set0 = sets.Entry(0);
    SYN_CHECK(set0.itemCount > 0u);
    SYN_CHECK(sets.FindByCode(set0.setCode).has_value());
    SYN_REQUIRE(set0.items[0].Valid());
    SYN_CHECK(items.FindRowByCode(set0.items[0].tableCode, set0.items[0].itemCode).has_value());
    SYN_CHECK(set0.effects[0].effectCode != 0u && set0.effects[0].value > 0.0f);

    // 4. ItemTimer.edf
    const auto loadedTimers = LoadItemTimerTable(Find(dataTable, "ItemTimer.edf"));
    SYN_REQUIRE(loadedTimers);
    const ItemTimerTable& timers = loadedTimers.Value()->table;
    SYN_REQUIRE(timers.Count() > 0);
    const ItemTimerEntry& t0 = timers.Entry(0);
    SYN_CHECK(t0.durationSec > 0u);
    SYN_CHECK(timers.FindByItem(t0.tableCode, t0.itemCode).has_value());
    SYN_CHECK(items.FindRowByCode(t0.tableCode, t0.itemCode).has_value());

    // 5. itemcash.edf + en-ph/NDItemCash.edf
    const auto loadedCash = LoadItemCashTable(Find(dataTable, "itemcash.edf"), Find(enPh, "NDItemCash.edf"));
    SYN_REQUIRE(loadedCash);
    const ItemCashTable& cash = loadedCash.Value()->table;
    SYN_REQUIRE(cash.Count() > 0);
    const ItemCashEntry& c0 = cash.Entry(0);
    SYN_CHECK(c0.cashPrice > 0u);
    SYN_CHECK(cash.FindByCode(c0.cashCode).has_value());
    SYN_CHECK(items.FindRowByCode(c0.tableCode, c0.itemCode).has_value());

    // 6. Truncated payload safety
    const std::array<std::uint8_t, 8> junk{};
    SYN_CHECK(!ExpTable::Parse(junk).Ok());
    SYN_CHECK(!PlayerCharacterTable::Parse(junk).Ok());
    SYN_CHECK(!ItemSetEffectTable::Parse(junk).Ok());
    SYN_CHECK(!ItemTimerTable::Parse(junk).Ok());
    SYN_CHECK(!ItemCashTable::Parse(junk, {}).Ok());
}

SYN_TEST(EdfInstall, Wave2PricesCombatStatsQuestAndRemainingEdfs)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path dataTable = *ctx.AssetRoot() / "DataTable";
    const std::filesystem::path enPh = dataTable / "en-ph";

    const auto loadedItems = LoadItemTables(Find(dataTable, "Item.edf"));
    SYN_REQUIRE(loadedItems);
    const ItemTables& items = loadedItems.Value()->tables;

    // 1. Store Buy / Sell / Repair / OreCutting / Special Currency Price helpers (sub_463F20..sub_464730)
    const ItemBaseInfo dagger = items.ReadItemInfo(6, 0);
    SYN_REQUIRE(dagger.valid && dagger.stdPrice > 0u);
    StorePriceContext priceCtx;
    priceCtx.taxRate = 0.05f;
    priceCtx.buyerRaceSex = 0;
    const std::uint64_t buy1 = ComputeStoreBuyPrice(dagger, 1, priceCtx);
    const std::uint64_t buy2 = ComputeStoreBuyPrice(dagger, 2, priceCtx);
    const std::uint64_t sellFull = ComputeStoreSellPrice(dagger, 6, 1, 1.0f, priceCtx);
    const std::uint64_t sellHalf = ComputeStoreSellPrice(dagger, 6, 1, 0.5f, priceCtx);
    SYN_CHECK(buy1 >= dagger.stdPrice);
    SYN_CHECK(buy2 >= buy1 * 2u - 1u);
    SYN_CHECK(sellFull > 0u && sellFull < buy1);
    SYN_CHECK(sellHalf <= sellFull);

    const OreItemInfo ore0 = items.ReadOreInfo(0);
    SYN_REQUIRE(ore0.valid);
    SYN_CHECK(IsProcessableOre(ore0));
    const double oreCut1 = ComputeOreProcessPrice(ore0, 1, priceCtx);
    const double oreCut5 = ComputeOreProcessPrice(ore0, 5, priceCtx);
    SYN_CHECK(oreCut1 >= static_cast<double>(ore0.processPrice));
    SYN_CHECK(oreCut5 > oreCut1 * 4.5);

    // Special currency dispatch sanity
    ItemBaseInfo synthCurrency;
    synthCurrency.valid = true;
    synthCurrency.money = 4;
    synthCurrency.procPoint = 250;
    SYN_CHECK_EQ(ComputeSpecialCurrencyPrice(synthCurrency, 3, priceCtx), std::uint64_t{750});
    synthCurrency.money = 5;
    synthCurrency.killPoint = 400;
    SYN_CHECK_EQ(ComputeSpecialCurrencyPrice(synthCurrency, 2, priceCtx), std::uint64_t{800});
    synthCurrency.storePrice = 1000;
    SYN_CHECK_EQ(ComputeStoreRepairOrUnitPrice(synthCurrency, 1, priceCtx), std::uint64_t{1050});

    // 2. Resource / Talic (T17, sub_463530/4635B0/4635F0) & UnitPart full fields (T37..T39, sub_463EC0)
    std::size_t talicCount = 0;
    std::size_t upgradeEffectItems = 0;
    const std::uint32_t resRows = items.Table(17).count;
    for (std::uint32_t r = 0; r < resRows; ++r)
    {
        const ResourceItemInfo res = items.ReadResourceInfo(r);
        if (res.valid)
        {
            if (res.isTalic)
            {
                ++talicCount;
            }
            if (res.upgradeEffectCount > 0u)
            {
                ++upgradeEffectItems;
            }
        }
    }
    SYN_CHECK(talicCount > 0);
    SYN_CHECK(upgradeEffectItems > 0);

    const UnitPartItemInfo unitUpper = items.ReadUnitPartInfo(38, 0);
    SYN_REQUIRE(unitUpper.valid);
    SYN_CHECK_EQ(unitUpper.partSlot, static_cast<std::uint8_t>(1));
    SYN_CHECK(unitUpper.defFc > 0u);
    SYN_CHECK(unitUpper.reqLevel > 0u);

    // 3. MonsterCharacter combat stats (Character.edf B02)
    const auto loadedChar = LoadCharacterTables(Find(dataTable, "Character.edf"), Find(enPh, "NDCharacter.edf"));
    SYN_REQUIRE(loadedChar);
    const CharacterTables& chars = loadedChar.Value()->table;
    SYN_REQUIRE(chars.MonsterCount() > 100);
    const MonsterCharacterEntry& mon0 = chars.Monster(0);
    const MonsterCharacterEntry& mon100 = chars.Monster(100);
    SYN_CHECK(mon0.maxHp > 0u && mon0.attackDelayMs > 0u);
    SYN_CHECK(mon100.maxHp > mon0.maxHp && mon100.defFc > 0u);

    // 4. Quest objective desc texts & event triggers (Quest.edf B00..B07)
    const auto loadedQuests = LoadQuestTables(Find(dataTable, "Quest.edf"), Find(enPh, "NDQuest.edf"));
    SYN_REQUIRE(loadedQuests);
    const QuestTables& quests = loadedQuests.Value()->table;
    const QuestEntry& q0 = quests.Entry(0);
    SYN_CHECK(q0.objectives[0].Active());
    SYN_CHECK(!q0.objectives[0].descTextA.empty());
    const std::vector<QuestEventEntry> q0Events = quests.FindEventsForQuest(q0.questCode);
    SYN_CHECK(!q0Events.empty());

    // 5. ItemSetEffect EvaluateActiveBonuses
    const auto loadedSets = LoadItemSetEffectTable(Find(dataTable, "ItemSetEffect.edf"));
    SYN_REQUIRE(loadedSets);
    const ItemSetEffectTable& sets = loadedSets.Value()->table;
    const ItemSetEffectEntry& set0 = sets.Entry(0);
    std::vector<ItemSetMemberRef> equipped;
    for (const ItemSetMemberRef& ref : set0.items)
    {
        if (ref.Valid())
        {
            equipped.push_back(ref);
        }
    }
    const std::vector<ActiveSetBonus> bonuses = sets.EvaluateActiveBonuses(equipped);
    SYN_CHECK(!bonuses.empty());

    // 6. Remaining 5 shipped EDF tables: ItemCombine, ItemPremium, MsgEvent, EventShip, PcRoom
    const auto loadedCombine = LoadItemCombineTable(Find(dataTable, "ItemCombine.edf"));
    SYN_REQUIRE(loadedCombine);
    const ItemCombineTable& combine = loadedCombine.Value()->table;
    SYN_REQUIRE(combine.RecipeCount() > 1000 && combine.PoolCount() > 100);
    const ItemCombineRecipeRow cr0 = combine.Recipe(0);
    SYN_REQUIRE(cr0.valid && cr0.outputPoolIndex < combine.PoolCount());
    const ItemCombineOutputPool cp0 = combine.Pool(cr0.outputPoolIndex);
    SYN_REQUIRE(cp0.valid && !cp0.outputs.empty());
    SYN_CHECK(cp0.outputs[0].Valid());
    SYN_CHECK(items.FindRowByCode(cp0.outputs[0].tableCode, cp0.outputs[0].itemCode).has_value());

    const auto loadedPremium = LoadItemPremiumTable(Find(dataTable, "ItemPremium.edf"));
    SYN_REQUIRE(loadedPremium);
    SYN_CHECK(loadedPremium.Value()->table.Count() > 0);
    SYN_CHECK(loadedPremium.Value()->table.Entry(0).primaryItemCode != 0u);

    const auto loadedMsgEv = LoadMsgEventTable(Find(dataTable, "MsgEvent.edf"), Find(enPh, "NDMsgEvent.edf"));
    SYN_REQUIRE(loadedMsgEv);
    const MsgEventTable& msgEv = loadedMsgEv.Value()->table;
    SYN_REQUIRE(msgEv.Count() > 0);
    SYN_CHECK(msgEv.FindByCode("event01").has_value());
    SYN_CHECK(!msgEv.Entry(0).message.empty());

    const auto loadedShip = LoadEventShipTable(Find(dataTable, "EventShip.edf"), Find(enPh, "NDEventShip.edf"));
    SYN_REQUIRE(loadedShip);
    const EventShipTable& ship = loadedShip.Value()->table;
    SYN_CHECK(ship.ScheduleCount() > 0);
    SYN_CHECK(ship.RouteCount(0) > 0 && ship.TimetableCount(0) > 0 && ship.TextCount() > 0);

    const auto loadedPcRoom = LoadPcRoomTable(Find(enPh, "PcRoom.edf"));
    SYN_REQUIRE(loadedPcRoom);
    SYN_CHECK(loadedPcRoom.Value()->table.Count() > 0);
    SYN_CHECK(loadedPcRoom.Value()->table.Entry(0).primaryItemCode != 0u);

    // 7. Truncated payload safety
    const std::array<std::uint8_t, 8> junk{};
    SYN_CHECK(!ItemCombineTable::Parse(junk).Ok());
    SYN_CHECK(!ItemPremiumTable::Parse(junk).Ok());
    SYN_CHECK(!MsgEventTable::Parse(junk, {}).Ok());
    SYN_CHECK(!EventShipTable::Parse(junk, {}).Ok());
    SYN_CHECK(!PcRoomTable::Parse(junk).Ok());
}
