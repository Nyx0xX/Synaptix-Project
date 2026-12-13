#include "TestHarness.h"

#include "core/File.h"
#include "data/EdfContainer.h"
#include "data/ItemNames.h"
#include "data/ItemTables.h"
#include "data/RecordArray.h"
#include "data/StringTable.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <random>
#include <string>
#include <vector>

using namespace synaptix;
using namespace synaptix::data;

namespace
{
bool HasEdfExtension(const std::filesystem::path& path)
{
    std::string extension = path.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return extension == ".edf";
}

std::vector<std::filesystem::path> EnumerateEdfFiles(const std::filesystem::path& dataTable)
{
    std::vector<std::filesystem::path> files;
    std::error_code error;
    for (std::filesystem::recursive_directory_iterator it(dataTable, error), end; !error && it != end; it.increment(error))
    {
        if (it->is_regular_file(error) && HasEdfExtension(it->path()))
        {
            files.push_back(it->path());
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

std::vector<std::filesystem::path> FilesNamed(const std::filesystem::path& dataTable, const std::string& name)
{
    std::vector<std::filesystem::path> result;
    for (const std::filesystem::path& file : EnumerateEdfFiles(dataTable))
    {
        std::string lower = file.filename().string();
        std::string wanted = name;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        std::transform(wanted.begin(), wanted.end(), wanted.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (lower == wanted)
        {
            result.push_back(file);
        }
    }
    return result;
}

std::string Relative(const std::filesystem::path& file, const std::filesystem::path& root)
{
    return std::filesystem::relative(file, root).generic_string();
}
} // namespace

SYN_TEST(EdfInstall, EveryFileDecodes)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path dataTable = *ctx.AssetRoot() / "DataTable";
    const std::vector<std::filesystem::path> files = EnumerateEdfFiles(dataTable);
    SYN_REQUIRE(!files.empty());

    int exact = 0;
    int partial = 0;
    int undecodable = 0;
    int sizeMismatch = 0;
    for (const std::filesystem::path& file : files)
    {
        const std::string relative = Relative(file, dataTable);
        std::error_code error;
        const std::uintmax_t fileSize = std::filesystem::file_size(file, error);
        const auto decoded = LoadEdf(file);
        if (!decoded)
        {
            ++undecodable;
            ctx.Note(std::format("{}: DECODE FAILED: {}", relative, decoded.GetError().message));
            continue;
        }
        const EdfDecoded& edf = decoded.Value();
        const std::uint64_t accounted = kEdfMagicSize + 4 + edf.payload.size() + kEdfKeySize + edf.trailingBytes;
        if (accounted != fileSize)
        {
            ++sizeMismatch;
        }
        const RecordArrayWalk walk = WalkRecordArrays(edf.payload);
        const std::string walkText = walk.consumedExactly
                                         ? std::format("{} blocks, exact", walk.blocks.size())
                                         : std::format("{} blocks, partial at {}", walk.blocks.size(), walk.consumedBytes);
        (walk.consumedExactly ? exact : partial)++;
        ctx.Note(std::format("{} | file {} | payload {} | trailing {} | {}", relative, fileSize, edf.payload.size(),
                             edf.trailingBytes, walkText));
    }
    ctx.Note(std::format("totals: {} files, {} walk exactly, {} partial, {} undecodable", files.size(), exact, partial,
                         undecodable));
    SYN_CHECK_EQ(undecodable, 0);
    SYN_CHECK_EQ(sizeMismatch, 0);
}

SYN_TEST(EdfInstall, ItemEdfParses)
{
    SYN_REQUIRE_ASSETS(ctx);
    const auto files = FilesNamed(*ctx.AssetRoot() / "DataTable", "Item.edf");
    SYN_REQUIRE(!files.empty());
    const auto loaded = LoadItemTables(files.front());
    if (!loaded)
    {
        ctx.Note("Item.edf parse error: " + loaded.GetError().message);
    }
    SYN_REQUIRE(loaded);
    const ItemTables& tables = loaded.Value()->tables;
    ctx.Note(std::format("Item.edf: sequentialFallback={} metadata={} unknownSections={} consumed={} of {}",
                         tables.UsedSequentialFallback(), tables.HasMetadata(), tables.UnknownSectionCount(),
                         tables.ConsumedBytes(), loaded.Value()->edf.payload.size()));
    int present = 0;
    for (std::uint32_t i = 0; i < tables.TableCount(); ++i)
    {
        if (!tables.HasTable(i))
        {
            ctx.Note(std::format("table {} {}: absent", i, kItemTableNames[i]));
            continue;
        }
        ++present;
        const RecordArrayView view = tables.Table(i);
        ctx.Note(std::format("table {} {} count {} stride {}", i, kItemTableNames[i], view.count, view.stride));
        SYN_CHECK_EQ(static_cast<std::uint64_t>(view.count) * view.stride, static_cast<std::uint64_t>(view.bytes.size()));
    }
    SYN_CHECK(present > 0);
}

SYN_TEST(EdfInstall, NdItemMatchesItem)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path dataTable = *ctx.AssetRoot() / "DataTable";
    const auto itemFiles = FilesNamed(dataTable, "Item.edf");
    SYN_REQUIRE(!itemFiles.empty());
    const auto items = LoadItemTables(itemFiles.front());
    SYN_REQUIRE(items);
    const ItemTables& tables = items.Value()->tables;

    // Owner rule (2026-11-22): en-ph is the active locale and must match Item.edf row for row. Other locales must
    // parse exactly (native tolerates count differences: it attaches min(count, rows) names); differences are notes.
    bool primarySeen = false;
    int primaryMismatches = 0;
    int parseFailures = 0;
    for (const std::filesystem::path& file : FilesNamed(dataTable, "NDItem.edf"))
    {
        const std::string relative = Relative(file, dataTable);
        std::string locale = file.parent_path().filename().string();
        std::transform(locale.begin(), locale.end(), locale.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        const bool primary = locale == "en-ph";
        primarySeen = primarySeen || primary;
        const auto names = LoadItemNames(file);
        if (!names)
        {
            ctx.Note(relative + ": PARSE FAILED: " + names.GetError().message);
            ++parseFailures;
            continue;
        }
        const ItemNames& block = names.Value()->names;
        ctx.Note(std::format("{}: {} name sections, {} description sections, {} extra texts, consumed {} of {} ({})",
                             relative, block.NameSectionCount(), block.DescriptionSectionCount(), block.ExtraTextCount(),
                             block.ConsumedBytes(), names.Value()->edf.payload.size(), primary ? "primary, strict" : "informational"));
        SYN_CHECK_EQ(block.NameSectionCount(), kNameSectionLimit);
        SYN_CHECK_EQ(block.DescriptionSectionCount(), kDescriptionSectionLimit);
        SYN_CHECK_EQ(block.ConsumedBytes(), names.Value()->edf.payload.size());
        int differences = 0;
        for (std::uint32_t t = 0; t < block.NameSectionCount(); ++t)
        {
            const std::uint32_t rows = tables.HasTable(t) ? tables.Table(t).count : 0u;
            if (rows != block.NameCount(t))
            {
                ++differences;
                ctx.Note(std::format("{}: table {} name count {} vs item rows {}", relative, t, block.NameCount(t), rows));
            }
        }
        if (primary)
        {
            primaryMismatches += differences;
        }
        else if (differences != 0)
        {
            ctx.Note(std::format("{}: {} tables differ from Item.edf (known legacy locale, informational)", relative, differences));
        }
    }
    SYN_CHECK(primarySeen);
    SYN_CHECK_EQ(parseFailures, 0);
    SYN_CHECK_EQ(primaryMismatches, 0);
}

SYN_TEST(EdfInstall, NdLanguageParses)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path dataTable = *ctx.AssetRoot() / "DataTable";
    const auto files = FilesNamed(dataTable, "NDLanguage.edf");
    SYN_REQUIRE(!files.empty());
    for (const std::filesystem::path& file : files)
    {
        const std::string relative = Relative(file, dataTable);
        const auto loaded = LoadStringTable(file);
        if (!loaded)
        {
            ctx.Note(relative + ": PARSE FAILED: " + loaded.GetError().message);
        }
        SYN_REQUIRE(loaded);
        ctx.Note(std::format("{}: {} entries, consumed exactly {}", relative, loaded.Value()->table.Count(),
                             loaded.Value()->table.ConsumedExactly()));
        SYN_CHECK(loaded.Value()->table.ConsumedExactly());
        SYN_CHECK(loaded.Value()->table.Count() > 0);
    }
}

SYN_TEST(EdfInstall, TruncatedAndCorruptedRealFilesFailCleanly)
{
    SYN_REQUIRE_ASSETS(ctx);
    const std::filesystem::path dataTable = *ctx.AssetRoot() / "DataTable";
    const auto itemFiles = FilesNamed(dataTable, "Item.edf");
    SYN_REQUIRE(!itemFiles.empty());

    std::filesystem::path smallest;
    std::uintmax_t smallestSize = ~std::uintmax_t(0);
    for (const std::filesystem::path& file : EnumerateEdfFiles(dataTable))
    {
        std::error_code error;
        const std::uintmax_t size = std::filesystem::file_size(file, error);
        if (!error && size > 400 && size < smallestSize)
        {
            smallest = file;
            smallestSize = size;
        }
    }
    SYN_REQUIRE(!smallest.empty());

    struct Target
    {
        std::filesystem::path path;
        bool isItem;
    };
    const Target targets[] = {{itemFiles.front(), true}, {smallest, false}};
    int outcomes = 0;
    for (const Target& target : targets)
    {
        const auto raw = core::ReadFile(target.path);
        SYN_REQUIRE(raw);
        const std::vector<std::uint8_t>& bytes = raw.Value();

        const auto parse = [&](std::span<const std::uint8_t> payload)
        {
            if (target.isItem)
            {
                (void)ItemTables::Parse(payload);
                (void)ItemNames::Parse(payload);
            }
            else
            {
                (void)WalkRecordArrays(payload);
                (void)StringTable::Parse(payload);
            }
            ++outcomes;
        };

        for (std::size_t i = 0; i < 64; ++i)
        {
            const std::size_t length = bytes.size() * i / 64;
            const auto decoded = DecodeEdf(std::span<const std::uint8_t>(bytes.data(), length));
            if (decoded)
            {
                parse(decoded.Value().payload);
            }
            else
            {
                ++outcomes;
            }
        }

        const auto decoded = DecodeEdf(bytes);
        SYN_REQUIRE(decoded);
        std::mt19937 random(0x5EEDu);
        for (int i = 0; i < 64; ++i)
        {
            std::vector<std::uint8_t> payload = decoded.Value().payload;
            if (!payload.empty())
            {
                const std::size_t position = random() % std::min<std::size_t>(payload.size(), 4096);
                payload[position] = static_cast<std::uint8_t>(payload[position] ^ (1u << (random() % 8)) ^ (random() & 0xFF));
            }
            parse(payload);
        }
    }
    SYN_CHECK_EQ(outcomes, 256);
}
