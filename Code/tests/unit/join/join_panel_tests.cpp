#include "../../../plugin/Ui/UiSnapshot.h"
#include <array>
#include <catch2/catch.hpp>
#include <join/rules/Compatibility.h>
#include <join/rules/JoinFailure.h>
#include <join/rules/JoinPanel.h>
#include <join/rules/Picker.h>
#include <limits>

using namespace Coop;

TEST_CASE("Session admission requires both actor deletion and hit and death tracking",
          "[join][panel][req:features/session:R6]")
{
    CHECK(SessionRefusal(true, true, 0).empty());
    CHECK(SessionRefusal(true, true, 1).contains("restart Skyrim"));
    CHECK(SessionRefusal(true, true, 21).contains("hooks"));
    const auto deletion = SessionRefusal(false, true, 0);
    CHECK(deletion.contains("actor deletion"));
    CHECK(SessionRefusal(false, false, 0) == deletion);

    const auto combat = SessionRefusal(true, false, 0);
    CHECK(combat.contains("hits and deaths"));
    CHECK(combat.contains("plugin log"));
    CHECK(combat.contains("restart Skyrim"));
}

TEST_CASE("An optional engine mismatch warns at character selection and leaves refusals intact",
          "[join][panel][req:features/session:R6]")
{
    JoinFacts facts{.room = RoomState::Connected, .hasOffer = true};
    CHECK(SessionWarning(0).empty());
    CHECK(DescribeJoin(facts).message.empty());

    facts.unverifiedCallers = 1;
    const auto picker = DescribeJoin(facts);
    CHECK(picker.visible);
    CHECK(picker.message == "1 unverified engine site. Some co-op features are off. See the plugin log.");
    CHECK(picker.details.empty());
    CHECK(DecideJoinAction(picker, picker.revision, 0).action == JoinAction::Create);

    facts.unverifiedCallers = 4;
    CHECK(DescribeJoin(facts).message == "4 unverified engine sites. Some co-op features are off. See the plugin log.");
    facts.reason = JoinReason::ModsDiffer;
    facts.message = "Match the host's plugins.\nMissing Example.esp";
    const auto refused = DescribeJoin(facts);
    CHECK(refused.message == "Match the host's plugins.");
    CHECK(refused.details == std::vector<std::string>{"Missing Example.esp"});
}

