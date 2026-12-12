#include <Wire/Archive.h>
#include <catch2/catch.hpp>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <join/LocalCharacters.h>
#include <join/SaveTransfer.h>
#include <join/rules/Arrival.h>
#include <string>
#include <system_error>
#include <vector>

using namespace Coop;

namespace
{
namespace fs = std::filesystem;
constexpr uint64_t kAccount = 0xfedcba9876543210ULL;
constexpr CharacterId kId{0x8000000000000001ULL};

struct Folder
{
    const fs::path root =
        fs::temp_directory_path() /
        ("coop-records-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const fs::path directory = root / "characters";
    const fs::path record = directory / "fedcba9876543210-8000000000000001.rec";
    const LocalCharacters files{directory};

    Folder()
    {
        REQUIRE(fs::create_directory(root));
    }
    ~Folder()
    {
        std::error_code error;
        fs::remove_all(root, error);
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;
    Folder(Folder&&) = delete;
    Folder& operator=(Folder&&) = delete;
};

Character Guest()
{
    Character guest{kId, {SubjectId{0x100000005ULL}, LifeId{37}}};
    guest.account = kAccount;
    guest.lastWorld = StoryId{0xabc0000000000001ULL};
    guest.receivedThrough = 43;
    guest.bag[StackKey{kGold}] = 101;
    auto& sheet = guest.sheet.emplace();
    sheet.name = "../Orin";
    sheet.level = 24;
    sheet.base.assign(70000, '\0');
    sheet.base.back() = 'x';
    sheet.personal.effects.push_back({0x307, 2, 7.25f, 30.f});
    sheet.personal.cooldowns.emplace(0x401, 0.75f);
    return guest;
}

void Write(const fs::path& aFile, const std::string& aBytes)
{
    std::ofstream file(aFile, std::ios::binary);
    file.write(aBytes.data(), static_cast<std::streamsize>(aBytes.size()));
    file.close();
    REQUIRE(file);
}
} // namespace

TEST_CASE("Local characters survive reopening and only the matching account and character are replaced",
          "[join][records]")
{
    const Folder folder;
    CHECK(folder.files.Load(kAccount).empty());
    CHECK_FALSE(fs::exists(folder.directory));
    auto guest = Guest();
    auto second = guest;
    second.id = CharacterId{0x8000000000000002ULL};
    auto other = guest;
    other.account += 1;
    REQUIRE(folder.files.Store(second));
    REQUIRE(folder.files.Store(guest));
    REQUIRE(fs::is_regular_file(folder.record));
    REQUIRE(folder.files.Store(other));

    guest.sheet->name = "Returning";
    guest.bag[StackKey{kGold}] = 4;
    ++guest.receivedThrough;
    REQUIRE(folder.files.Store(guest));
    const LocalCharacters reopened(folder.directory);
    const std::vector<Character> expected{guest, second};
    CHECK(reopened.Load(kAccount) == expected);
    CHECK(reopened.Load(other.account) == std::vector<Character>{other});
    CHECK(reopened.Load(0).empty());
    CHECK(reopened.Load(1).empty());
}

TEST_CASE("An incomplete or lossy guest capture leaves the last playable snapshot intact", "[join][records]")
{
    const Folder folder;
    const auto guest = Guest();
    REQUIRE(folder.files.Store(guest));
    auto next = guest;
    SECTION("An invalid stack")
    {
        next.bag[StackKey{kGold}] = -1;
    }
    SECTION("A character without an account or sheet is valid only for local play")
    {
        next.account = 0;
        next.sheet.reset();
        REQUIRE(ValidCharacter(next));
    }
    SECTION("The string would wrap its Wire length")
    {
        next.sheet->tints.push_back({std::string(65536, 'a')});
        REQUIRE(ValidCharacter(next));
    }
    SECTION("The list exceeds its Wire reader limit")
    {
        next.sheet->spells.resize(65536, 55);
        REQUIRE(ValidCharacter(next));
    }
    SECTION("Individually valid stacks exceed the record limit together")
    {
        for (uint64_t id = 1; id <= 129; ++id)
        {
            StackKey stack{ItemId{id}};
            stack.name.assign(65535, 'x');
            next.bag[stack] = 1;
        }
        REQUIRE(ValidCharacter(next));
    }
    CHECK_FALSE(folder.files.Store(next));
    CHECK(folder.files.Load(kAccount) == std::vector<Character>{guest});
}

TEST_CASE("A damaged, misplaced or incompatible guest record cannot hide another character", "[join][records]")
{
    const Folder folder;
    auto guest = Guest();
    auto other = guest;
    other.id = CharacterId{31};
    REQUIRE(folder.files.Store(other));
    REQUIRE(folder.files.Store(guest));
    fs::copy_file(folder.record, folder.directory / "fedcba9876543210-8000000000000001.tmp");
    fs::copy_file(folder.record, folder.directory / "unrelated.rec");

    auto version = LocalCharacters::kVersion;
    std::string suffix;
    bool corrupt = false;
    SECTION("A character belonging to a different account")
    {
        ++guest.account;
    }
    SECTION("A different character of the same account")
    {
        guest.id = CharacterId{22};
    }
    SECTION("A previous world format")
    {
        --version;
    }
    SECTION("Extra Wire data")
    {
        suffix = "trailing";
    }
    SECTION("A decodable but invalid character")
    {
        guest.sheet->level = 0;
    }
    SECTION("Corrupted bytes with an intact character")
    {
        corrupt = true;
    }
    SECTION("Truncated and oversized files")
    {
        fs::resize_file(folder.record, GENERATE(3U, 9U * 1024 * 1024));
        CHECK(folder.files.Load(kAccount) == std::vector<Character>{other});
        return;
    }
    const auto payload = Wire::ToBytes(version) + Wire::ToBytes(guest) + suffix;
    auto digest = SaveTransfer::Digest(payload);
    if (corrupt)
        digest.back() ^= 1;
    Write(folder.record, payload + digest);
    CHECK(folder.files.Load(kAccount) == std::vector<Character>{other});
}

TEST_CASE("A failed atomic rename preserves the destination and removes only the staged file", "[join][records]")
{
    const Folder folder;
    REQUIRE(fs::create_directories(folder.record));
    Write(folder.record / "existing", "keep");
    CHECK_FALSE(folder.files.Store(Guest()));
    CHECK(fs::is_regular_file(folder.record / "existing"));
    for (const auto& entry : fs::directory_iterator(folder.directory))
        CHECK(entry.path() == folder.record);
}

TEST_CASE("Loading many small guest records bounds the picker without deleting any files", "[join][records]")
{
    const Folder folder;
    REQUIRE(fs::create_directory(folder.directory));
    auto guest = Guest();
    guest.sheet->base = "base";
    for (uint64_t id = 1; id <= 257; ++id)
    {
        guest.id = CharacterId{id};
        const auto payload = Wire::ToBytes(LocalCharacters::kVersion) + Wire::ToBytes(guest);
        Write(folder.directory / std::format("{:016x}-{:016x}.rec", kAccount, id),
              payload + SaveTransfer::Digest(payload));
    }
    CHECK(folder.files.Load(kAccount).size() == 256);
    CHECK(std::ranges::distance(fs::directory_iterator(folder.directory)) == 257);
}
