#include <algorithm>
#include <fake/FakeJustice.h>
#include <fake/RewardGames.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
struct SentenceGames
{
    FakeJustice home, away;
    SaveGames games{nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &home, &away};
    static constexpr uint64_t account = 202;

    SentenceGames()
    {
        games.brought.account = account;
        auto& sheet = games.brought.sheet.emplace(Trained());
        sheet.skills[4] = {57, 12, 50, 1};
        sheet.skills[6] = {43, 8, 80};
        sheet.skills[11] = {70, 2, 30};
        home.Write({{{holdFaction, 70, 41, 9, 20, true}}, 2});
        games.Arrive();
        REQUIRE(games.reader.sheet);
        REQUIRE(games.reader.sheet->skills == sheet.skills);
        REQUIRE(away.state == home.state);
    }
    void Serve()
    {
        home.Write({});
        home.Serve(111, 2);
        CHECK_FALSE(games.host.SavingRecords());
    }
};
} // namespace

TEST_CASE_METHOD(SentenceGames, "A sentence stays on the saved guest even if the reply never arrives",
                 "[crime][save][req:features/crime:R2][req:general/once:R4]")
{
    REQUIRE(games.host.SavingRecords());
    Serve();
    games.host.Leave(ben);
    games.Frame(5);
    const auto records = ReadRecords(games.SaveNow());
    REQUIRE(records);
    const auto guest = std::ranges::find(records->characters, guestId, &Character::id);
    REQUIRE(guest != records->characters.end());
    REQUIRE(guest->sheet);
    const auto& skills = guest->sheet->skills;
    CHECK(skills[4] == Skill{57, 12, 50, 1});
    CHECK(skills[6] == Skill{43, 0, 80});
    CHECK(skills[11] == Skill{70, 0, 30});
    CHECK(games.host.SavedCharacters(account) == std::vector<Character>{*guest});
    CHECK(away.costs.empty());
}

TEST_CASE_METHOD(SentenceGames, "A guest applies jail loss once when skills return and reports its actual practice",
                 "[crime][records][req:features/crime:R2][req:features/session:R2]")
{
    auto& actual = *games.reader.sheet;
    // The guest practiced Speech since its last report. Its two smallest positive values have changed.
    actual.skills[11].experience = 19;
    away.skillsReady = false;
    away.onLoss = [&] {
        actual.skills[6].experience = 0;
        actual.skills[4].experience = 0;
    };
    Serve();
    games.Frame(30);
    CHECK(away.state == PartyCrime{});
    CHECK(away.costs.empty());
    away.skillsReady = true;
    games.Frame(5);
    CHECK(away.costs == std::vector<int32_t>{111});
    games.guest.ReportCharacter(guestId, second, actual);
    games.Frame(5);
    const auto saved = games.host.PlayingCharacter(ben);
    REQUIRE(saved);
    REQUIRE(saved->sheet);
    CHECK(saved->sheet->skills[4] == Skill{57, 0, 50, 1});
    CHECK(saved->sheet->skills[11] == Skill{70, 19, 30});
    CHECK(home.costs == std::vector<int32_t>{111});
    CHECK(away.costs == home.costs);
}

TEST_CASE_METHOD(SentenceGames,
                 "A rewind restores the saved hold and skills without replaying the intervening sentence",
                 "[crime][load][req:general/arriving-later:R1][req:general/once:R4]")
{
    const auto before = games.SaveNow();
    const auto saved = home.state;
    const auto old = home.input;
    away.skillsReady = false;
    Serve();
    games.Frame(5);
    REQUIRE(away.state == PartyCrime{});
    REQUIRE(games.host.Load(rewindWorld, before));
    // The native player's bounty map and warning counter are in the ESS, independent of the character records.
    home.state = saved;
    games.Frame(30);
    REQUIRE(games.guest.Entry().phase == EntryPhase::Ready);
    REQUIRE(home.input != old);
    old->Report({holdFaction, 900});
    old->Served({900, 9});
    away.skillsReady = true;
    games.Frame(20);
    CHECK(away.state == saved);
    CHECK(away.lines.empty());
    CHECK(away.costs.empty());
    REQUIRE(games.reader.sheet);
    CHECK(games.reader.sheet->skills == games.brought.sheet->skills);
    const auto restored = games.host.PlayingCharacter(ben);
    REQUIRE(restored);
    REQUIRE(restored->sheet);
    CHECK(restored->sheet->skills == games.brought.sheet->skills);
}
