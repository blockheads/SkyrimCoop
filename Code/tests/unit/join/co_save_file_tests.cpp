#include <catch2/catch.hpp>
#include <filesystem>
#include <fstream>
#include <join/rules/CoSaveFiles.h>

using namespace Coop;
using namespace std::string_literals;
using namespace std::string_view_literals;

namespace
{
std::string Word(uint32_t aValue)
{
    return {static_cast<char>(aValue), static_cast<char>(aValue >> 8), static_cast<char>(aValue >> 16),
            static_cast<char>(aValue >> 24)};
}

std::string Header(uint32_t aPlugins)
{
    // Format 1, SKSE 2.3.1 and Skyrim 1.7.104 as written in a Steam co-save.
    return "SKSE\x01\0\0\0\x10\0\x03\x02\x80\x06\x07\x01"s + Word(aPlugins);
}

std::string Block(std::string_view aDiskTag, uint32_t aField, std::string_view aBytes)
{
    return std::string(aDiskTag) + Word(aField) + Word(static_cast<uint32_t>(aBytes.size())) + std::string(aBytes);
}

std::string Core()
{
    // A short PLGN list and the repeated, empty REGE records from SKSE's own plugin (UID zero).
    const auto list = Block("NGLP", 0, "\x01\0\0\x0a\0Skyrim.esm"sv);
    const auto end = Block("EGER", 1, {});
    return Block("\0\0\0\0"sv, 3, list + end + end);
}

void Reject(std::string_view aFile)
{
    CHECK_FALSE(ReadCoSave(aFile));
    CHECK_FALSE(ProjectCoSave(aFile, "guest"));
}
} // namespace

TEST_CASE("Projection replaces the whole legacy SKCP block and preserves its neighbours", "[join][co-save]")
{
    const auto legacy =
        Block("PCKS", 3, Block("QSYS", 1, "quests") + Block("RAHC", 4, "characters") + Block("LLOF", 1, "followers"));
    // Another plugin uses WRLD too, and its payload happens to contain our signature.
    const auto other = Block("TEST", 1, Block("DLRW", 7, "PCKS\0private"sv));
    const auto prefix = Header(3) + Core();
    const auto file = prefix + legacy + other;
    CHECK_FALSE(ReadCoSave(file));

    const auto projected = ProjectCoSave(file, "A\0B"sv);
    REQUIRE(projected);
    const auto expected = "PCKS\x01\0\0\0\x0f\0\0\0DLRW\x01\0\0\0\x03\0\0\0A\0B"s;
    auto complete = prefix;
    complete += expected;
    complete += other;
    CHECK(*projected == complete);
    const auto world = ReadCoSave(*projected);
    REQUIRE(world);
    CHECK(*world == "A\0B"sv);
    CHECK(ProjectCoSave(*projected, *world) == projected);
}

TEST_CASE("A co-save without SKCP gains one plugin and an existing world loses all other SKCP records",
          "[join][co-save]")
{
    const auto record = Block("DLRW", 1, "guest");
    const auto expected = Header(2) + Core() + Block("PCKS", 1, record);
    const auto plain = Header(1) + Core();
    CHECK_FALSE(ReadCoSave(plain));
    CHECK(ProjectCoSave(plain, "guest") == expected);

    const auto mixed = Header(2) + Core() +
                       Block("PCKS", 3, Block("RAHC", 4, "private") + Block("DLRW", 1, "host") + Block("FUTR", 2, "x"));
    CHECK(ReadCoSave(mixed) == "host"sv);
    CHECK(ProjectCoSave(mixed, "guest") == expected);
    CHECK_FALSE(ProjectCoSave(mixed, {}));
}

TEST_CASE("A large world uses the full record length and reads as a view of the file", "[join][co-save]")
{
    const auto file = Header(1) + Core();
    std::string records(2 * 1024 * 1024 + 13, '\0');
    records.front() = 'A';
    records.back() = 'Z';
    const auto projected = ProjectCoSave(file, records);
    REQUIRE(projected);
    REQUIRE(projected->size() == file.size() + 24 + records.size());
    const auto world = ReadCoSave(*projected);
    REQUIRE(world);
    CHECK(*world == records);
    CHECK(world->data() == std::string_view(*projected).substr(file.size() + 24).data());
}

