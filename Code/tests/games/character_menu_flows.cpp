#include <catch2/catch.hpp>
#include <fake/FakeCharacterMenu.h>
#include <join/CharacterMenu.h>
#include <join/rules/Arrival.h>
#include <join/rules/JoinPanel.h>
#include <join/rules/Picker.h>
#include <utility>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr uint64_t account = 707;
const Catalogue catalogue{WorldId{9}, StoryId{30}, {{CharacterId{1}, "Halla", 5}}};

Character Traveler(CharacterId aId, std::string aName)
{
    Character player{aId, {SubjectId{0x14}, LifeId{1}}, {}, StoryId{42}, 0, true, account};
    auto& sheet = player.sheet.emplace();
    sheet.name = std::move(aName);
    sheet.base = "player";
    for (uint8_t id = 6; id <= 23; ++id)
        sheet.values[id] = 50;
    sheet.permanent = {{24, 100}, {25, 110}, {26, 120}, {32, 300}};
    sheet.values.insert(sheet.permanent.begin(), sheet.permanent.end());
    sheet.values[133] = 0;
    return player;
}

struct MenuFlow
{
    FakeCharacterMenu port;
    CharacterMenu menu{port};
    FakeCreation& native = port.native;
    bool ready{true};
    using Call = FakeCreation::Call;

    MenuFlow()
    {
        port.profiles.push_back(Traveler(CharacterId{2}, "Bryn"));
        port.current.player = Traveler(CharacterId{3}, "Ria");
        port.created.player = Traveler(CharacterId{4}, "Ysolda");
        menu.Start(account);
    }

    JoinPanel Panel() const
    {
        return DescribeJoin(menu.Facts(RoomState::Connected));
    }
    void Frame(uint64_t aElapsed = 1)
    {
        port.status.now += aElapsed;
        port.status.loading = native.menus.loading;
        port.status.mainMenu = !port.status.loading && native.menus.mainMenu;
        port.status.inGame = ready && !port.status.loading && !port.status.mainMenu;
        menu.Observe();
    }
    void Open()
    {
        port.offer = catalogue;
        Frame();
        REQUIRE(Panel().state == JoinState::ChoosingCharacter);
    }
    void Press(std::optional<size_t> aRow)
    {
        const auto panel = Panel();
        menu.Respond(DecideJoinAction(panel, panel.revision, aRow));
    }
    void Begin(bool aFromGame)
    {
        native.menus.mainMenu = !aFromGame;
        Open();
        Press(Panel().choices.size() - 1);
        REQUIRE(menu.Creating());
        REQUIRE(port.selected == 1);
        REQUIRE_FALSE(Panel().visible);
        if (aFromGame)
        {
            Frame();
            REQUIRE(native.calls == std::vector{Call::Return});
            native.menus.mainMenu = true;
        }
        Frame();
        REQUIRE(native.calls.back() == Call::Enter);
        REQUIRE(port.displaced);
        native.menus = {};
        native.inRoom = true;
        Frame();
        native.dressed = true;
        Frame();
        native.menus.raceMenu = true;
        Frame();
        REQUIRE(native.calls.back() == Call::Watch);
    }
    void Name()
    {
        native.named = true;
        native.menus = {};
        Frame();
        Frame();
        REQUIRE(native.spells);
        CHECK(port.createdReads == 0);
        *native.spells = true;
        Frame();
        Frame(16000); // Allow the creator's bounded settling window to finish.
        REQUIRE_FALSE(menu.Creating());
    }
};
} // namespace

TEST_CASE("A local hook refusal can be dismissed and a later invite shows it again without touching solo play",
          "[join][panel][req:features/session:R6]")
{
    FakeCharacterMenu port;
    CharacterMenu menu(port);
    const auto panel = [&] { return DescribeJoin(menu.Facts(RoomState::Idle)); };
    const auto problem = GENERATE(SessionRefusal(true, false, 0), SessionRefusal(true, true, 21));
    REQUIRE_FALSE(problem.empty());

    menu.Notice(JoinReason::HostFailed, problem);
    menu.Observe();
    const auto host = panel();
    REQUIRE(host.visible);
    CHECK(host.state == JoinState::Refused);
    CHECK(host.message == problem);
    CHECK(host.choices.empty());
    const auto dismiss = DecideJoinAction(host, host.revision, {});
    menu.Respond(dismiss);
    CHECK_FALSE(panel().visible);

    menu.Notice(JoinReason::Refused, problem);
    menu.Respond(dismiss);
    const auto guest = panel();
    CHECK(guest.visible);
    CHECK(guest.reason == JoinReason::Refused);
    CHECK(guest.message == problem);
    CHECK(port.reads == 0);
    CHECK(port.backups == 0);
    CHECK(port.starts == 0);
    CHECK(port.sent.empty());
    CHECK(port.departures.empty());
}

