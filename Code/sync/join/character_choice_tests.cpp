#include <join/CharacterChoice.h>
#include <Structs/PlayerRecord.h>
#include <catch2/catch.hpp>

#include <format>

namespace
{
PlayerRecord Mine(uint64_t aId, const std::string& acName, uint16_t aLevel, const std::string& acWorld = {})
{
    PlayerRecord record;
    record.CharacterId = aId;
    record.Name = acName;
    record.Level = aLevel;
    record.LastWorld = acWorld;
    return record;
}
} // namespace

TEST_CASE("The picker lists each of the player's characters once, then the game's own and a new one", "[join]")
{
    using enum CharacterOption::Kind;
    const std::vector<CharacterSummary> cKept{{1, "Lydia", 12}, {2, "Mjoll", 3}};
    // This machine keeps Mjoll (played since) and Aela, the newest first.
    const std::vector<PlayerRecord> cMine{Mine(2, "Mjoll", 9), Mine(3, "Aela", 6)};
    const PlayerRecord cBrought = Mine(4, "Serana", 40);

    // In a game: its own character after the player's, no new one.
    const auto cInGame = CharacterChoice::Options(cKept, cMine, &cBrought, false);
    REQUIRE(cInGame.size() == 4);
    CHECK(cInGame[0] == CharacterOption{.Type = kKept, .Id = 2, .Name = "Mjoll", .Level = 9});
    CHECK(cInGame[1] == CharacterOption{.Type = kMine, .Id = 3, .Name = "Aela", .Level = 6});
    CHECK(cInGame[2] == CharacterOption{.Type = kKept, .Id = 1, .Name = "Lydia", .Level = 12});
    CHECK(cInGame[3] == CharacterOption{.Type = kBring, .Id = 4, .Name = "Serana", .Level = 40});

    // The game still plays a character of the list: one row for it.
    const auto cStill = CharacterChoice::Options(cKept, cMine, &cMine[1], false);
    REQUIRE(cStill.size() == 3);
    CHECK(cStill[1].Id == 3);

    // At the main menu: no game's own, a new one last.
    const auto cAtMenu = CharacterChoice::Options(cKept, cMine, nullptr, true);
    REQUIRE(cAtMenu.size() == 4);
    CHECK(cAtMenu[3] == CharacterOption{.Type = kNew});
    CHECK(CharacterChoice::Options({}, {}, nullptr, true) == std::vector{CharacterOption{.Type = kNew}});

    // A player keeping the most characters picks one of them: no new one, brought or made.
    std::vector<CharacterSummary> full;
    full.reserve(CharacterSummary::kMaxCharacters);
for (uint64_t i = 0; i < CharacterSummary::kMaxCharacters; ++i)
        full.push_back({i + 10, "Lydia", 1});
    // This machine's own characters too: only those the host keeps (it refuses another new one).
    const auto cFull = CharacterChoice::Options(full, {Mine(10, "Lydia", 2), Mine(99, "Aela", 5)}, &cBrought, true);
    CHECK(cFull.size() == full.size());
    CHECK(std::ranges::all_of(cFull, [](const CharacterOption& acOption) { return acOption.Type == kKept; }));
}

TEST_CASE("The host's copy joins when this machine last played it in that world, else this machine's", "[join]")
{
    const PlayerRecord cKept = Mine(1, "Lydia", 12, "A");
    const PlayerRecord cHere = Mine(1, "Lydia", 15, "A");
    const PlayerRecord cElsewhere = Mine(1, "Lydia", 20, "B");
    // One timeline: the host's load rolled it back, and the host's copy is that.
    CHECK(CharacterChoice::Applies(&cKept, &cHere, "A") == &cKept);
    // Played with another host since: its progress there.
    CHECK(CharacterChoice::Applies(&cKept, &cElsewhere, "A") == &cElsewhere);
    // Only one of them.
    CHECK(CharacterChoice::Applies(&cKept, nullptr, "A") == &cKept);
    CHECK(CharacterChoice::Applies(nullptr, &cElsewhere, "A") == &cElsewhere);
    CHECK(CharacterChoice::Applies(nullptr, nullptr, "A") == nullptr);
}