TEST_CASE("The picker preserves the offered records and gives creation its own last row",
          "[join][panel][req:features/session:R2]")
{
    const Catalogue offer{WorldId{12}, StoryId{2}, {{CharacterId{51}, "Lydia", 12}}};
    auto rows = Choices(offer, {}, nullptr, nullptr);
    rows.push_back({{CharacterId{52}, "Mjoll", 7}, CharacterSourceRow::Local});
    rows.push_back({{CharacterId{53}, "Aela", 6}, CharacterSourceRow::Current});
    rows.push_back({{CharacterId{54}, "Runa", 1}, CharacterSourceRow::Created});
    const auto panel = DescribeJoin({.room = RoomState::Connected,
                                     .hasOffer = true,
                                     .inGame = true,
                                     .host = "Farkas",
                                     .rows = rows,
                                     .revision = 8});
    REQUIRE(panel.visible);
    CHECK(panel.state == JoinState::ChoosingCharacter);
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
    const auto old = DescribeJoin({.room = RoomState::Connected, .hasOffer = true, .rows = rows, .revision = 21});
    rows.back().shown.id = CharacterId{99};
    const auto next = DescribeJoin({.room = RoomState::Connected, .hasOffer = true, .rows = rows, .revision = 22});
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

TEST_CASE("Only a connected guest with an authenticated offer can open the picker",
          "[join][panel][req:features/session:R1][req:features/session:R2][req:features/session:R6]")
{
    const std::array rows{PickRow{{CharacterId{9}, "Iona", 2}, CharacterSourceRow::Local}};
    JoinFacts facts{.inGame = true, .rows = rows};
    CHECK(DescribeJoin(facts).state == JoinState::Idle);
    CHECK_FALSE(DescribeJoin(facts).visible);
    for (const auto room : {RoomState::Joining, RoomState::Connecting})
    {
        facts.room = room;
        const auto connecting = DescribeJoin(facts);
        CHECK(connecting.visible);
        CHECK(connecting.state == JoinState::Connecting);
        CHECK(connecting.choices.empty());
        CHECK(DecideJoinCommand(facts, JoinCommand::Join).action == JoinAction::Notify);
        CHECK(DecideJoinCommand(facts, JoinCommand::Leave).action == JoinAction::Cancel);
    }
    facts.hasOffer = true;
    CHECK(DescribeJoin(facts).choices.empty());
    facts.room = RoomState::Connected;
    facts.hasOffer = false;
    const auto checking = DescribeJoin(facts);
    CHECK(checking.state == JoinState::Checking);
    CHECK(checking.message == "Checking your install...");
    CHECK(checking.choices.empty());
    CHECK(DecideJoinAction(checking, 0, 0).action == JoinAction::Ignore);
    CHECK(DecideJoinCommand(facts, JoinCommand::Join).notice.contains("join"));
    CHECK(DecideJoinCommand(facts, JoinCommand::Invite).action == JoinAction::Notify);

    facts.hasOffer = true;
    ++facts.revision;
    const auto offer = DescribeJoin(facts);
    REQUIRE(offer.choices.size() == 2);
    CHECK(DecideJoinAction(offer, 1, 0).character == rows.front());
    const auto duringPick = DecideJoinCommand(facts, JoinCommand::Join);
    CHECK(duringPick.action == JoinAction::Notify);
    CHECK(duringPick.notice.contains("cancel"));
    CHECK(DecideJoinCommand(facts, JoinCommand::Leave).action == JoinAction::Cancel);

    facts.hasOffer = false;
    facts.choiceSent = true;
    const auto waiting = DescribeJoin(facts);
    CHECK(waiting.state == JoinState::ReceivingWorld);
    CHECK(waiting.message.contains("character"));
    CHECK(DecideJoinCommand(facts, JoinCommand::Join).action == JoinAction::Notify);
    CHECK(waiting.choices.empty());
    CHECK(DecideJoinAction(waiting, 1, 0).action == JoinAction::Ignore);

    // The host loaded another world while this character was waiting for admission.
    facts.hasOffer = true;
    ++facts.revision;
    const auto replacement = DescribeJoin(facts);
    CHECK(replacement.state == JoinState::ChoosingCharacter);
    CHECK(DecideJoinAction(replacement, 1, 0).action == JoinAction::Ignore);
    CHECK(DecideJoinAction(replacement, 2, 0).character == rows.front());
}

TEST_CASE("An empty offer allows creation and a refusal waits for the native menu to close",
          "[join][panel][req:features/session:R2][req:features/session:R6]")
{
    JoinFacts facts{.room = RoomState::Connected, .hasOffer = true, .revision = 1};
    const auto empty = DescribeJoin(facts);
    REQUIRE(empty.choices.size() == 1);
    CHECK(DecideJoinAction(empty, 1, 0).action == JoinAction::Create);
    facts.creating = true;
    const auto naming = DescribeJoin(facts);
    CHECK_FALSE(naming.visible);
    CHECK(naming.state == JoinState::CreatingCharacter);
    CHECK(naming.choices.empty());
    CHECK(DecideJoinAction(naming, 1, 0).action == JoinAction::Ignore);

    facts.room = RoomState::Idle;
    facts.hasOffer = false;
    facts.revision = 2;
    facts.reason = JoinReason::Full;
    facts.message = "The party filled up while you were choosing.";
    const auto hidden = DescribeJoin(facts);
    CHECK_FALSE(hidden.visible);
    CHECK(hidden.state == JoinState::Refused);
    CHECK(hidden.reason == JoinReason::Full);
    CHECK(hidden.message == facts.message);
    CHECK(DecideJoinAction(hidden, 2, std::nullopt).action == JoinAction::Ignore);
    CHECK(DecideJoinCommand(facts, JoinCommand::Leave).action == JoinAction::Ignore);
    for (const auto command : {JoinCommand::Join, JoinCommand::Invite})
    {
        const auto reply = DecideJoinCommand(facts, command);
        CHECK(reply.action == JoinAction::Notify);
        CHECK(reply.notice.contains("character creation"));
    }

    facts.creating = false;
    const auto refused = DescribeJoin(facts);
    CHECK(refused.visible);
    CHECK(refused.state == JoinState::Refused);
    CHECK(refused.reason == hidden.reason);
    CHECK(refused.message == hidden.message);
    CHECK(DecideJoinAction(refused, 2, std::nullopt).action == JoinAction::Dismiss);
    CHECK(DecideJoinCommand(facts, JoinCommand::Join).action == JoinAction::Join);
    CHECK(DescribeJoin({.reason = JoinReason::CreationUnavailable}).message.contains("SkyrimCoopStart.esp"));
    CHECK(DescribeJoin({.reason = JoinReason::CreationFailed}).message.contains("Character creation"));
}

TEST_CASE("Only a host that closes its session has left, and only a guest that plays can tell", "[join]")
{
    CHECK(LostHost(true, kHostEnded) == JoinReason::HostLeft);
    CHECK(LostHost(true, 0) == JoinReason::LostConnection);
    CHECK(LostHost(false, kHostEnded) == JoinReason::Unreachable);
    CHECK(LostHost(false, 0) == JoinReason::Unreachable);
}

TEST_CASE("Error details survive publication and Back dismisses only the current notice",
          "[join][panel][req:features/session:R5][req:features/session:R6]")
{
    const std::array details{std::string{"Missing A.esp"}, std::string{"Extra B.esp"}};
    JoinFacts facts{.room = RoomState::Failed,
                    .reason = JoinReason::ModsDiffer,
                    .message = "Match the host's load order.",
                    .details = details,
                    .revision = 3};
    const auto error = DescribeJoin(facts);
    CHECK(error.visible);
    CHECK(error.state == JoinState::Refused);
    CHECK(error.reason == JoinReason::ModsDiffer);
    CHECK(error.message == facts.message);
    CHECK(error.details == std::vector<std::string>{"Missing A.esp", "Extra B.esp"});
    CHECK(DecideJoinAction(error, 3, 0).action == JoinAction::Ignore);
    CHECK(DecideJoinAction(error, 3, std::nullopt).action == JoinAction::Dismiss);
    facts.dismissed = error.revision;
    const auto hidden = DescribeJoin(facts);
    CHECK_FALSE(hidden.visible);
    CHECK(DecideJoinAction(hidden, 3, std::nullopt).action == JoinAction::Ignore);
    ++facts.revision;
    CHECK(DescribeJoin(facts).visible);

    const auto ended = DescribeJoin({.reason = JoinReason::HostLeft, .revision = 5});
    CHECK(ended.visible);
    CHECK(ended.state == JoinState::Ended);
    CHECK(ended.message == "The host ended the session.");
    CHECK(DecideJoinAction(ended, 3, std::nullopt).action == JoinAction::Ignore);
    CHECK(DecideJoinAction(ended, 5, std::nullopt).action == JoinAction::Dismiss);
}

TEST_CASE("The panel owns the mismatch sentence and each copied difference after the answer is gone",
          "[join][panel][req:features/session:R6]")
{
    const auto panel =
        DescribeJoin({.reason = JoinReason::ModsDiffer,
                      .message = DescribeMismatch({GameMismatch::Kind::ModsDiffer,
                                                   "Match the host's plugins.",
                                                   {"The guest is missing A.esp.", "Only the guest loads B.esp."}})});
    CHECK(panel.message == "Match the host's plugins.");
    CHECK(panel.details == std::vector<std::string>{"The guest is missing A.esp.", "Only the guest loads B.esp."});
}

TEST_CASE("A guest in solo play or the main menu can cancel until Skyrim starts loading",
          "[join][picker-input][req:features/session:R2][req:features/session:R4]")
{
    const bool main = GENERATE(false, true);
    JoinFacts facts{.room = RoomState::Connected, .choiceSent = true, .inGame = !main, .mainMenu = main, .revision = 7};
    const auto checkCancel = [&] {
        const auto panel = DescribeJoin(facts);
        CHECK(DecideJoinAction(panel, 7, {}).action == JoinAction::Cancel);
        CHECK(DecideJoinAction(panel, 6, {}).action == JoinAction::Ignore);
        CHECK(DecideJoinCommand(facts, JoinCommand::Leave).action == JoinAction::Cancel);
    };
    checkCancel();
    facts.choiceSent = false;
    facts.hasGame = true;
    for (const auto phase : {EntryPhase::Waiting, EntryPhase::Transfer, EntryPhase::MissingBase})
    {
        facts.entry = phase;
        checkCancel();
    }
    facts.entry = EntryPhase::Transfer;
    facts.loading = LoadResult::Pending;
    CHECK(DecideJoinAction(DescribeJoin(facts), 7, {}).action == JoinAction::Ignore);
    facts.entry = EntryPhase::Ready;
    CHECK(DecideJoinAction(DescribeJoin(facts), 7, {}).action == JoinAction::Ignore);
}

TEST_CASE("Guest input protection spans the commit through entry and return, with native menu exceptions",
          "[join][picker-input][req:features/session:R2][req:features/session:R4]")
{
    JoinFacts facts{.room = RoomState::Connected, .inGame = true};
    const auto controls = [&] { return DecideJoinControls(DescribeJoin(facts), false); };
    CHECK_FALSE(controls().guardGuest);
    facts.hasOffer = true;
    // The last picker frame must observe a commitment made after the draw.
    CHECK(controls().guardGuest);
    CHECK_FALSE(controls().cancelWait);
    facts.readingItems = true;
    const auto items = DescribeJoin(facts);
    CHECK_FALSE(controls().guardGuest);
    CHECK(DecideJoinAction(items, items.revision, 0).action == JoinAction::Ignore);
    CHECK(DecideJoinAction(items, items.revision, {}).action == JoinAction::Ignore);
    facts.readingItems = false;
    facts.creating = true;
    CHECK_FALSE(DecideJoinControls(DescribeJoin(facts), true).guardGuest);
    facts.creating = false;
    facts.hasOffer = false;
    facts.choiceSent = true;
    CHECK(controls().guardGuest);
    CHECK(controls().cancelWait);
    facts.choiceSent = false;
    facts.hasGame = true;
    facts.entry = EntryPhase::Waiting;
    CHECK(controls().guardGuest);
    CHECK(controls().cancelWait);
    const auto modal = DecideJoinControls(DescribeJoin(facts), true);
    CHECK_FALSE(modal.guardGuest);
    CHECK_FALSE(modal.cancelWait);

    facts.entry = EntryPhase::Transfer;
    facts.loading = LoadResult::Pending;
    CHECK(controls().guardGuest);
    CHECK_FALSE(controls().cancelWait);
    facts.entry = EntryPhase::Installed;
    CHECK(controls().guardGuest);
    facts.entry = EntryPhase::Ready;
    CHECK_FALSE(controls().guardGuest);
    facts.leaving = true;
    CHECK(controls().guardGuest);
    CHECK_FALSE(controls().cancelWait);
    facts.stalled = true;
    CHECK_FALSE(controls().guardGuest);
}

TEST_CASE("Inventory owns picker keys and the waiting shortcut leaves chat available",
          "[join][picker-input][req:features/session:R2]")
{
    Ui::JoinPanel view{.visible = true, .choices = {{"Ria", "Current"}}, .nativeMenu = true};
    CHECK_FALSE(view.Picker());
    CHECK_FALSE(view.Buttons());
    view.nativeMenu = false;
    CHECK(view.Picker());
    CHECK(view.Buttons());
    view.choices.clear();
    view.cancelWait = true;
    CHECK_FALSE(view.Buttons());
}

TEST_CASE("Guest entry moves from the host save through transfer and installation to play",
          "[join][panel][req:features/session:R1][req:features/session:R6]")
{
    JoinFacts facts{.room = RoomState::Connected, .hasGame = true, .entry = EntryPhase::Waiting, .progress = 0.5f};
    const auto waiting = DescribeJoin(facts);
    CHECK(waiting.visible);
    CHECK(waiting.state == JoinState::ReceivingWorld);
    CHECK(waiting.message.contains("save"));
    CHECK(waiting.progress < 0.f);
    CHECK(DecideJoinAction(waiting, 0, std::nullopt).action == JoinAction::Ignore);
    CHECK(DecideJoinCommand(facts, JoinCommand::Leave).action == JoinAction::Cancel);

    facts.entry = EntryPhase::Transfer;
    for (const float progress : {0.f, 0.5f, 1.f})
    {
        facts.progress = progress;
        const auto transfer = DescribeJoin(facts);
        CHECK(transfer.state == JoinState::ReceivingWorld);
        CHECK(transfer.progress == progress);
    }
    for (const float progress : {-0.1f, 1.1f, std::numeric_limits<float>::quiet_NaN()})
    {
        facts.progress = progress;
        CHECK(DescribeJoin(facts).progress < 0.f);
    }
    facts.progress = 1.f;
    for (const auto loading : {LoadResult::Requested, LoadResult::Pending, LoadResult::Reverting, LoadResult::Loaded})
    {
        facts.loading = loading;
        const auto load = DescribeJoin(facts);
        CHECK(load.state == JoinState::Loading);
        CHECK(load.progress < 0.f);
        CHECK(load.choices.empty());
        CHECK(DecideJoinCommand(facts, JoinCommand::Leave).action == JoinAction::Notify);
    }
    facts.entry = EntryPhase::Installed;
    const auto arriving = DescribeJoin(facts);
    CHECK(arriving.visible);
    CHECK(arriving.state == JoinState::Loading);
    CHECK(arriving.message == "Arriving at the host...");
    CHECK(DecideJoinCommand(facts, JoinCommand::Leave).action == JoinAction::Notify);

    facts.entry = EntryPhase::Ready;
    const auto guest = DescribeJoin(facts);
    CHECK_FALSE(guest.visible);
    CHECK(guest.state == JoinState::Joined);
    const auto other = DecideJoinCommand(facts, JoinCommand::Join);
    CHECK(other.action == JoinAction::Notify);
    CHECK(other.notice.contains("Leave"));
    CHECK(DecideJoinCommand(facts, JoinCommand::Invite).action == JoinAction::Notify);
    CHECK(DecideJoinCommand(facts, JoinCommand::Leave).action == JoinAction::Leave);
}

TEST_CASE("Refused, failed and expired entry report an actionable failure and stop owning commands",
          "[join][panel][req:features/session:R6]")
{
    JoinFacts facts{.room = RoomState::Connected, .hasGame = true, .entry = EntryPhase::Transfer};
    for (const auto loading : {LoadResult::Refused, LoadResult::Failed})
    {
        facts.loading = loading;
        const auto error = DescribeJoin(facts);
        CHECK(error.state == JoinState::Refused);
        CHECK(error.reason == JoinReason::TransferFailed);
        CHECK(error.message.contains("load"));
        CHECK(DecideJoinCommand(facts, JoinCommand::Leave).action == JoinAction::Ignore);
        CHECK(DecideJoinAction(error, 0, std::nullopt).action == JoinAction::Dismiss);
    }
    facts.loading = LoadResult::Playing;
    for (const auto entry : {EntryPhase::Refused, EntryPhase::Failed, EntryPhase::TimedOut})
    {
        facts.entry = entry;
        const auto error = DescribeJoin(facts);
        CHECK(error.visible);
        CHECK(error.state == JoinState::Refused);
        CHECK_FALSE(error.message.empty());
        CHECK(error.reason == (entry == EntryPhase::TimedOut ? JoinReason::TimedOut : JoinReason::TransferFailed));
    }
}

TEST_CASE("Hosting can invite more friends and only steps down when its last guest is gone",
          "[join][panel][req:features/session:R1][req:features/session:R4]")
{
    using enum JoinAction;
    CHECK(DecideJoinCommand({}, JoinCommand::Join).action == Join);
    CHECK(DecideJoinCommand({}, JoinCommand::Invite).action == Notify);
    CHECK(DecideJoinCommand({}, JoinCommand::Leave).action == Ignore);
    JoinFacts host{.inGame = true};
    CHECK(DecideJoinCommand(host, JoinCommand::Join).action == Join);
    CHECK(DecideJoinCommand(host, JoinCommand::Invite).action == HostThenInvite);
    host.room = RoomState::Creating;
    host.hasGame = true;
    CHECK(DescribeJoin(host).state == JoinState::Hosting);
    const auto busy = DecideJoinCommand(host, JoinCommand::Invite);
    CHECK(busy.action == Notify);
    CHECK(busy.notice.contains("Steam"));
    host.room = RoomState::Hosting;
    CHECK_FALSE(DescribeJoin(host).visible);
    CHECK(DecideJoinCommand(host, JoinCommand::Invite).action == Invite);
    CHECK(DecideJoinCommand(host, JoinCommand::Join).action == LeaveThenJoin);

    host.hasGuests = true;
    const auto occupied = DecideJoinCommand(host, JoinCommand::Join);
    CHECK(occupied.action == Notify);
    CHECK(occupied.notice.contains("End your session"));
    CHECK(DecideJoinCommand(host, JoinCommand::Leave).action == Leave);
    CHECK(DecideJoinCommand(host, JoinCommand::Invite).action == Invite);

    // A refusal for one applicant does not end hosting or evict the other guest.
    host.reason = JoinReason::Full;
    CHECK(DescribeJoin(host).state == JoinState::Hosting);
    CHECK(DescribeJoin(host).reason == JoinReason::None);
    CHECK(DecideJoinCommand(host, JoinCommand::Join).action == Notify);
    CHECK(DecideJoinCommand(host, JoinCommand::Invite).action == Invite);
    host.hasGuests = false;
    CHECK(DecideJoinCommand(host, JoinCommand::Join).action == LeaveThenJoin);
}

TEST_CASE("An invitation cannot replace a guest's seat during a transfer or a reload",
          "[join][panel][req:features/session:R1]")
{
    JoinFacts guest{.room = RoomState::Connected, .hasGame = true};
    for (const auto phase : {EntryPhase::Waiting, EntryPhase::Transfer, EntryPhase::MissingBase, EntryPhase::Installed,
                             EntryPhase::Ready})
    {
        guest.entry = phase;
        const auto reply = DecideJoinCommand(guest, JoinCommand::Join);
        CHECK(reply.action == JoinAction::Notify);
        CHECK(reply.notice.contains("Leave"));
        CHECK(DecideJoinCommand(guest, JoinCommand::Invite).action == JoinAction::Notify);
    }
}

TEST_CASE("Simultaneous applicants see only their own offers, entry and failures",
          "[join][panel][req:features/session:R1][req:features/session:R2][req:features/session:R6]")
{
    const std::array firstRows{PickRow{{CharacterId{4}, "Ana", 9}, CharacterSourceRow::Host}};
    const std::array secondRows{PickRow{{CharacterId{5}, "Bryn", 7}, CharacterSourceRow::Host}};
    JoinFacts first{.room = RoomState::Connected, .hasOffer = true, .rows = firstRows};
    JoinFacts second{.room = RoomState::Connected, .rows = secondRows};
    CHECK(DescribeJoin(second).state == JoinState::Checking);
    CHECK(DecideJoinAction(DescribeJoin(first), 0, 0).character == firstRows.front());
    second.hasOffer = true;
    CHECK(DecideJoinAction(DescribeJoin(second), 0, 0).character == secondRows.front());
    first.hasOffer = false;
    first.hasGame = true;
    second.reason = JoinReason::Refused;
    CHECK(DescribeJoin(second).choices.empty());
    CHECK(DescribeJoin(first).state == JoinState::ReceivingWorld);
    first.entry = EntryPhase::Ready;
    CHECK(DecideJoinCommand(first, JoinCommand::Join).action == JoinAction::Notify);
    CHECK(DecideJoinCommand(second, JoinCommand::Join).action == JoinAction::Notify);
    CHECK(DecideJoinCommand(second, JoinCommand::Invite).action == JoinAction::Notify);
    // Loading a solo save can hide the rows without closing the first connection.
    second.hasOffer = false;
    CHECK(DecideJoinCommand(second, JoinCommand::Join).action == JoinAction::Notify);
    second.room = RoomState::Idle;
    CHECK(DecideJoinCommand(second, JoinCommand::Join).action == JoinAction::Join);
}

TEST_CASE("Leave follows the room behind a refusal and ignores a closed attempt",
          "[join][panel][req:features/session:R2][req:features/session:R4][req:features/session:R6]")
{
    for (const auto room : {RoomState::Joining, RoomState::Connecting, RoomState::Connected})
    {
        const JoinFacts facts{.room = room, .reason = JoinReason::Refused};
        CHECK(DescribeJoin(facts).state == JoinState::Refused);
        CHECK(DecideJoinCommand(facts, JoinCommand::Leave).action == JoinAction::Cancel);
    }
    JoinFacts guest{
        .room = RoomState::Connected, .hasGame = true, .entry = EntryPhase::Ready, .reason = JoinReason::Refused};
    CHECK(DecideJoinCommand(guest, JoinCommand::Leave).action == JoinAction::Leave);
    guest.leaving = true;
    CHECK(DecideJoinCommand(guest, JoinCommand::Leave).action == JoinAction::Ignore);

    for (const auto room : {RoomState::Idle, RoomState::Failed})
    {
        const JoinFacts closed{.room = room, .reason = JoinReason::Refused};
        CHECK(DecideJoinCommand(closed, JoinCommand::Leave).action == JoinAction::Ignore);
        CHECK(DecideJoinAction(DescribeJoin(closed), closed.revision, {}).action == JoinAction::Dismiss);
    }
}

TEST_CASE("The host hears why entry stopped without the guest's private load details",
          "[join][panel][req:features/session:R6]")
{
    const auto timeout = EntryFailure(EntryPhase::TimedOut, {});
    CHECK(HostRefusalNotice(timeout) == "A guest couldn't join. The request timed out.");
    for (const auto phase : {EntryPhase::Refused, EntryPhase::Failed})
    {
        const auto failure = EntryFailure(phase, "Private save details");
        CHECK(failure.message == "Private save details");
        CHECK(HostRefusalNotice(failure) == "A guest couldn't join. The world couldn't be saved, sent or loaded.");
    }
}

TEST_CASE("A drop ends play at once and leaving blocks all commands until teardown finishes",
          "[join][panel][req:features/session:R4][req:features/session:R5]")
{
    JoinFacts facts{.room = RoomState::Connected, .hasGame = true, .entry = EntryPhase::Ready};
    REQUIRE(DescribeJoin(facts).state == JoinState::Joined);
    facts.room = RoomState::Failed;
    const auto dropped = DescribeJoin(facts);
    CHECK(dropped.visible);
    CHECK(dropped.state == JoinState::Ended);
    CHECK(dropped.reason == JoinReason::LostConnection);
    CHECK(dropped.message.contains("Lost connection"));

    // The link has closed. Only the local exit reason and its diagnostic survive.
    facts = {.leaving = true, .reason = dropped.reason, .message = "The Steam connection to the host was lost."};
    const auto leaving = DescribeJoin(facts);
    CHECK(leaving.state == JoinState::Leaving);
    CHECK(leaving.message == "Leaving the session...");
    for (const auto command : {JoinCommand::Leave, JoinCommand::Join, JoinCommand::Invite})
        CHECK(DecideJoinCommand(facts, command).action == JoinAction::Ignore);
    facts.leaving = false;
    const auto ended = DescribeJoin(facts);
    CHECK(ended.state == JoinState::Ended);
    CHECK(ended.reason == JoinReason::LostConnection);
    CHECK(ended.message == facts.message);
    CHECK(DecideJoinCommand(facts, JoinCommand::Leave).action == JoinAction::Ignore);
    CHECK(DecideJoinCommand(facts, JoinCommand::Join).action == JoinAction::Join);

    const auto unreachable = DescribeJoin({.room = RoomState::Failed});
    CHECK(unreachable.state == JoinState::Refused);
    CHECK(unreachable.reason == JoinReason::Unreachable);
}

TEST_CASE("Losing the host during creation retires the offer and keeps the notice until naming ends",
          "[join][panel][req:features/session:R2][req:features/session:R4]")
{
    JoinFacts facts{.room = RoomState::Connected, .hasOffer = true, .creating = true, .revision = 4};
    REQUIRE(DescribeJoin(facts).state == JoinState::CreatingCharacter);
    CHECK(DecideJoinCommand(facts, JoinCommand::Join).action == JoinAction::Notify);
    facts.reason = JoinReason::LostConnection;
    ++facts.revision;
    const auto lost = DescribeJoin(facts);
    CHECK(lost.state == JoinState::Ended);
    CHECK_FALSE(lost.visible);
    CHECK(lost.choices.empty());
    CHECK(DecideJoinAction(lost, 4, 0).action == JoinAction::Ignore);
    CHECK(DecideJoinCommand(facts, JoinCommand::Join).action == JoinAction::Notify);
    facts.room = RoomState::Idle;
    facts.hasOffer = false;
    facts.creating = false;
    const auto ended = DescribeJoin(facts);
    CHECK(ended.visible);
    CHECK(ended.state == JoinState::Ended);
    CHECK(ended.reason == JoinReason::LostConnection);
    CHECK(DecideJoinAction(ended, 5, std::nullopt).action == JoinAction::Dismiss);
}

TEST_CASE("Join states and reasons keep the panel and clipboard spelling at the UI boundary",
          "[join][panel][req:features/session:R6]")
{
    CHECK(JoinStateName(JoinState::Idle) == "idle");
    CHECK(JoinStateName(JoinState::Hosting) == "hosting");
    CHECK(JoinStateName(JoinState::Connecting) == "connecting");
    CHECK(JoinStateName(JoinState::Checking) == "checking");
    CHECK(JoinStateName(JoinState::ChoosingCharacter) == "choosing_character");
    CHECK(JoinStateName(JoinState::CreatingCharacter) == "creating_character");
    CHECK(JoinStateName(JoinState::ReceivingWorld) == "receiving_world");
    CHECK(JoinStateName(JoinState::Loading) == "loading");
    CHECK(JoinStateName(JoinState::Joined) == "joined");
    CHECK(JoinStateName(JoinState::Leaving) == "leaving");
    CHECK(JoinStateName(JoinState::Refused) == "refused");
    CHECK(JoinStateName(JoinState::Ended) == "ended");

    CHECK(JoinReasonName(JoinReason::None).empty());
    CHECK(JoinReasonName(JoinReason::Refused) == "refused");
    CHECK(JoinReasonName(JoinReason::HostFailed) == "host_failed");
    CHECK(JoinReasonName(JoinReason::Unreachable) == "unreachable");
    CHECK(JoinReasonName(JoinReason::WrongBuild) == "wrong_build");
    CHECK(JoinReasonName(JoinReason::WrongGame) == "wrong_game");
    CHECK(JoinReasonName(JoinReason::ModsDiffer) == "mods_differ");
    CHECK(JoinReasonName(JoinReason::Full) == "full");
    CHECK(JoinReasonName(JoinReason::CreationUnavailable) == "creation_unavailable");
    CHECK(JoinReasonName(JoinReason::CreationFailed) == "creation_failed");
    CHECK(JoinReasonName(JoinReason::TransferFailed) == "transfer_failed");
    CHECK(JoinReasonName(JoinReason::TimedOut) == "timed_out");
    CHECK(JoinReasonName(JoinReason::Ended) == "ended");
    CHECK(JoinReasonName(JoinReason::HostLeft) == "host_left");
    CHECK(JoinReasonName(JoinReason::LostConnection) == "lost_connection");
}

TEST_CASE("A changing join panel drops stale choices and keeps chat and spectator controls",
          "[join][panel][req:features/session:R2]")
{
    CHECK(Ui::StalePanelInput(Ui::PickCharacter{4, 0}, 5));
    CHECK(Ui::StalePanelInput(Ui::Back{4}, 5));
    CHECK_FALSE(Ui::StalePanelInput(Ui::PickCharacter{5, 0}, 5));
    CHECK_FALSE(Ui::StalePanelInput(Ui::Back{5}, 5));
    CHECK_FALSE(Ui::StalePanelInput(Ui::SubmitChat{"hello"}, 5));
    CHECK_FALSE(Ui::StalePanelInput(Ui::CycleSpectator{1}, 5));
}

TEST_CASE("A stuck fade explains how to leave while guest save protection stays in effect",
          "[join][panel][req:features/session:R4]")
{
    const auto panel = DescribeJoin({.leaving = true, .stalled = true});
    CHECK(panel.visible);
    CHECK(panel.state == JoinState::Leaving);
    CHECK(panel.message.find("main menu") != std::string::npos);
}
