#include <array>
#include <catch2/catch.hpp>
#include <join/rules/Compatibility.h>
#include <join/rules/JoinPanel.h>
#include <join/rules/Picker.h>
#include <limits>

using namespace Coop;

TEST_CASE("The picker preserves the offered records and gives creation its own last row",
          "[join][panel][req:features/session:R2]")
{
    const Catalogue offer{WorldId{12}, StoryId{2}, {{CharacterId{51}, "Lydia", 12}}};
    auto rows = Choices(offer, {}, nullptr, nullptr);
    rows.push_back({{CharacterId{52}, "Mjoll", 7}, CharacterSourceRow::Local});
    rows.push_back({{CharacterId{53}, "Aela", 6}, CharacterSourceRow::Current});
    rows.push_back({{CharacterId{54}, "Runa", 1}, CharacterSourceRow::Created});
    const auto panel =
        DescribeJoin({.stage = JoinStage::Choosing, .revision = 8, .inGame = true, .host = "Farkas", .rows = rows});
    REQUIRE(panel.visible);
    CHECK(panel.state == "choosing_character");
    REQUIRE(panel.choices.size() == 5);
    CHECK(panel.choices.at(0).name == "Lydia, level 12");
    CHECK(panel.choices.at(0).source == "Last seen in Farkas's world");
    CHECK(panel.choices.at(1).source == "Your character");
    CHECK(panel.choices.at(2).source == "The character you came with");
    CHECK(panel.choices.at(3).name == "Runa, level 1");
    CHECK(panel.choices.at(4).name == "New character");
    CHECK(panel.choices.at(4).source == "Make one in the character creator");

    for (size_t i = 0; i < rows.size(); ++i)
    {
        const auto pick = DecideJoinAction(panel, 8, i);
        CHECK(pick.action == JoinAction::Choose);
        CHECK(pick.character == rows.at(i));
    }
    const auto first = DecideJoinAction(panel, 8, 0);
    REQUIRE(first.character);
    const auto selected = Pick(*first.character, offer, {}, nullptr, nullptr);
    REQUIRE(selected);
    CHECK(selected->shown == offer.records.front());
    CHECK(DecideJoinAction(panel, 8, 4).action == JoinAction::Create);
    CHECK(DecideJoinAction(panel, 8, 5).action == JoinAction::Ignore);
    CHECK(DecideJoinAction(panel, 8, std::nullopt).action == JoinAction::Cancel);
}

TEST_CASE("Picker rows beyond the number keys work and a replacement invalidates even an identical label",
          "[join][panel][req:features/session:R2]")
{
    std::vector<PickRow> rows;
    for (uint64_t id = 1; id <= 10; ++id)
        rows.push_back({{CharacterId{id}, "Same name", 4}, CharacterSourceRow::Host});
    const auto old = DescribeJoin({.stage = JoinStage::Choosing, .revision = 21, .rows = rows});
    rows.back().shown.id = CharacterId{99};
    const auto next = DescribeJoin({.stage = JoinStage::Choosing, .revision = 22, .rows = rows});
    REQUIRE(next.choices.size() == 11);
    CHECK(next.choices.front().source == "Last seen in the host's world");
    const auto tenth = DecideJoinAction(old, 21, 9);
    REQUIRE(tenth.character);
    CHECK(tenth.character->shown.id == CharacterId{10});
    CHECK(DecideJoinAction(next, old.revision, 9).action == JoinAction::Ignore);
    CHECK(DecideJoinAction(next, old.revision, std::nullopt).action == JoinAction::Ignore);
    CHECK(DecideJoinAction(next, 22, 9).character == rows.back());
    CHECK(DecideJoinAction(next, 22, 10).action == JoinAction::Create);
    CHECK(DecideJoinAction(next, 22, std::numeric_limits<size_t>::max()).action == JoinAction::Ignore);
}