TEST_CASE_METHOD(MenuFlow, "The guest selects an exact host, local or current preview before entering",
                 "[join][pick][req:features/session:R2][req:features/session:R3]")
{
    const auto row = GENERATE(0u, 1u, 2u);
    Frame();
    CHECK(Panel().state == JoinState::Checking);
    Open();
    const auto panel = Panel();
    REQUIRE(panel.choices.size() == 4);
    REQUIRE(panel.choices.at(row).character);
    CHECK(port.account == account);
    port.current.player->sheet->name = "Changed after capture";
    Frame(900000);
    CHECK(Panel().revision == panel.revision);
    CHECK(port.reads == 1);
    CHECK(port.loads == 1);
    CHECK(port.selected == 0);
    const auto choice = DecideJoinAction(panel, panel.revision, row);
    REQUIRE(choice.character);
    menu.Respond(choice);
    menu.Respond(choice);
    REQUIRE(port.sent.size() == 1);
    CHECK(port.sent.front().shown == choice.character->shown);
    CHECK(port.sent.front().carried.has_value() == (row != 0));
    CHECK(port.selected == 1);
    CHECK(port.backups == 1);
    CHECK(Panel().state == JoinState::ReceivingWorld);
    port.status.hasGame = true;
    port.status.entry = EntryPhase::Transfer;
    port.status.worldLoad = LoadResult::Pending;
    Frame();
    CHECK(Panel().state == JoinState::Loading);
    CHECK_FALSE(menu.Facts(RoomState::Connected).choiceSent);
    const auto leave = DecideJoinCommand(menu.Facts(RoomState::Connected), JoinCommand::Leave);
    CHECK(leave.action == JoinAction::Notify);
    CHECK_FALSE(leave.notice.empty());
    CHECK(port.departures.empty());
    port.status.entry = EntryPhase::Ready;
    Frame();
    CHECK(Panel().state == JoinState::Joined);
    CHECK_FALSE(Panel().visible);
}

TEST_CASE_METHOD(MenuFlow, "Two saves of one character enter with the exact progress the guest picked",
                 "[join][pick][req:features/session:R2]")
{
    auto& local = port.profiles.front();
    auto& current = *port.current.player;
    current = local;
    local.sheet->level = 12;
    local.bag[StackKey{ItemId{15}}] = 90;
    current.sheet->level = GENERATE(uint16_t{5}, uint16_t{12}, uint16_t{18});
    Open();
    const auto panel = Panel();
    REQUIRE(panel.choices.size() == 4);
    const bool currentFirst = current.sheet->level > local.sheet->level;
    const auto row = GENERATE(1u, 2u);
    const bool bringCurrent = (row == 1) == currentFirst;
    const auto& expected = bringCurrent ? current : local;
    const auto& choice = panel.choices.at(row);
    REQUIRE(choice.character);
    CHECK(choice.character->source == (bringCurrent ? CharacterSourceRow::Current : CharacterSourceRow::Local));
    CHECK(choice.character->shown == DescribeCharacter(expected));
    CHECK(panel.choices.at(1).source != panel.choices.at(2).source);

    Press(row);
    REQUIRE(port.sent.size() == 1);
    const auto& selected = port.sent.front();
    CHECK(selected.shown == choice.character->shown);
    REQUIRE(selected.carried);
    CHECK(selected.carried->sheet == *expected.sheet);
    CHECK(selected.carried->bag == expected.bag);
    CHECK(port.selected == 1);
}

