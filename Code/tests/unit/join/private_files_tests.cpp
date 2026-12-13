#ifdef _WIN32
#include <adapters/Saves/PrivateFiles.h>
#include <catch2/catch.hpp>
#include <fstream>
#include <random>

namespace
{
namespace fs = std::filesystem;
using Coop::Native::PrivateFiles;
using Coop::Native::PrivateUse;
constexpr uint64_t kToken = 0x0123456789abcdef;

struct SaveDirectory
{
    const fs::path directory = fs::temp_directory_path() / ("coop-saves-" + std::to_string(std::random_device{}()));
    const fs::path game = directory / "SkyrimCoop0123456789abcdef.ess";
    const fs::path coSave = directory / "SkyrimCoop0123456789abcdef.skse";
    const fs::path receipt = directory / "SkyrimCoop0123456789abcdef.slot";
    const fs::path staging = directory / "SkyrimCoop0123456789abcdef.ess.tmp";

    SaveDirectory() { REQUIRE(fs::create_directory(directory)); }
    ~SaveDirectory() { fs::remove_all(directory); }
    NO_COPY_MOVE(SaveDirectory);
};

void Write(const fs::path& aPath, std::string_view aContents)
{
    std::ofstream out(aPath, std::ios::binary);
    out << aContents;
    out.close();
    REQUIRE(out.good());
}
} // namespace

TEST_CASE("A guest load is invisible to Continue until its recovery record exists", "[session][private-files]")
{
    const SaveDirectory files;
    PrivateFiles transfer;
    Write(files.receipt, "other owner");
    CHECK_FALSE(transfer.Reserve(files.directory, kToken, PrivateUse::Load));
    CHECK_FALSE(transfer.StageLoad("world", "mods"));
    CHECK_FALSE(fs::exists(files.game));
    REQUIRE(transfer.Clear());
    CHECK(fs::exists(files.receipt));
    CHECK_FALSE(fs::exists(files.staging));
    CHECK_FALSE(fs::exists(files.coSave));
}

TEST_CASE("A transfer holds an exclusive reservation before either writer runs", "[session][private-files]")
{
    const SaveDirectory files;
    PrivateFiles transfer;
    REQUIRE(transfer.Reserve(files.directory, kToken, PrivateUse::Load));
    CHECK(fs::exists(files.receipt));
    PrivateFiles contender;
    CHECK_FALSE(contender.Reserve(files.directory, kToken, PrivateUse::Load));
    CHECK_FALSE(PrivateFiles::Recover(files.directory));
    CHECK(transfer.Clear());
    CHECK(fs::is_empty(files.directory));
}

TEST_CASE("Failed private captures clean only their reserved files", "[session][private-files]")
{
    const SaveDirectory files;
    const auto capture = files.directory / "SkyrimCoop";
    const auto partial = capture / files.staging.filename();
    const auto sidecar = capture / files.coSave.filename();
    const auto marker = capture / files.receipt.filename();
    const auto other = capture / "SkyrimCoop1234567890abcdef.ess";
    {
        PrivateFiles transfer;
        REQUIRE(transfer.Reserve(files.directory, kToken, PrivateUse::Capture));
        Write(partial, "half a save");
        Write(sidecar, "");
        Write(other, "another save");
        CHECK_FALSE(PrivateFiles::Recover(files.directory));
        CHECK(fs::exists(partial));
        SECTION("An inline failure returns to the live owner") { CHECK(transfer.Clear()); }
        SECTION("An interruption leaves the receipt for startup") {}
    }
    static_cast<void>(PrivateFiles::Recover(files.directory));
    CHECK_FALSE(fs::exists(partial));
    CHECK_FALSE(fs::exists(sidecar));
    CHECK_FALSE(fs::exists(marker));
    CHECK(fs::exists(other));
}

TEST_CASE("A second link in an unfinished capture is left alone without blocking the next transfer",
          "[session][private-files]")
{
    const SaveDirectory files;
    PrivateFiles transfer;
    REQUIRE(transfer.Reserve(files.directory, kToken, PrivateUse::Capture));
    const auto linked = files.directory / "SkyrimCoop" / files.game.filename();
    Write(files.game, "solo");
    fs::create_hard_link(files.game, linked);
    CHECK(transfer.Clear());
    CHECK(fs::exists(linked));
    CHECK(fs::exists(files.game));
    CHECK_FALSE(transfer.Active());
}

TEST_CASE("An interrupted reservation in the player folder never owns a later save", "[session][private-files]")
{
    const SaveDirectory files;
    {
        PrivateFiles transfer;
        REQUIRE(transfer.Reserve(files.directory, kToken, PrivateUse::Load));
    }
    Write(files.game, "player save");
    static_cast<void>(PrivateFiles::Recover(files.directory));
    CHECK(fs::exists(files.game));
    CHECK_FALSE(fs::exists(files.receipt));
}

