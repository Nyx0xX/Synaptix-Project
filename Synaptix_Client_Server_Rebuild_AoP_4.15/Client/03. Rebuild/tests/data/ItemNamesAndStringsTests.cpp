#include "TestHarness.h"

#include "DataTestSupport.h"
#include "data/ItemNames.h"
#include "data/StringTable.h"

#include <string>
#include <vector>

using namespace synaptix;
using namespace synaptix::data;

namespace
{
void PutNameBlock(std::vector<std::uint8_t>& payload, const std::vector<std::string>& names)
{
    test::Put32(payload, static_cast<std::uint32_t>(names.size()));
    for (const std::string& name : names)
    {
        test::PutFixed(payload, name, kItemNameBytes);
    }
}

void PutDescription(std::vector<std::uint8_t>& payload, std::uint32_t id, const std::string& text, bool nul = true)
{
    test::Put32(payload, id);
    test::Put32(payload, 0);
    test::Put32(payload, static_cast<std::uint32_t>(text.size() + (nul ? 1 : 0)));
    test::PutText(payload, text);
    if (nul)
    {
        payload.push_back(0);
    }
}

std::vector<std::uint8_t> BuildNames(bool withDescriptions, bool withExtra = true)
{
    std::vector<std::uint8_t> payload;
    for (std::size_t i = 0; i < kNameSectionLimit; ++i)
    {
        if (i == 0)
        {
            PutNameBlock(payload, {"Default Face1", "Default Face2"});
        }
        else if (i == 1)
        {
            PutNameBlock(payload, {std::string(64, 'x')});
        }
        else
        {
            PutNameBlock(payload, {});
        }
    }
    if (withDescriptions)
    {
        for (std::size_t i = 0; i < kDescriptionSectionLimit; ++i)
        {
            if (i == 1)
            {
                test::Put32(payload, 2);
                PutDescription(payload, 5, "first description");
                PutDescription(payload, 9, "no terminator", false);
            }
            else
            {
                test::Put32(payload, 0);
            }
        }
        if (withExtra)
        {
            test::Put32(payload, 2);
            test::Put32(payload, 0);
            test::PutFixed(payload, "a1", kExtraTextKeyBytes);
            test::Put32(payload, 6);
            test::PutText(payload, "Hello");
            payload.push_back(0);
            test::Put32(payload, 1);
            test::PutFixed(payload, "a2", kExtraTextKeyBytes);
            test::Put32(payload, 0);
        }
    }
    return payload;
}
} // namespace

SYN_TEST(ItemNames, ParsesNamesAndDescriptions)
{
    const std::vector<std::uint8_t> payload = BuildNames(true);
    const auto parsed = ItemNames::Parse(payload);
    SYN_REQUIRE(parsed);
    const ItemNames& names = parsed.Value();
    SYN_CHECK_EQ(names.NameSectionCount(), kNameSectionLimit);
    SYN_CHECK_EQ(names.NameCount(0), 2u);
    SYN_CHECK_EQ(names.NameCount(1), 1u);
    SYN_CHECK_EQ(names.NameCount(99), 0u);
    SYN_CHECK_EQ(names.Name(0, 0), std::string_view("Default Face1"));
    SYN_CHECK_EQ(names.Name(0, 1), std::string_view("Default Face2"));
    SYN_CHECK_EQ(names.Name(1, 0).size(), std::size_t(64));
    SYN_CHECK(names.Name(0, 2).empty());
    SYN_CHECK(names.Name(60, 0).empty());
    SYN_CHECK_EQ(names.DescriptionSectionCount(), kDescriptionSectionLimit);
    SYN_CHECK_EQ(names.DescriptionCount(1), std::size_t(2));
    SYN_CHECK_EQ(names.Description(1, 5), std::string_view("first description"));
    SYN_CHECK_EQ(names.Description(1, 9), std::string_view("no terminator"));
    SYN_CHECK(names.Description(1, 6).empty());
    SYN_CHECK(names.Description(0, 5).empty());
    SYN_CHECK_EQ(names.ExtraTextCount(), std::size_t(2));
    SYN_CHECK_EQ(names.Extra(0).id, 0u);
    SYN_CHECK_EQ(names.Extra(0).key, std::string_view("a1"));
    SYN_CHECK_EQ(names.Extra(0).text, std::string_view("Hello"));
    SYN_CHECK(names.Extra(1).text.empty());
    SYN_CHECK(names.Extra(5).key.empty());
    SYN_CHECK_EQ(names.ConsumedBytes(), payload.size());
}