TEST_CASE_METHOD(MenuFlow, "Only the copy last played in the destination resolves to the host's level",
                 "[join][pick][req:features/session:R2]")
{
    const auto& label = catalogue.records.front();
    auto saved = Traveler(label.id, label.name);
    saved.lastWorld = catalogue.story;
    saved.sheet->level = label.level;
    auto& local = port.profiles.front();
    auto& current = *port.current.player;
    local = current = saved;
    const bool sameStory = GENERATE(true, false);
    auto& elsewhere = sameStory ? local : current;
    elsewhere.lastWorld = StoryId{42};
    elsewhere.sheet->level = 12;
    (sameStory ? current : local).sheet->level = 2;
    Open();
    const auto panel = Panel();
    REQUIRE(panel.choices.size() == 3);
    REQUIRE(panel.choices.at(0).character);
    REQUIRE(panel.choices.at(1).character);
    CHECK(panel.choices.at(0).character->shown == DescribeCharacter(elsewhere));
    CHECK(panel.choices.at(1).character->shown == label);
    CHECK(panel.choices.at(1).character->source == CharacterSourceRow::Host);

    const auto row = GENERATE(0u, 1u);
    Press(row);
    REQUIRE(port.sent.size() == 1);
    const auto& pick = port.sent.front();
    CHECK(pick.carried.has_value() == (row == 0));
    const auto player = Identify(pick, account, current.body, {&saved, 1});
    REQUIRE(player);
    const auto preview = ResolveCharacter(*player, &saved, catalogue.story, {}, CharacterSource::Joining);
    REQUIRE(preview);
    CHECK(DescribeCharacter(*preview) == panel.choices.at(row).character->shown);
    CHECK(DecidePick(catalogue, pick, player, preview) == PickStep::Enter);
}

TEST_CASE_METHOD(MenuFlow, "An identical import keeps a single current row despite a different actor or reward cursor",
                 "[join][pick][req:features/session:R2]")
{
    auto& local = port.profiles.front();
    port.current.player = local;
    local.body.life = LifeId{7};
    local.receivedThrough = 12;
    Open();
    const auto panel = Panel();
    REQUIRE(panel.choices.size() == 3);
    REQUIRE(panel.choices.at(1).character);
    CHECK(panel.choices.at(1).character->source == CharacterSourceRow::Current);
}

TEST_CASE_METHOD(MenuFlow, "A replacement portable save invalidates the old click even at the same level",
                 "[join][pick][req:features/session:R2]")
{
    auto& local = port.profiles.front();
    port.current.player = local;
    local.sheet->perkPoints = 2;
    Open();
    const auto before = Panel();
    const auto pick = DecideJoinAction(before, before.revision, 1);
    REQUIRE(pick.character);
    REQUIRE(pick.character->source == CharacterSourceRow::Local);
    local.sheet->perkPoints = 3;
    port.offer->world = WorldId{10};
    Frame();
    REQUIRE(Panel().choices.at(1).character == pick.character);
    menu.Respond(pick);
    CHECK(port.sent.empty());
    Press(1);
    REQUIRE(port.sent.size() == 1);
    REQUIRE(port.sent.front().carried);
    CHECK(port.sent.front().carried->sheet.perkPoints == 3);
}

TEST_CASE_METHOD(MenuFlow, "A refreshed catalogue invalidates old decisions even when labels match",
                 "[join][pick][load][req:features/session:R2]")
{
    Open();
    const auto before = Panel();
    const auto pick = DecideJoinAction(before, before.revision, 0);
    SECTION("The host replaces the world with the picker open")
    {
        port.offer->world = WorldId{10};
        menu.Respond(pick);
        CHECK(port.sent.empty());
    }
    SECTION("The host returns the same catalogue immediately after a choice")
    {
        menu.Respond(pick);
        REQUIRE(port.sent.size() == 1);
        port.offer = catalogue;
    }
    const auto sent = port.sent.size();
    Frame();
    REQUIRE(Panel().state == JoinState::ChoosingCharacter);
    CHECK(Panel().revision != before.revision);
    CHECK(Panel().choices.front().name == before.choices.front().name);
    menu.Respond(pick);
    CHECK(port.sent.size() == sent);
    const auto world = port.offer->world;
    Press(0);
    REQUIRE(port.sent.size() == sent + 1);
    CHECK(port.sent.back().offered == world);
    CHECK(port.backups == sent + 1);
}

TEST_CASE_METHOD(MenuFlow, "A guest can cancel while the host is still preparing the world after a solo pick",
                 "[join][picker-input][req:features/session:R2][req:features/session:R4]")
{
    Open();
    Press(2);
    REQUIRE(port.status.hasBackup);
    REQUIRE(port.selected == 1);
    if (GENERATE(false, true))
    {
        port.status.hasGame = true;
        port.status.entry = EntryPhase::Waiting;
        Frame();
    }
    REQUIRE(Panel().state == JoinState::ReceivingWorld);
    CHECK(DecideJoinControls(Panel(), false).guardGuest);
    Press({});
    CHECK(port.departures == std::vector{GuestDeparture::Quit});
    CHECK(port.backups == 1);
    CHECK(port.sent.size() == 1);
}

