#include <Diagnostics/ReportFiles.h>
#include <fake/ActorGames.h>
#include <fake/CharacterDirectory.h>
#include <fake/SaveGames.h>
#include <fstream>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(Party, "A guest's /bug: every game writes its part under one id", "[bug_report][infrastructure]")
{
    guest.Actors().Report(Dressed(second));
    REQUIRE(guest.Tools().Submit("/bug the bandit froze").action == ChatAction::Ignore);
    Settle();
    const auto here = host.Tools().DrainReports();
    const auto there = guest.Tools().DrainReports();
    REQUIRE(here.size() == 1);
    REQUIRE(there.size() == 1);
    REQUIRE(here.front().part);
    CHECK(here.front().part == there.front().part);
    CHECK(here.front().part->number != ActionId{});
    CHECK(here.front().part->text == "the bandit froze");
    CHECK(here.front().part->by == "Ria");
    CHECK(here.front().host);
    CHECK_FALSE(there.front().host);
    CHECK(host.Tools().DrainReports().empty());

    CHECK(host.Tools().Submit("/bug another report").action == ChatAction::Ignore);
    Settle();
    CHECK(host.Tools().DrainReports().empty());
    CHECK(guest.Tools().DrainReports().empty());
    CHECK(guest.Tools().DrainChat().empty());
}

TEST_CASE_METHOD(Party, "/export: this game's files, named after its player, and a line saying where",
                 "[bug_report][infrastructure]")
{
    guest.Actors().Report(Dressed(second));
    Settle();
    CHECK(guest.Tools().Submit("/export").action == ChatAction::Ignore);
    Settle();
    const auto work = guest.Tools().DrainReports();
    REQUIRE(work.size() == 1);
    CHECK_FALSE(work.front().part);
    CHECK(work.front().player == "Ria");
    CHECK(host.Tools().DrainReports().empty());
    CHECK(guest.Tools().DrainReports().empty());
}

TEST_CASE_METHOD(SaveGames, "A diagnostic snapshot keeps only the host's matching party save",
                 "[bug_report][infrastructure]")
{
    const auto files = SaveNow();
    const CharacterDirectory folder;
    const auto root = folder.root / "reports";
    const auto saves = folder.root / "saves";
    REQUIRE(std::filesystem::create_directory(saves));
    std::ofstream(saves / "slot.ess", std::ios::binary) << files.game;
    std::ofstream(saves / "slot.skse", std::ios::binary) << files.coSave;

    const ReportNotice problem{ActionId{7}, "Ada", "The door stopped", 500};
    const bool hosting = GENERATE(false, true);
    const bool sameWorld = GENERATE(false, true);
    const ReportJob job{sameWorld ? host.World() : nextWorld, "../Ada", hosting, problem};
    const Diagnostics::ReportFiles output{job, root, saves, "dev", "{}", 42};
    const auto path = Diagnostics::WritePart(output);
    REQUIRE(path.parent_path().parent_path() == root);
    CHECK(std::filesystem::exists(path / "note.txt"));
    CHECK(std::filesystem::exists(path / "messages.txt"));
    CHECK(std::filesystem::exists(path / "snapshot.json"));
    CHECK(std::filesystem::exists(path / "log.txt"));
    CHECK(std::filesystem::exists(path / "save.txt") == (hosting && sameWorld));
    CHECK(std::filesystem::exists(root / "saves") == (hosting && sameWorld));
    CHECK(Diagnostics::WritePart(output).empty());
}