TEST_CASE("Creation is available on an empty offer and owns input through a lost connection",
          "[join][panel][req:features/session:R2][req:features/session:R6]")
{
    JoinFacts facts{.stage = JoinStage::Choosing, .revision = 1};
    const auto empty = DescribeJoin(facts);
    REQUIRE(empty.choices.size() == 1);
    CHECK(DecideJoinAction(empty, 1, 0).action == JoinAction::Create);
    facts.creating = true;
    const auto naming = DescribeJoin(facts);
    CHECK_FALSE(naming.visible);
    CHECK(naming.state == "creating_character");
    CHECK(naming.choices.empty());
    CHECK(DecideJoinAction(naming, 1, 0).action == JoinAction::Ignore);
    facts.stage = JoinStage::Refused;
    facts.revision = 2;
    facts.reason = "lost_connection";
    facts.message = "The connection to the host dropped while joining. Try again.";
    const auto lost = DescribeJoin(facts);
    CHECK_FALSE(lost.visible);
    CHECK(lost.reason == "lost_connection");
    CHECK(lost.message == facts.message);
    CHECK(DecideJoinAction(lost, 2, std::nullopt).action == JoinAction::Ignore);
    facts.creating = false;
    const auto refused = DescribeJoin(facts);
    CHECK(refused.visible);
    CHECK(refused.state == "refused");
    CHECK(refused.reason == "lost_connection");
    CHECK(refused.message == facts.message);
    facts.reason = "creation_failed";
    facts.message = {};
    CHECK(DescribeJoin(facts).message.contains("Character creation"));
}

TEST_CASE("Error details survive publication and Back dismisses only the current notice",
          "[join][panel][req:features/session:R5][req:features/session:R6]")
{
    const std::array details{std::string{"Missing A.esp"}, std::string{"Extra B.esp"}};
    JoinFacts facts{.stage = JoinStage::Refused,
                    .revision = 3,
                    .reason = "mods_differ",
                    .message = "Match the host's load order.",
                    .details = details};
    const auto error = DescribeJoin(facts);
    CHECK(error.visible);
    CHECK(error.reason == "mods_differ");
    CHECK(error.details == std::vector<std::string>{"Missing A.esp", "Extra B.esp"});
    CHECK(DecideJoinAction(error, 3, 0).action == JoinAction::Ignore);
    CHECK(DecideJoinAction(error, 3, std::nullopt).action == JoinAction::Dismiss);
    facts.dismissed = error.revision;
    const auto hidden = DescribeJoin(facts);
    CHECK_FALSE(hidden.visible);
    CHECK(DecideJoinAction(hidden, 3, std::nullopt).action == JoinAction::Ignore);
    ++facts.revision;
    CHECK(DescribeJoin(facts).visible);

    const auto ended = DescribeJoin({.stage = JoinStage::Ended, .revision = 5, .reason = "host_left"});
    CHECK(ended.visible);
    CHECK(ended.state == "ended");
    CHECK(ended.message == "The host ended the session.");
    CHECK(DecideJoinAction(ended, 3, std::nullopt).action == JoinAction::Ignore);
    CHECK(DecideJoinAction(ended, 5, std::nullopt).action == JoinAction::Dismiss);
}

TEST_CASE("The panel owns the mismatch sentence and each copied difference after the answer is gone",
          "[join][panel][req:features/session:R6]")
{
    const auto panel =
        DescribeJoin({.stage = JoinStage::Refused,
                      .reason = "mods_differ",
                      .message = DescribeMismatch({GameMismatch::Kind::ModsDiffer,
                                                   "Match the host's plugins.",
                                                   {"The guest is missing A.esp.", "Only the guest loads B.esp."}})});
    CHECK(panel.message == "Match the host's plugins.");
    CHECK(panel.details == std::vector<std::string>{"The guest is missing A.esp.", "Only the guest loads B.esp."});
}

