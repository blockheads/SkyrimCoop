#ifdef _WIN32
#include <adapters/Saves/PrivateFiles.h>
#include <catch2/catch.hpp>
#include <fstream>
#include <random>

namespace
{
namespace fs = std::filesystem;
using Coop::Native::PrivateFiles;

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
    REQUIRE(transfer.Reserve(files.game));
    Write(files.receipt, "other owner");
    CHECK_FALSE(transfer.StageLoad("world", "mods"));
    CHECK_FALSE(fs::exists(files.game));
    REQUIRE(transfer.Clear());
    CHECK(fs::exists(files.receipt));
    CHECK_FALSE(fs::exists(files.staging));
    CHECK_FALSE(fs::exists(files.coSave));
}

TEST_CASE("A returned native capture can be recovered before Continue", "[session][private-files]")
{
    const SaveDirectory files;
    {
        PrivateFiles transfer;
        REQUIRE(transfer.Reserve(files.game));
        Write(files.game, "host");
        Write(files.coSave, "mods");
        std::string game;
        std::string coSave;
        REQUIRE(transfer.ReadCapture(game, coSave));
        CHECK(game == "host");
        CHECK(coSave == "mods");
        CHECK_FALSE(PrivateFiles::Recover(files.directory));
        CHECK(fs::exists(files.game));
    } // The process ended before Scratch could clear the capture.
    CHECK(PrivateFiles::Recover(files.directory));
    CHECK(fs::is_empty(files.directory));
}

TEST_CASE("Only the private pair identified by an unlocked receipt is removed", "[session][private-files]")
{
    const SaveDirectory files;
    {
        PrivateFiles transfer;
        REQUIRE(transfer.Reserve(files.game));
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
    SECTION("A player replaced the save with one of the same length")
    {
        fs::rename(files.game, files.directory / "original");
        Write(files.game, "other");
        CHECK_FALSE(PrivateFiles::Recover(files.directory));
        CHECK(fs::exists(files.game));
        CHECK(fs::exists(files.coSave));
    }
}

TEST_CASE("A private capture cannot reuse a player's save stem", "[session][private-files]")
{
    const SaveDirectory files;
    PrivateFiles transfer;
    Write(files.game, "solo");
    CHECK_FALSE(transfer.Reserve(files.game));
    CHECK_FALSE(PrivateFiles::Recover(files.directory));
    CHECK(transfer.Clear());
    CHECK(fs::exists(files.game));
}
#endif