TEST_CASE("A recoverable party still permits a private projection for the other players",
          "[join][co-save][save-freeze][req:features/session:R3]")
{
    const auto file = Header(2) + Core() + Block("PCKS", 1, Block("DLRW", kInterruptedWorldVersion, "world"));
    REQUIRE(ReadCoSave(file) == "world"sv);
    const auto guest = ProjectCoSave(file, "guest");
    REQUIRE(guest);
    CHECK(ReadCoSave(*guest) == "guest"sv);
    Reject(Header(2) + Core() + Block("PCKS", 1, Block("DLRW", kInterruptedWorldVersion, "")));
}

TEST_CASE("A world is usable only after validating every plugin and the end of the co-save", "[join][co-save]")
{
    const auto ours = Block("PCKS", 1, Block("DLRW", 1, "world"));
    const auto other = Block("TEST", 1, Block("DATA", 1, "abc"));
    const auto plugins = Core() + ours + other;
    const auto file = Header(3) + plugins;
    REQUIRE(ReadCoSave(file) == "world"sv);
    for (size_t size = 0; size < file.size(); ++size)
    {
        CAPTURE(size);
        Reject(std::string_view(file).substr(0, size));
    }
    Reject("NOPE" + file.substr(4));
    Reject("SKSE" + Word(0) + file.substr(8));
    Reject("SKSE" + Word(2) + file.substr(8));
    Reject(Header(2) + plugins);
    Reject(Header(UINT32_MAX) + plugins);
    Reject(file + "x");
    Reject(Header(4) + plugins + ours);
    Reject(Header(4) + plugins + other);
}

TEST_CASE("Record counts and lengths must fit their own plugin exactly", "[join][co-save]")
{
    const auto prefix = Header(3) + Core() + Block("PCKS", 1, Block("DLRW", 1, "world"));
    const auto record = Block("DATA", 1, "abc");
    Reject(prefix + Block("TEST", 0, {}));
    Reject(prefix + Block("TEST", 2, record));
    Reject(prefix + Block("TEST", 1, record + record));
    Reject(prefix + Block("TEST", 1, record + "x"));
    Reject(prefix + "TEST" + Word(1) + Word(UINT32_MAX) + record);
    Reject(prefix + Block("TEST", 1, "DATA" + Word(1) + Word(UINT32_MAX)));
    Reject(Header(3) + Block("TEST", 1, "DATA" + Word(1) + Word(1)) + Core() +
           Block("PCKS", 1, Block("DLRW", 1, "world")));
}

TEST_CASE("Duplicate, unsupported or empty WRLD records fail closed", "[join][co-save]")
{
    const auto prefix = Header(2) + Core();
    const auto world = Block("DLRW", 1, "world");
    Reject(prefix + Block("PCKS", 2, world + world));
    Reject(prefix + Block("PCKS", 1, world + Block("RAHC", 4, "hidden")));
    Reject(prefix + Block("PCKS", 1, Block("DLRW", 2, "newer")));
    Reject(prefix + Block("PCKS", 1, Block("DLRW", 1, {})));
}

TEST_CASE("A recorded Steam co-save keeps every SKSE registration when the guest replaces SKCP", "[join][co-save]")
{
    // Duo client, questwalk MQ202, Skyrim 1.7.104 and SKSE 2.3.1. The other plugin is SKSE itself.
    const auto path = std::filesystem::path(__FILE__).parent_path() / "fixtures/questwalk-MQ202.skse";
    std::ifstream input(path, std::ios::binary);
    REQUIRE(input);
    const std::string file(std::istreambuf_iterator<char>{input}, {});
    REQUIRE(file.size() == 2699);
    constexpr auto block = 2641;
    CHECK(file.substr(block, 4) == "PCKS");
    CHECK_FALSE(ReadCoSave(file)); // The previous format wrote three records with no WRLD.
    const auto guest = ProjectCoSave(file, "guest");
    REQUIRE(guest);
    CHECK(guest->substr(0, block) == file.substr(0, block));
    CHECK(guest->size() == block + 24 + 5);
    CHECK(ReadCoSave(*guest) == "guest"sv);
    CHECK(ProjectCoSave(*guest, "guest") == guest);
}
