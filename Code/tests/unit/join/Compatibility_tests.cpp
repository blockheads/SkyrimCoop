#include <catch2/catch.hpp>
#include <core/Versions.h>
#include <join/rules/Compatibility.h>

using namespace Coop;

namespace
{
constexpr std::string_view kBuild = "v1.0.0-3-gcafe";
constexpr GameVersions kVersions{Versions::Pack(1, 7, 104), Versions::Pack(2, 3, 1)};
using Kind = GameMismatch::Kind;

Mods Plugins()
{
    return {{{"Skyrim.esm", 0}, {"Update.esm", 1}, {"A.esp", 2}, {"B.esp", 3}, {"Fish.esm", 0, true}}};
}

std::optional<GameMismatch> Compare(const Mods& aHost, const Mods& aGuest)
{
    return CompareGames({kBuild, kVersions, aHost}, {kBuild, kVersions, aGuest});
}
} // namespace

TEST_CASE("Compare the SkyrimCoop build before Skyrim and SKSE, then the plugins", "[join][req:features/session:R6]")
{
    const auto mods = Plugins();
    const GameInstall host{kBuild, kVersions, mods};
    CHECK_FALSE(CompareGames(host, host));
    const auto build = CompareGames(host, {"v1.0.0-0-gdeadbeef", {}, {}});
    REQUIRE(build);
    CHECK(build->kind == Kind::WrongBuild);
    CHECK(build->message.contains(kBuild));
    CHECK(build->message.contains("v1.0.0-0-gdeadbeef"));

    auto versions = kVersions;
    SECTION("Skyrim's packed sub-version matters")
    {
        versions.Runtime |= 2;
    }
    SECTION("SKSE differs independently")
    {
        versions.Skse = Versions::Pack(2, 3, 0);
    }
    const auto game = CompareGames(host, {kBuild, versions, {}});
    REQUIRE(game);
    CHECK(game->kind == Kind::WrongGame);
    CHECK(game->message.contains("Skyrim 1.7.104 with SKSE 2.3.1"));
    CHECK(game->message.contains("Skyrim " + Versions::Format(versions.Runtime) + " with SKSE " +
                                 Versions::Format(versions.Skse)));
}

TEST_CASE("Plugin names ignore case and full and light slots are independent", "[join][req:features/session:R6]")
{
    const auto host = Plugins();
    auto guest = host;
    guest.ModList.front().Filename = "skyrim.esm";
    guest.ModList.back().Filename = "FISH.ESM";
    CHECK_FALSE(Compare(host, guest));
    guest.ModList.push_back({"SkyUI_SE.esp", 4});
    const auto extra = Compare(host, guest);
    REQUIRE(extra);
    CHECK(extra->kind == Kind::ModsDiffer);
    CHECK(extra->details == std::vector<std::string>{"Only the guest loads SkyUI_SE.esp."});
    CHECK(DescribeMismatch(*extra) == extra->message + "\nOnly the guest loads SkyUI_SE.esp.");
}

TEST_CASE("Missing and extra plugins leave the first shared order difference visible",
          "[join][req:features/session:R6]")
{
    const Mods host{
        {{"Skyrim.esm", 0}, {"Update.esm", 1}, {"USSEP.esp", 2}, {"A.esp", 3}, {"B.esp", 4}, {"Fish.esm", 0, true}}};
    const auto missing = Compare(host, Plugins());
    REQUIRE(missing);
    CHECK(missing->details == std::vector<std::string>{"The guest is missing USSEP.esp."});

    const Mods guest{
        {{"Skyrim.esm", 0}, {"Update.esm", 1}, {"B.esp", 2}, {"A.esp", 3}, {"SkyUI_SE.esp", 4}, {"Fish.esm", 5}}};
    const auto mismatch = Compare(host, guest);
    REQUIRE(mismatch);
    CHECK(mismatch->message.contains("4 differences"));
    CHECK(mismatch->details ==
          std::vector<std::string>{"The guest is missing USSEP.esp.",
                                   "The host loads Fish.esm as a light plugin and the guest as a full plugin.",
                                   "Only the guest loads SkyUI_SE.esp.",
                                   "The host loads A.esp after Update.esm. The guest loads B.esp there."});
}