TEST_CASE("A returned native capture can be recovered before Continue", "[session][private-files]")
{
    const SaveDirectory files;
    {
        PrivateFiles transfer;
        REQUIRE(transfer.Reserve(files.directory, kToken, PrivateUse::Capture));
        const auto capture = files.directory / "SkyrimCoop";
        CHECK(std::string_view(transfer.Name()) == "SkyrimCoop\\SkyrimCoop0123456789abcdef");
        Write(capture / files.game.filename(), "host");
        Write(capture / files.coSave.filename(), "mods");
        std::string game;
        std::string coSave;
        REQUIRE(transfer.ReadCapture(game, coSave));
        CHECK(game == "host");
        CHECK(coSave == "mods");
        CHECK_FALSE(transfer.ReadCapture(game, coSave));
        CHECK_FALSE(PrivateFiles::Recover(files.directory));
        CHECK_FALSE(fs::exists(files.game));
        CHECK(fs::exists(capture / files.game.filename()));
    } // The process ended before Scratch could clear the capture.
    CHECK(PrivateFiles::Recover(files.directory));
    CHECK(fs::is_empty(files.directory / "SkyrimCoop"));
}

TEST_CASE("Only the private pair identified by an unlocked receipt is removed", "[session][private-files]")
{
    const SaveDirectory files;
    {
        PrivateFiles transfer;
        REQUIRE(transfer.Reserve(files.directory, kToken, PrivateUse::Load));
        REQUIRE(transfer.StageLoad("world", "mods"));
        CHECK_FALSE(PrivateFiles::Recover(files.directory));
        CHECK(fs::exists(files.game));
        CHECK(fs::exists(files.coSave));
    }

    SECTION("Interrupted after the load became visible")
    {
        CHECK(PrivateFiles::Recover(files.directory));
        CHECK(fs::is_empty(files.directory));
    }
    SECTION("Interrupted between recording and publishing the world")
    {
        fs::rename(files.game, files.staging);
        CHECK(PrivateFiles::Recover(files.directory));
        CHECK(fs::is_empty(files.directory));
    }
    SECTION("A second link was added during the interruption")
    {
        fs::create_hard_link(files.game, files.directory / "other.ess");
        CHECK_FALSE(PrivateFiles::Recover(files.directory));
        CHECK(fs::exists(files.game));
        CHECK(fs::exists(files.coSave));
    }
    SECTION("A player replaced the save with one of the same length")
    {
        fs::rename(files.game, files.directory / "original");
        Write(files.game, "other");
        CHECK_FALSE(PrivateFiles::Recover(files.directory));
        CHECK(fs::exists(files.game));
        CHECK(fs::exists(files.coSave));
    }
}

TEST_CASE("A transfer only cleans files it still owns", "[session][private-files]")
{
    const SaveDirectory files;
    PrivateFiles transfer;
    REQUIRE(transfer.Reserve(files.directory, kToken, PrivateUse::Load));

    SECTION("A player save appeared before the download was published")
    {
        Write(files.game, "solo");
        CHECK_FALSE(transfer.StageLoad("world", "mods"));
        CHECK(transfer.Clear());
        CHECK(fs::file_size(files.game) == 4);
        CHECK_FALSE(fs::exists(files.staging));
    }
    SECTION("A file was overwritten in place during a load")
    {
        REQUIRE(transfer.StageLoad("world", "mods"));
        Write(files.game, "new game");
        CHECK(transfer.Clear());
        CHECK(fs::exists(files.game));
        CHECK_FALSE(fs::exists(files.coSave));
    }
    SECTION("Skyrim completed its write and a new temporary file appeared")
    {
        REQUIRE(transfer.Clear());
        REQUIRE(transfer.Reserve(files.directory, kToken, PrivateUse::Capture));
        const auto capture = files.directory / "SkyrimCoop";
        Write(capture / files.game.filename(), "host");
        Write(capture / files.coSave.filename(), "mods");
        Write(capture / files.staging.filename(), "other");
        std::string game;
        std::string coSave;
        REQUIRE(transfer.ReadCapture(game, coSave));
        CHECK(transfer.Clear());
        CHECK(fs::exists(capture / files.staging.filename()));
    }
}

TEST_CASE("A private capture cannot reuse a player's save stem", "[session][private-files]")
{
    const SaveDirectory files;
    PrivateFiles transfer;
    Write(files.game, "solo");
    CHECK_FALSE(transfer.Reserve(files.directory, kToken, PrivateUse::Load));
    CHECK_FALSE(PrivateFiles::Recover(files.directory));
    CHECK(transfer.Clear());
    CHECK(fs::exists(files.game));
}
#endif