TEST_CASE("The panel follows a host save, transfer, load and arrival without enabling the picker",
          "[join][panel][req:features/session:R1][req:features/session:R6]")
{
    for (const auto stage : {JoinStage::Idle, JoinStage::Hosting, JoinStage::Joined})
        CHECK_FALSE(DescribeJoin({.stage = stage}).visible);
    CHECK(DescribeJoin({.stage = JoinStage::Joining}).state == "connecting");
    CHECK(DescribeJoin({.stage = JoinStage::Checking}).message == "Checking your install...");
    CHECK(DescribeJoin({.stage = JoinStage::Leaving}).state == "leaving");
    CHECK(DescribeJoin({.stage = JoinStage::Reconnecting}).state == "reconnecting");
    JoinFacts facts{.stage = JoinStage::Entering, .entry = EntryPhase::Waiting, .progress = 0.5f};
    const auto waiting = DescribeJoin(facts);
    CHECK(waiting.visible);
    CHECK(waiting.message.find("save") != std::string::npos);
    CHECK(waiting.progress < 0.f);
    CHECK(DecideJoinAction(waiting, 0, std::nullopt).action == JoinAction::Ignore);
    facts.entry = EntryPhase::Transfer;
    const auto transfer = DescribeJoin(facts);
    CHECK(transfer.state == "receiving_world");
    CHECK(transfer.progress == 0.5f);
    facts.progress = std::numeric_limits<float>::quiet_NaN();
    CHECK(DescribeJoin(facts).progress < 0.f);
    facts.loading = LoadResult::Pending;
    const auto loading = DescribeJoin(facts);
    CHECK(loading.state == "loading");
    CHECK(loading.progress < 0.f);
    facts.loading = LoadResult::Failed;
    CHECK(DescribeJoin(facts).reason == "transfer_failed");
    facts.loading = LoadResult::Loaded;
    facts.entry = EntryPhase::Installed;
    CHECK(DescribeJoin(facts).visible);
    facts.entry = EntryPhase::Ready;
    CHECK_FALSE(DescribeJoin(facts).visible);
    facts.entry = EntryPhase::TimedOut;
    const auto timeout = DescribeJoin(facts);
    CHECK(timeout.state == "refused");
    CHECK_FALSE(timeout.message.empty());
}

TEST_CASE("Joining a friend steps down a lone host and keeps an occupied game intact",
          "[join][panel][req:features/session:R1][req:features/session:R4]")
{
    using enum JoinAction;
    CHECK(DecideJoinCommand({}, JoinCommand::Join).action == Join);
    JoinFacts facts{.stage = JoinStage::Hosting, .inGame = true};
    CHECK(DecideJoinCommand(facts, JoinCommand::Join).action == LeaveThenJoin);
    CHECK(DecideJoinCommand(facts, JoinCommand::Invite).action == Invite);
    facts.hasGuests = true;
    const auto occupied = DecideJoinCommand(facts, JoinCommand::Join);
    CHECK(occupied.action == Notify);
    CHECK_FALSE(occupied.notice.empty());
    CHECK(DecideJoinCommand(facts, JoinCommand::Leave).action == Leave);
    facts.stage = JoinStage::Joined;
    const auto guest = DecideJoinCommand(facts, JoinCommand::Join);
    CHECK(guest.action == Notify);
    CHECK_FALSE(guest.notice.empty());
    CHECK(DecideJoinCommand(facts, JoinCommand::Leave).action == Leave);
    facts.stage = JoinStage::Leaving;
    CHECK(DecideJoinCommand(facts, JoinCommand::Leave).action == Ignore);
    CHECK(DecideJoinCommand(facts, JoinCommand::Join).action == Ignore);
    CHECK(DecideJoinCommand({.inGame = true}, JoinCommand::Invite).action == HostThenInvite);
    CHECK(DecideJoinCommand({}, JoinCommand::Invite).action == Notify);
    facts.stage = JoinStage::Choosing;
    CHECK(DecideJoinCommand(facts, JoinCommand::Join).action == Ignore);
    CHECK(DecideJoinCommand(facts, JoinCommand::Leave).action == Cancel);
}