TEST_CASE("Light plugins have their own order and their IDs select the same forms", "[join][req:features/session:R6]")
{
    const Mods host{{{"Skyrim.esm", 0}, {"Fish.esm", 0, true}, {"Survival.esp", 1, true}}};
    const Mods swapped{{{"Skyrim.esm", 0}, {"Survival.esp", 0, true}, {"Fish.esm", 1, true}}};
    const auto order = Compare(host, swapped);
    REQUIRE(order);
    CHECK(order->details ==
          std::vector<std::string>{"The host loads Fish.esm after Skyrim.esm. The guest loads Survival.esp there."});

    auto guest = host;
    guest.ModList.back().Id = 2;
    const auto slot = Compare(host, guest);
    REQUIRE(slot);
    CHECK(slot->details ==
          std::vector<std::string>{"The host loads Survival.esp in slot 1. The guest loads it in slot 2."});
}

TEST_CASE("A duplicate in either game makes the load order ambiguous", "[join][req:features/session:R6]")
{
    const auto valid = Plugins();
    auto repeated = valid;
    repeated.ModList.push_back({"a.ESP", 1, true});
    const auto host = Compare(repeated, valid);
    const auto guest = Compare(valid, repeated);
    REQUIRE(host);
    REQUIRE(guest);
    CHECK(host->message.contains("host lists a.ESP more than once"));
    CHECK(guest->message.contains("guest lists a.ESP more than once"));
    CHECK(Compare(repeated, repeated));
}

TEST_CASE("Matching unknown builds or versions cannot establish compatibility", "[join][req:features/session:R6]")
{
    const auto plugins = Plugins();
    for (const auto* build : {"", "unknown", "build\nsecond line"})
    {
        const GameInstall game{build, kVersions, plugins};
        const auto mismatch = CompareGames(game, game);
        REQUIRE(mismatch);
        CHECK(mismatch->kind == Kind::WrongBuild);
    }
    for (const auto versions : {GameVersions{0, kVersions.Skse}, GameVersions{kVersions.Runtime, 0}})
    {
        const GameInstall game{kBuild, versions, plugins};
        const auto mismatch = CompareGames(game, game);
        REQUIRE(mismatch);
        CHECK(mismatch->kind == Kind::WrongGame);
    }
}

TEST_CASE("Refuse malformed plugin lists before comparing names or displaying them", "[join][req:features/session:R6]")
{
    CHECK(Compare({}, {}));
    Mods tooMany;
    tooMany.ModList.resize(4097);
    const auto oversized = Compare(tooMany, tooMany);
    REQUIRE(oversized);
    CHECK(oversized->message.contains("4096"));

    const Mods malformed{{{"", 4},
                          {"Fish.esm" + std::string(1, '\0'), 1, true},
                          {"../Fish.esm", 4},
                          {"Fish.esm\nextra X.esp", 4},
                          {"DuplicateFull.esp", 2},
                          {"DuplicateLight.esl", 0, true},
                          {"Reserved.esp", 0xfe},
                          {"Overflow.esl", 0x1000, true}}};
    for (const auto& entry : malformed.ModList)
    {
        CAPTURE(entry.Filename);
        auto plugins = Plugins();
        plugins.ModList.push_back(entry);
        const auto mismatch = Compare(plugins, plugins);
        REQUIRE(mismatch);
        CHECK(mismatch->kind == Kind::ModsDiffer);
        CHECK_FALSE(mismatch->message.empty());
        CHECK_FALSE(DescribeMismatch(*mismatch).contains("extra X.esp"));
    }
}