TEST_CASE_METHOD(MenuFlow, "A guest can cancel a save wait from the main menu until loading begins",
                 "[join][picker-input][req:features/session:R2][req:features/session:R4]")
{
    native.menus.mainMenu = true;
    Open();
    Press(0);
    REQUIRE(port.sent.size() == 1);
    REQUIRE(port.backups == 0);
    port.status.hasGame = true;
    port.status.entry = EntryPhase::Waiting;
    Frame();
    REQUIRE(Panel().state == JoinState::ReceivingWorld);
    CHECK_FALSE(DecideJoinControls(Panel(), true).cancelWait);
    CHECK(DecideJoinControls(Panel(), false).cancelWait);
    SECTION("Escape leaves without restoring a solo save")
    {
        Press({});
        CHECK(port.departures == std::vector{GuestDeparture::Quit});
    }
    SECTION("Skyrim has already started loading when Escape arrives")
    {
        port.status.entry = EntryPhase::Transfer;
        Frame();
        REQUIRE(DecideJoinControls(Panel(), false).cancelWait);
        native.menus.loading = true;
        port.status.worldLoad = LoadResult::Requested;
        Frame();
        REQUIRE(Panel().state == JoinState::Loading);
        CHECK_FALSE(DecideJoinControls(Panel(), false).cancelWait);
        Press({});
        CHECK(port.departures.empty());
    }
    CHECK(port.backups == 0);
}

TEST_CASE_METHOD(MenuFlow, "Every choice from solo play waits for a successful private save",
                 "[join][pick][req:features/session:R2][req:features/session:R6]")
{
    const auto row = GENERATE(0u, 1u, 2u);
    Open();
    port.allowBackup = false;
    Press(row);
    CHECK(Panel().state == JoinState::Refused);
    CHECK(Panel().message.contains("save your current game"));
    CHECK(port.sent.empty());
    CHECK(port.selected == 0);
    CHECK(port.departures.empty());
    Press({});
    REQUIRE(Panel().state == JoinState::ChoosingCharacter);
    port.allowBackup = true;
    Press(row);
    CHECK(port.backups == 2);
    CHECK(port.selected == 1);
    CHECK(port.sent.size() == 1);
}

TEST_CASE_METHOD(MenuFlow, "A cancelled or replaced offer cannot submit a choice after backup",
                 "[join][pick][req:features/session:R2][req:features/session:R6]")
{
    Open();
    const bool cancelled = GENERATE(false, true);
    const bool create = GENERATE(false, true);
    port.allowBackup = GENERATE(false, true);
    port.duringBackup = [this, cancelled] {
        if (cancelled)
            menu.Stop();
        else
            port.offer->world = WorldId{10};
    };
    Press(create ? Panel().choices.size() - 1 : 0);
    CHECK(port.backups == 1);
    CHECK(port.sent.empty());
    CHECK(port.starts == 0);
    CHECK(port.selected == 0);
    CHECK_FALSE(menu.Creating());
    CHECK(menu.Reason() == JoinReason::None);
    if (cancelled)
    {
        CHECK(port.departures == std::vector{GuestDeparture::Quit});
        CHECK_FALSE(DescribeJoin(menu.Facts(RoomState::Idle)).visible);
    }
    else
    {
        CHECK(port.departures.empty());
        Frame();
        CHECK(Panel().state == JoinState::ChoosingCharacter);
        REQUIRE(port.offer);
        CHECK(port.offer->world == WorldId{10});
    }
}

TEST_CASE_METHOD(MenuFlow, "A main menu choice never returns to a previous solo picker",
                 "[join][pick][req:features/session:R2]")
{
    if (GENERATE(false, true))
    {
        Open();
        Press(0);
        REQUIRE(port.status.hasBackup);
        port.offer = catalogue;
    }
    native.menus.mainMenu = true;
    Open();
    const auto before = port.backups;
    Press(0);
    CHECK(port.backups == before);
    CHECK_FALSE(port.status.hasBackup);
    CHECK(Panel().state == JoinState::ReceivingWorld);
}