SYN_TEST(ItemNames, EveryMissingSectionIsAnError)
{
    SYN_CHECK(!ItemNames::Parse(BuildNames(false)));
    SYN_CHECK(!ItemNames::Parse(BuildNames(true, false)));
    std::vector<std::uint8_t> extra = BuildNames(true);
    extra.push_back(0);
    SYN_CHECK(!ItemNames::Parse(extra));
    const std::vector<std::uint8_t> valid = BuildNames(true);
    int accepted = 0;
    for (std::size_t length = 0; length < valid.size(); ++length)
    {
        accepted += ItemNames::Parse(std::span<const std::uint8_t>(valid.data(), length)).Ok() ? 1 : 0;
    }
    SYN_CHECK_EQ(accepted, 0);
}

SYN_TEST(ItemNames, TruncatedNameBlockIsAnError)
{
    std::vector<std::uint8_t> payload;
    PutNameBlock(payload, {"a", "b", "c"});
    payload.resize(payload.size() - 10);
    SYN_CHECK(!ItemNames::Parse(payload));
    SYN_CHECK(!ItemNames::Parse({}));

    std::vector<std::uint8_t> huge;
    test::Put32(huge, 0xFFFFFFFFu);
    huge.insert(huge.end(), 100, 0);
    SYN_CHECK(!ItemNames::Parse(huge));
}

SYN_TEST(StringTable, FindsStringsAndStripsTrailingNuls)
{
    std::vector<std::uint8_t> payload;
    test::Put32(payload, 3);
    test::Put32(payload, 10);
    test::Put32(payload, 6);
    test::PutText(payload, "Hello");
    payload.push_back(0);
    test::Put32(payload, 20);
    test::Put32(payload, 0);
    test::Put32(payload, static_cast<std::uint32_t>(-5));
    test::Put32(payload, 8);
    test::PutText(payload, "abc");
    payload.insert(payload.end(), 5, 0);
    const auto parsed = StringTable::Parse(payload);
    SYN_REQUIRE(parsed);
    SYN_CHECK_EQ(parsed.Value().Count(), 3u);
    SYN_CHECK(parsed.Value().ConsumedExactly());
    SYN_CHECK_EQ(*parsed.Value().Find(10), std::string_view("Hello"));
    SYN_REQUIRE(parsed.Value().Find(20).has_value());
    SYN_CHECK(parsed.Value().Find(20)->empty());
    SYN_CHECK_EQ(*parsed.Value().Find(-5), std::string_view("abc"));
    SYN_CHECK(!parsed.Value().Find(11).has_value());
}

SYN_TEST(StringTable, FirstDuplicateWins)
{
    std::vector<std::uint8_t> payload;
    test::Put32(payload, 2);
    for (const char* text : {"one", "two"})
    {
        test::Put32(payload, 7);
        test::Put32(payload, 3);
        test::PutText(payload, text);
    }
    const auto parsed = StringTable::Parse(payload);
    SYN_REQUIRE(parsed);
    SYN_CHECK_EQ(parsed.Value().Count(), 2u);
    SYN_CHECK_EQ(*parsed.Value().Find(7), std::string_view("one"));
}

SYN_TEST(StringTable, MalformedInputsAreErrors)
{
    std::vector<std::uint8_t> runsPast;
    test::Put32(runsPast, 1);
    test::Put32(runsPast, 1);
    test::Put32(runsPast, 100);
    test::PutText(runsPast, "short");
    SYN_CHECK(!StringTable::Parse(runsPast));

    std::vector<std::uint8_t> negative;
    test::Put32(negative, 1);
    test::Put32(negative, 1);
    test::Put32(negative, static_cast<std::uint32_t>(-1));
    negative.insert(negative.end(), 16, 0);
    SYN_CHECK(!StringTable::Parse(negative));

    std::vector<std::uint8_t> tooManyEntries;
    test::Put32(tooManyEntries, 0x7FFFFFFFu);
    tooManyEntries.insert(tooManyEntries.end(), 32, 0);
    SYN_CHECK(!StringTable::Parse(tooManyEntries));

    SYN_CHECK(!StringTable::Parse({}));
    SYN_CHECK(!StringTable::Parse(std::vector<std::uint8_t>{1, 2}));
}

SYN_TEST(StringTable, EmptyTableAndTrailingJunk)
{
    std::vector<std::uint8_t> empty;
    test::Put32(empty, 0);
    const auto parsed = StringTable::Parse(empty);
    SYN_REQUIRE(parsed);
    SYN_CHECK_EQ(parsed.Value().Count(), 0u);
    SYN_CHECK(parsed.Value().ConsumedExactly());

    empty.push_back(1);
    const auto junk = StringTable::Parse(empty);
    SYN_REQUIRE(junk);
    SYN_CHECK(!junk.Value().ConsumedExactly());
}
