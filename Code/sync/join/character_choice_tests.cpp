#include <join/CharacterChoice.h>
#include <Structs/PlayerRecord.h>
#include <catch2/catch.hpp>

#include <cstring>

namespace
{
// An .ess file's start as WriteSaveHeader (Save_Impl) writes it.
std::string Save(const std::string& acName, uint32_t aLevel, const std::string& acPlace, uint64_t aFileTime, uint32_t aVersion = 12)
{
    std::string block;
    const auto put = [&](auto aValue) { block.append(reinterpret_cast<const char*>(&aValue), sizeof(aValue)); };
    const auto text = [&](const std::string& acText) {
        put(static_cast<uint16_t>(acText.size()));
        block += acText;
    };
    put(aVersion);
    put(uint32_t{7});
    text(acName);
    put(aLevel);
    text(acPlace);
    text("4.12.201");
    text("NordRace");
    put(uint16_t{1});
    put(10.f);
    put(200.f);
    put(static_cast<uint32_t>(aFileTime));
    put(static_cast<uint32_t>(aFileTime >> 32));
    put(uint32_t{320});
    put(uint32_t{192});
    put(uint16_t{2});
    std::string file = "TESV_SAVEGAME";
    const auto cSize = static_cast<uint32_t>(block.size());
    file.append(reinterpret_cast<const char*>(&cSize), 4);
    return file + block + "screenshot and the rest";
}

std::string Name(uint32_t aId, int aNumber)
{
    return std::format("Save{}_{:08X}_1_4C79646961_Whiterun_000123_20261108211500_1_1", aNumber, aId);
}
} // namespace

TEST_CASE("A save's header gives its character's name, level and place", "[save][join]")
{
    const auto cHeader = CharacterChoice::ParseHeader(Save("Lydia", 12, "Whiterun", 0x01DB'0000'1234'5678));
    REQUIRE(cHeader);
    CHECK(cHeader->Name == "Lydia");
    CHECK(cHeader->Level == 12);
    CHECK(cHeader->Place == "Whiterun");
    CHECK(cHeader->FileTime == 0x01DB'0000'1234'5678);

    CHECK_FALSE(CharacterChoice::ParseHeader("not a save"));
    CHECK_FALSE(CharacterChoice::ParseHeader(Save("Lydia", 12, "Whiterun", 1).substr(0, 30)));
    CHECK_FALSE(CharacterChoice::ParseHeader(Save("Lydia", 12, "Whiterun", 1, 6)));
}

TEST_CASE("A player's characters in the host's save are its account and numbered keys", "[join]")
{
    CHECK(CharacterChoice::IsOf("steam:7", "steam:7"));
    CHECK(CharacterChoice::IsOf("steam:7", "steam:7/2"));
    CHECK_FALSE(CharacterChoice::IsOf("steam:7", "steam:70"));
    CHECK_FALSE(CharacterChoice::IsOf("", "steam:7"));

    CHECK(CharacterChoice::NextKey("steam:7", {}) == "steam:7");
    CHECK(CharacterChoice::NextKey("steam:7", {{"steam:7", "Lydia", 12}}) == "steam:7/2");
    CHECK(CharacterChoice::NextKey("steam:7", {{"steam:7", "Lydia", 12}, {"steam:7/2", "Mjoll", 3}}) == "steam:7/3");
    CHECK(CharacterChoice::NextKey("steam:7", {{"steam:7/2", "Mjoll", 3}}) == "steam:7");
}

TEST_CASE("The picker lists the host's characters, the game's own, each own character's newest save and a new one", "[join]")
{
    using enum CharacterOption::Kind;
    const std::vector<CharacterSummary> cKept{{"steam:7", "Lydia", 12}, {"steam:7/2", "Mjoll", 3}};
    PlayerRecord brought;
    brought.Name = "Serana";
    brought.Level = 40;

    // In a game: the host's characters and this one; no saves to load, no new character.
    const auto cInGame = CharacterChoice::Options(cKept, &brought, {{Name(0xA, 1), Save("Aela", 5, "Riften", 10)}}, false);
    REQUIRE(cInGame.size() == 3);
    CHECK(cInGame[0] == CharacterOption{.Type = kKept, .Key = "steam:7", .Name = "Lydia", .Level = 12});
    CHECK(cInGame[1].Key == "steam:7/2");
    CHECK(cInGame[2] == CharacterOption{.Type = kBring, .Name = "Serana", .Level = 40});

    // At the main menu: each character once, by its newest save, the newest character first; saves of no character
    // (a scratch save, a console save) and unreadable ones are left out.
    const std::vector<CharacterChoice::OwnSave> cSaves{
        {Name(0xA, 1), Save("Aela", 5, "Riften", 10)},     {Name(0xA, 2), Save("Aela", 6, "Falkreath", 30)},
        {Name(0xB, 3), Save("Brelyna", 9, "Winterhold", 20)}, {"SkyrimCoopJoin", Save("Host", 50, "Solitude", 99)},
        {Name(0xC, 4), "broken"}};
    const auto cAtMenu = CharacterChoice::Options(cKept, nullptr, cSaves, true);
    REQUIRE(cAtMenu.size() == 5);
    CHECK(cAtMenu[2] == CharacterOption{.Type = kOwnSave, .Key = Name(0xA, 2), .Name = "Aela", .Level = 6, .Place = "Falkreath"});
    CHECK(cAtMenu[3].Name == "Brelyna");
    CHECK(cAtMenu[4] == CharacterOption{.Type = kNew});
}