TEST_CASE_METHOD(MenuFlow, "The picker keeps one engine warning alongside a missing character across redraws",
                 "[join][panel][req:features/session:R2][req:features/session:R6]")
{
    port.status.unverifiedCallers = 2;
    port.current = {{}, "Close the inventory menu before bringing this character."};
    Open();
    const auto message = port.current.problem + " " + SessionWarning(2);
    const auto picker = Panel();
    CHECK(picker.message == message);
    Frame();
    CHECK(Panel().message == message);
    CHECK(Panel().revision == picker.revision);
    menu.Respond(DecideJoinAction(picker, picker.revision, 0));
    REQUIRE(port.sent.size() == 1);
    CHECK(port.sent.front().shown == catalogue.records.front());
    CHECK(Panel().state == JoinState::ReceivingWorld);
    CHECK_FALSE(Panel().message.contains("engine site"));
}

TEST_CASE_METHOD(MenuFlow,
                 "An unreadable current character explains the missing row and leaves the other choices usable",
                 "[join][pick][req:features/session:R6]")
{
    port.current = {{}, "Close the inventory menu before bringing this character."};
    Open();
    CHECK(Panel().message == port.current.problem);
    REQUIRE(Panel().choices.size() == 3);
    REQUIRE(Panel().choices.at(1).character);
    CHECK(Panel().choices.at(1).character->source == CharacterSourceRow::Local);
    SECTION("Back leaves saving enabled in the original game")
    {
        Press({});
        CHECK(port.departures == std::vector{GuestDeparture::Quit});
    }
    SECTION("A failed send can be dismissed and retried")
    {
        port.allowChoice = false;
        Press(1);
        REQUIRE(Panel().state == JoinState::Refused);
        CHECK(port.selected == 0);
        Press({});
        CHECK(Panel().message == port.current.problem);
        port.allowChoice = true;
        Press(1);
        CHECK(port.selected == 1);
        CHECK(Panel().message != port.current.problem);
        return;
    }
    CHECK(port.selected == 0);
    CHECK(port.backups == 0);
    CHECK(port.sent.empty());
}

TEST_CASE_METHOD(MenuFlow, "Closing inventory restores the missing current character on the same Steam offer",
                 "[join][picker-input][req:features/session:R2][req:features/session:R6]")
{
    port.status.readingItems = true;
    Open();
    const auto blocked = Panel();
    REQUIRE(blocked.message.contains("inventory"));
    REQUIRE(blocked.choices.size() == 3);
    const auto reads = port.reads;
    Frame();
    CHECK(port.reads == reads);
    CHECK(Panel().revision == blocked.revision);

    port.status.readingItems = false;
    Frame();
    const auto reopened = Panel();
    REQUIRE(reopened.choices.size() == 4);
    CHECK(reopened.revision != blocked.revision);
    CHECK(reopened.message.empty());
    REQUIRE(reopened.choices.at(2).character);
    CHECK(reopened.choices.at(2).character->source == CharacterSourceRow::Current);
    CHECK(port.reads == reads + 1);
    CHECK(port.loads == 1);

    // The new character button used to occupy the current character's row.
    menu.Respond({.action = JoinAction::Create, .revision = blocked.revision});
    CHECK(port.starts == 0);
    CHECK(port.backups == 0);
    port.status.readingItems = true;
    Frame();
    port.status.readingItems = false;
    Frame();
    CHECK(Panel().revision == reopened.revision);
    CHECK(port.reads == reads + 1);
    Press(2);
    REQUIRE(port.sent.size() == 1);
    CHECK(port.sent.front().shown.id == CharacterId{3});
}

TEST_CASE_METHOD(MenuFlow, "An unreadable player after inventory closes does not cause repeated captures",
                 "[join][picker-input][req:features/session:R2][req:features/session:R6]")
{
    port.status.readingItems = true;
    Open();
    port.status.readingItems = false;
    port.current = {{}, "The saved player could not be verified."};
    Frame();
    REQUIRE(Panel().message == port.current.problem);
    const auto revision = Panel().revision;
    const auto reads = port.reads;
    Frame();
    Frame(10000);
    CHECK(Panel().revision == revision);
    CHECK(port.reads == reads);
    CHECK(port.loads == 1);
    Press(1);
    REQUIRE(port.sent.size() == 1);
    CHECK(port.sent.front().shown.id == CharacterId{2});
}

TEST_CASE_METHOD(MenuFlow, "A solo load retires the old choice and waits for Skyrim before a fresh capture",
                 "[join][load][pick][req:features/session:R6]")
{
    Open();
    const auto before = Panel();
    native.menus.loading = true;
    Frame();
    CHECK(Panel().state == JoinState::Checking);
    CHECK(Panel().message.contains("loading"));
    menu.Respond(DecideJoinAction(before, before.revision, 3));
    CHECK(port.backups == 0);
    CHECK(port.starts == 0);
    CHECK(port.reads == 1);
    Frame(360000);
    CHECK(Panel().state == JoinState::Checking);
    CHECK(port.departures.empty());
    CHECK(port.reads == 1);
    SECTION("The new world supplies a different player")
    {
        port.current.player = Traveler(CharacterId{8}, "Lydia");
        native.menus.loading = false;
        Frame();
        REQUIRE(Panel().state == JoinState::ChoosingCharacter);
        CHECK(port.reads == 2);
        CHECK(Panel().choices.at(2).name.starts_with("Lydia"));
    }
    SECTION("The loading screen closes but no game or menu becomes ready")
    {
        native.menus.loading = false;
        ready = false;
        Frame(360000);
        CHECK(menu.Reason() == JoinReason::None);
        Frame(180000);
        CHECK(menu.Reason() == JoinReason::TimedOut);
        CHECK(port.departures == std::vector{GuestDeparture::FailedArrival});
        CHECK(port.selected == 0);
        CHECK(port.reads == 1);
    }
}

TEST_CASE_METHOD(MenuFlow, "Creation protects the original game across a fresh offer in the temporary room",
                 "[join][creation][req:features/session:R2][req:features/session:R3]")
{
    const bool inGame = GENERATE(true, false);
    Begin(inGame);
    CHECK(port.backups == (inGame ? 1u : 0u));
    CHECK(port.reads == (inGame ? 1u : 0u));
    Frame(900000); // Naming the character is not a load.
    REQUIRE(menu.Creating());
    Name();
    CHECK(native.calls.back() == Call::End);
    REQUIRE(port.sent.size() == 1);
    CHECK(port.sent.front().shown.name == "Ysolda");
    REQUIRE(port.sent.front().carried);
    CHECK(port.sent.front().carried->sheet == *port.created.player->sheet);
    CHECK(port.createdReads == 1);
    CHECK(port.selected == 2); // Creation start and accepted selection.
    CHECK(port.departures.empty());
    CHECK(Panel().state == JoinState::ReceivingWorld);

    port.offer = catalogue;
    Frame();
    const auto again = Panel();
    REQUIRE(again.choices.size() >= 2);
    const auto& row = again.choices.at(again.choices.size() - 2);
    REQUIRE(row.character);
    CHECK(row.character->source == CharacterSourceRow::Created);
    CHECK(port.reads == (inGame ? 1u : 0u));
    CHECK(port.createdReads == 1);
    CHECK(port.sent.size() == 1);
    Press(0);
    CHECK(port.sent.size() == 2);
    CHECK(port.backups == (inGame ? 1u : 0u));
    CHECK(port.status.hasBackup == inGame);
}

TEST_CASE_METHOD(MenuFlow, "Unreadable party data explains why creation cannot back up this game",
                 "[join][creation][req:features/session:R6]")
{
    port.status.invalidRecords = true;
    Open();
    Press(3);
    CHECK(menu.Reason() == JoinReason::CreationUnavailable);
    CHECK(Panel().message.contains("party record"));
    CHECK(Panel().message.contains("main menu"));
    CHECK(port.backups == 0);
    CHECK(port.starts == 0);
    CHECK(port.selected == 0);
    Press({});
    CHECK(Panel().state == JoinState::ChoosingCharacter);
    CHECK(port.departures.empty());
}

TEST_CASE_METHOD(MenuFlow, "A refusal to save the solo character expires with the host's offer",
                 "[join][pick][req:features/session:R5][req:features/session:R6]")
{
    Open();
    port.allowBackup = false;
    Press(GENERATE(2u, 3u));
    REQUIRE(Panel().state == JoinState::Refused);

    port.offer.reset();
    port.status.leaving = GENERATE(false, true);
    Frame();
    // Online reports the connection failure only if no local notice is still pending.
    CHECK(menu.Reason() == JoinReason::None);
    port.status.leaving = false;
    CHECK(DescribeJoin(menu.Facts(RoomState::Failed)).reason == JoinReason::Unreachable);
}

TEST_CASE_METHOD(MenuFlow, "A refused backup lets the player leave directly or back out through the picker",
                 "[join][pick][req:features/session:R2][req:features/session:R6]")
{
    Open();
    port.allowBackup = false;
    Press(GENERATE(2u, 3u)); // Bring the current character or create one.
    const auto refusal = Panel();
    REQUIRE(refusal.state == JoinState::Refused);
    const auto back = DecideJoinAction(refusal, refusal.revision, {});
    REQUIRE(back.action == JoinAction::Dismiss);

    SECTION("/leave cancels the live attempt under the notice")
    {
        const auto command = DecideJoinCommand(menu.Facts(RoomState::Connected), JoinCommand::Leave);
        REQUIRE(command.action == JoinAction::Cancel);
        menu.Stop();
    }
    SECTION("Back returns to the offer and a fresh Back withdraws it")
    {
        menu.Respond(back);
        REQUIRE(Panel().state == JoinState::ChoosingCharacter);
        REQUIRE(Panel().choices.size() == 4);
        menu.Respond(back); // The notice's revision cannot cancel the restored picker.
        CHECK(port.departures.empty());
        Press({});
    }

    menu.Respond(back);
    CHECK(port.departures == std::vector{GuestDeparture::Quit});
    CHECK(port.selected == 0);
    CHECK(port.sent.empty());
    const auto idle = menu.Facts(RoomState::Idle);
    CHECK_FALSE(DescribeJoin(idle).visible);
    CHECK(DecideJoinCommand(idle, JoinCommand::Join).action == JoinAction::Join);
}

TEST_CASE_METHOD(MenuFlow, "A refused backup or creator start keeps the original game and picker",
                 "[join][creation][req:features/session:R6]")
{
    Open();
    port.allowBackup = false;
    Press(3);
    CHECK(menu.Reason() == JoinReason::CreationUnavailable);
    CHECK(Panel().message.contains("save your current game"));
    CHECK(port.starts == 0);
    CHECK(port.selected == 0);
    Press({});
    port.allowBackup = true;
    port.allowStart = false;
    Press(3);
    CHECK_FALSE(menu.Creating());
    CHECK(port.selected == 0);
    CHECK(port.backups == 2);
    CHECK(port.departures.empty());
    Press({});
    port.allowStart = true;
    Press(3);
    CHECK(port.backups == 3);
    CHECK(port.selected == 1);
    menu.Stop();
    Frame();
    CHECK_FALSE(menu.Creating());
    CHECK_FALSE(port.displaced);
    CHECK(port.departures == std::vector{GuestDeparture::Quit});
}

TEST_CASE_METHOD(MenuFlow, "A cancelled or failed race menu ends this invite and hands recovery to the session",
                 "[join][creation][req:features/session:R2][req:features/session:R4]")
{
    Begin(true);
    SECTION("The player leaves the race menu without naming the character")
    {
        native.menus = {};
        Frame();
        CHECK(port.createdReads == 0);
    }
    SECTION("The new character could not be read")
    {
        port.created = {{}, "Skyrim could not read the new character."};
        Name();
        CHECK(Panel().message == port.created.problem);
    }
    SECTION("The host could not receive the created row")
    {
        port.allowChoice = false;
        Name();
        CHECK(port.createdReads == 1);
    }
    CHECK_FALSE(menu.Creating());
    CHECK(menu.Reason() == JoinReason::CreationFailed);
    CHECK(port.status.hasBackup);
    CHECK(port.departures == std::vector{GuestDeparture::FailedArrival});
    CHECK(port.sent.empty());
    CHECK(port.selected == 1);
    CHECK(port.displaced);
}

TEST_CASE_METHOD(MenuFlow, "A lost or replaced offer cannot consume the result of a still open creator",
                 "[join][creation][req:features/session:R4][req:features/session:R6]")
{
    Begin(true);
    SECTION("Disconnect while naming keeps the host's notice")
    {
        port.offer.reset();
        menu.Notice(JoinReason::LostConnection, "The host disconnected.");
        Frame();
        CHECK(port.departures == std::vector{GuestDeparture::LostHost});
        CHECK(menu.Reason() == JoinReason::LostConnection);
    }
    SECTION("The host switches to an equally labelled offer")
    {
        port.offer->world = WorldId{88};
        Frame();
        CHECK(port.departures == std::vector{GuestDeparture::FailedArrival});
        CHECK(menu.Reason() == JoinReason::CreationFailed);
    }
    REQUIRE(menu.Creating());
    CHECK_FALSE(Panel().visible);
    native.menus = {.naming = true};
    native.named = true;
    Frame();
    REQUIRE(menu.Creating());
    native.menus = {};
    Frame();
    CHECK_FALSE(menu.Creating());
    CHECK(port.cancelled == 1);
    CHECK(port.createdReads == 0);
    CHECK(port.sent.empty());
    CHECK(native.calls.back() == Call::End);
    REQUIRE(Panel().visible);
    Press({});
    CHECK_FALSE(Panel().visible);
    menu.Start(account);
    CHECK(menu.Reason() == JoinReason::None);
}

TEST_CASE_METHOD(MenuFlow, "Creation waits for a long room load but gives up if room entry never starts",
                 "[join][creation][load][req:features/session:R6]")
{
    native.menus.mainMenu = true;
    Open();
    Press(2);
    Frame();
    REQUIRE(native.calls == std::vector{Call::Enter});
    SECTION("A submitted request never leaves the main menu")
    {
        Frame(180000);
        CHECK_FALSE(menu.Creating());
        CHECK(menu.Reason() == JoinReason::CreationFailed);
        CHECK(port.departures == std::vector{GuestDeparture::FailedArrival});
        CHECK(native.calls == std::vector{Call::Enter, Call::End});
    }
    SECTION("A long load reaches the creator once")
    {
        const bool sawLoadingScreen = GENERATE(true, false);
        if (sawLoadingScreen)
        {
            native.menus = {.loading = true};
            Frame();
            Frame(360000);
            REQUIRE(menu.Creating());
            CHECK(native.calls == std::vector{Call::Enter});
        }
        native.menus = {};
        native.inRoom = true;
        Frame(360000);
        native.dressed = true;
        Frame();
        native.menus.raceMenu = true;
        Frame();
        REQUIRE(native.calls == std::vector{Call::Enter, Call::Dress, Call::Open, Call::Watch});
        Name();
        CHECK(port.departures.empty());
        REQUIRE(port.sent.size() == 1);
        CHECK(port.sent.front().shown.name == "Ysolda");
    }
}

TEST_CASE_METHOD(MenuFlow, "Cancellation during room entry retires the attempt before a native callback returns",
                 "[join][creation][req:features/session:R4]")
{
    native.menus.mainMenu = true;
    Open();
    Press(2);
    SECTION("A synchronous callback closes the visit")
    {
        native.onEnter = [this] { menu.Stop(); };
        Frame();
        CHECK(port.departures == std::vector{GuestDeparture::Quit});
    }
    SECTION("The guest cancels while Skyrim is still loading")
    {
        Frame();
        native.menus = {.loading = true};
        Frame();
        Frame(180000);
        CHECK(port.departures.empty());
        menu.Stop();
        CHECK(port.departures == std::vector{GuestDeparture::Quit});
    }
    CHECK(port.displaced);
    REQUIRE(menu.Creating());
    port.offer = catalogue;
    native.menus = {.loading = true};
    Frame(180000);
    CHECK(native.calls == std::vector{Call::Enter});
    CHECK(menu.Creating());
    native.menus = {};
    native.inRoom = true;
    Frame();
    Frame();
    CHECK_FALSE(menu.Creating());
    CHECK(native.calls == std::vector{Call::Enter, Call::End});
    CHECK(port.cancelled == 1);
    CHECK(port.loads == 1);
    CHECK(port.createdReads == 0);
    CHECK(port.sent.empty());
}

TEST_CASE_METHOD(MenuFlow, "A full host offer keeps one row for a returning player and still offers imports",
                 "[join][pick][req:features/session:R2]")
{
    port.offer = catalogue;
    for (uint64_t id = 2; id <= 256; ++id)
        port.offer->records.push_back({CharacterId{id}, "Bryn", 12});
    auto& returned = port.profiles.front();
    returned.lastWorld = catalogue.story;
    returned.sheet->level = 18;
    port.profiles.push_back(Traveler(CharacterId{700}, "Aela"));
    port.current.player = Traveler(CharacterId{701}, "Serana");
    Frame();
    const auto panel = Panel();
    REQUIRE(panel.choices.size() == 259);
    const auto& kept = panel.choices.at(1).character;
    REQUIRE(kept);
    CHECK(kept->source == CharacterSourceRow::Host);
    CHECK(kept->shown == port.offer->records.at(1));
    REQUIRE(panel.choices.at(256).character);
    CHECK(panel.choices.at(256).character->source == CharacterSourceRow::Local);
    REQUIRE(panel.choices.at(257).character);
    CHECK(panel.choices.at(257).character->source == CharacterSourceRow::Current);
    CHECK_FALSE(panel.choices.back().character);
    Press(256);
    REQUIRE(port.sent.size() == 1);
    CHECK(port.sent.front().shown.id == CharacterId{700});
    REQUIRE(port.sent.front().carried);
    CHECK(port.sent.front().carried->sheet == *port.profiles.back().sheet);
}
