#include <algorithm>
#include <array>
#include <fake/ActorGames.h>
#include <fake/TransportGames.h>
#include <game/Save.h>
#include <hotreload/Request.h>
#include <plugin/Play/SaveGate.h>
#include <tools/rules/Difficulty.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
SaveAction ManualSave(const TransportPlayer& aPlayer)
{
    const auto& store = aPlayer.native;
    const auto view = store.access.Read();
    const auto action = DecideSaveRequest(SaveRequest::Save, *view);
    if (action == SaveAction::Write && CheckHostSave(store.access, view, store.input.get()).reason != SaveFailure::None)
        return SaveAction::Refuse;
    return action;
}

void Prepare(TransportPlayer& aPlayer)
{
    aPlayer.native.access.PreparingLoad();
    auto& frame = aPlayer.native.frame;
    frame.ordinary = LoadResult::Reverting;
    frame.changingWorld = true;
    frame.ready = false;
}

void Loaded(TransportPlayer& aPlayer)
{
    auto& frame = aPlayer.native.frame;
    frame.ordinary = LoadResult::Loaded;
    frame.changingWorld = false;
    frame.ready = true;
}
} // namespace

TEST_CASE_METHOD(TransportGames, "A host Journal save leaves the UI job before taking a screenshot",
                 "[play][transport][journal-save][req:features/session:R3]")
{
    Connect();
    Until([&] { return ManualSave(local) == SaveAction::Write; });
    const auto ui = local.native.access.Read();
    REQUIRE(DecideSaveRequest(SaveRequest::Journal, *ui) == SaveAction::Defer);
    CHECK(DecideSaveRequest(SaveRequest::Journal, *visitor.native.access.Read()) == SaveAction::Refuse);
    Step();
    const auto next = local.native.access.Read();
    REQUIRE(next != ui);
    CHECK(DecideSaveRequest(SaveRequest::Journal, *next, ui->world) == SaveAction::Write);
    CHECK(DecideSaveRequest(SaveRequest::Journal, *next, ui->world + 1) == SaveAction::Cancel);
}

TEST_CASE_METHOD(TransportGames, "A boot load precedes hosting and a refused later load keeps the party",
                 "[play][transport][load][save-identity][req:features/session:R3]")
{
    local.files.gameModded = true;
    local.files.identity = local.files.display = {0, false};
    Loaded(local);
    Connect();
    CHECK(local.native.reads == 1);
    CHECK(local.files.identity == SaveIdentity{0, false});
    CHECK(local.files.identitySelections == 0);
    REQUIRE(ManualSave(local) == SaveAction::Write);
    const auto old = local.native.input;
    REQUIRE(old);
    auto& frame = local.native.frame;
    frame.ordinary = LoadResult::Pending;
    frame.changingWorld = true;
    Step();
    CHECK_FALSE(host.Held());
    CHECK_FALSE(old->replaced.load());
    frame.ordinary = LoadResult::Refused;
    frame.changingWorld = false;
    Step();
    REQUIRE(host.HasGuests());
    CHECK(guest.InParty());
    CHECK(local.native.input == old);
    CHECK(local.native.notices == std::vector<std::string>{std::string(LoadRefusalNotice())});
    const auto before = local.native.publications;
    Step();
    CHECK(local.native.publications == before + 1);
    CHECK(local.native.access.Read()->records == local.native.archive.Current());
    CHECK(host.Reason() == JoinReason::None);

    // R3 permits another playthrough. Skyrim has not reverted anything on refusal.
    CHECK(DecideSaveRequest(SaveRequest::Load, *local.native.access.Read()) == SaveAction::Forward);
    const auto kept = local.native.archive.Current();
    Prepare(local);
    CHECK(ManualSave(local) == SaveAction::Refuse); // 35779 has started, no Pump yet.
    CHECK(local.native.archive.Current() == kept);
    Step();
    REQUIRE(host.Held());
    local.native.archive.Replace({});
    local.native.nextWorld = WorldId{42};
    local.files.identity = local.files.display = {77, false};
    Loaded(local);
    Until([&] { return guest.InParty() && guest.Playing()->World() == WorldId{42}; });
    CHECK(local.files.identity == SaveIdentity{77, true});
    CHECK(local.files.display == local.files.identity);
    CHECK(local.files.identitySelections == 1);
    CHECK(visitor.files.loads == 2);
    CHECK(host.Playing()->Story() == StoryId{42});
}

TEST_CASE_METHOD(TransportGames, "A save checks the live VM again after publication and while Skyrim freezes it",
                 "[play][transport][load][save-freeze][req:features/session:R3]")
{
    Connect();
    const auto pinned = local.native.access.Read();
    REQUIRE(pinned->records);
    REQUIRE(ManualSave(local) == SaveAction::Write);
    const auto input = local.native.input;
    REQUIRE(input);
    const auto vm = input->scripts.load();
    REQUIRE(vm);
    const auto duringFreeze = GENERATE(false, true);
    const auto work = GENERATE(0, 1, 2);
    const auto arrive = [&] {
        if (work == 0)
            REQUIRE(vm->sight.Wait({71, 15, 12}, SightQuestion{{{}, 0x709d4}}) == ScriptPost::Queued);
        else if (work == 1)
            vm->Granted({{.kind = Award::AdvanceSkill, .amount = 4.f, .name = "Speechcraft"}, ben, second});
        else
            REQUIRE(input->screens.load()->Ask({{host.Playing()->World()}, 42}, {321, 456}, {"Wait?", {{"Yes"}}}));
    };
    if (!duringFreeze)
    {
        arrive();
        CHECK(ManualSave(local) == SaveAction::Refuse);
        return;
    }
    const auto check = [&] {
        return CheckHostSave(local.native.access, pinned, input.get()).reason == SaveFailure::None;
    };
    const auto saved = Runtime::SaveWrite::Run({pinned->records}, [&] {
        arrive();
        const auto record = Runtime::PinnedRecords();
        CHECK(record.Status() == LoadStatus::Present);
        CHECK(record.version == kInterruptedWorldVersion);
        CHECK(record.bytes == pinned->records);
        if (record.bytes)
            Runtime::RecordWritten(true);
        return true;
    }, check);
    CHECK(saved == SaveFailure::Interrupted);
    CHECK(local.native.access.Refusal(SaveRequest::Private, saved).notice.empty());
    CHECK_FALSE(local.native.access.Refusal(SaveRequest::Save, saved).notice.empty());
    CHECK_FALSE(Runtime::SaveWrite::Active());
    CHECK(local.native.archive.Current() == pinned->records);
}

TEST_CASE_METHOD(TransportGames, "A pickup arriving during a save waits for the next host frame",
                 "[play][transport][save-freeze][req:features/session:R3]")
{
    here.objects[cup] = true;
    here.stacks[cup] = {plainMug, 1};
    Connect();
    const auto pinned = local.native.access.Read();
    REQUIRE(pinned->records);
    REQUIRE(ManualSave(local) == SaveAction::Write);
    const bool remote = GENERATE(false, true);
    const auto check = [&] {
        return CheckHostSave(local.native.access, pinned, local.native.input.get()).reason == SaveFailure::None;
    };
    const auto saved = Runtime::SaveWrite::Run(
        {pinned->records},
        [&] {
            (remote ? guest : host).Callbacks()->pickups.Post(cup);
            // The guest can flush its request while the host is inside Skyrim's save call.
            visitor.Frame(++now);
            visitor.Frame(++now);
            CHECK(here.objects.at(cup));
            CHECK(here.pickups.empty());
            CHECK(there.pickups.empty());
            const auto record = Runtime::PinnedRecords();
            CHECK(record.version == kWorldRecordVersion);
            CHECK(record.bytes == pinned->records);
            Runtime::RecordWritten(true);
            return true;
        },
        check);
    REQUIRE(saved == SaveFailure::None);
    Until([&] { return !here.objects.at(cup) && !there.objects.at(cup); });
    const auto& winner = remote ? there : here;
    const auto& other = remote ? here : there;
    CHECK(winner.pickups == std::vector{Quantity{plainMug, 1}});
    CHECK(other.pickups.empty());
}

TEST_CASE_METHOD(TransportGames, "A held host polls departures and stages the replacement with a new input",
                 "[play][transport][load][req:features/session:R3]")
{
    Connect();
    const auto old = local.native.input;
    REQUIRE(old);
    ++local.native.revision;
    Prepare(local);
    Step();
    REQUIRE(host.Held());
    CHECK(old->replaced.load());
    CHECK_FALSE(local.native.input);
    CHECK(local.native.progressReads == 0);
    CHECK(ManualSave(local) == SaveAction::Refuse);
    const bool leaves = GENERATE(true, false);
    if (leaves)
    {
        visitor.play.Leave();
        Until([&] { return !host.HasGuests(); });
    }
    Step();
    CHECK(host.Held());
    CHECK(host.Playing()->World() == world);
    CHECK(local.files.saves == 1);
    local.native.nextWorld = WorldId{42};
    local.native.archive.Replace({});
    // Skyrim can spend longer than an entire arrival budget inside the native load.
    now += 180001;
    Loaded(local);
    Step();
    REQUIRE(host.Hosting());
    REQUIRE(local.native.input);
    CHECK(local.native.input != old);
    CHECK_FALSE(local.native.input->replaced.load());
    CHECK(host.Playing()->World() == WorldId{42});
    CHECK(local.native.reads == 2);
    if (!leaves)
    {
        REQUIRE(host.HasGuests());
        Until([&] { return guest.InParty() && guest.Playing()->World() == WorldId{42}; });
    }
    CHECK(local.files.saves == (leaves ? 1 : 2));
    CHECK(visitor.files.loads == (leaves ? 1 : 2));
    CHECK(host.HasGuests() == !leaves);
}

TEST_CASE_METHOD(TransportGames, "A failed native load and a failed player read end the held session differently",
                 "[play][transport][load][req:features/session:R3]")
{
    Connect();
    Prepare(local);
    Step();
    REQUIRE(host.Held());
    auto& frame = local.native.frame;
    const auto reason = GENERATE(JoinReason::HostLoadFailed, JoinReason::HostResumeFailed);
    if (reason == JoinReason::HostLoadFailed)
    {
        frame.changingWorld = false;
        if (GENERATE(true, false))
            frame.mainMenu = true;
        else
            frame.ordinary = LoadResult::Failed;
    }
    else
    {
        Loaded(local);
        local.native.readable = false;
    }
    Until([&] { return local.play.Idle() && guest.Closed(); });
    CHECK(host.Reason() == reason);
    CHECK(local.play.Problem() == JoinReasonText(reason));
    CHECK_FALSE(local.native.input);
    CHECK(here.freeAttempts == 0);
    CHECK(ManualSave(local) == SaveAction::Forward);
}

TEST_CASE_METHOD(TransportGames, "Leaving during a rewind keeps the carried bag and never pays old gold again",
                 "[play][transport][records][rewards][load][req:features/session:R2]")
{
    Host();
    Step();
    REQUIRE(host.Playing()->Grant({kGold, 7}));
    Until([&] { return here.bag == Bag{{goldStack, 7}} && ManualSave(local) == SaveAction::Write; });
    const auto beforeJoin = local.native.archive.Current();
    REQUIRE(beforeJoin);

    there.bag = {{plainMug, 2}, {goldStack, 11}};
    Dial(visitor);
    Choose(visitor);
    Until([&] { return guest.InParty(); });
    REQUIRE(there.bag.at(goldStack) == 18);
    REQUIRE(host.Playing()->Grant({kGold, 5}));
    const Bag carried{{plainMug, 2}, {goldStack, 23}};
    Until([&] { return there.bag == carried; });
    const auto id = visitor.native.Current().id;

    Prepare(local);
    Step();
    here.bag = {{goldStack, 7}};
    local.native.archive.Replace(beforeJoin);
    local.native.nextWorld = WorldId{42};
    Loaded(local);
    Until([&] {
        return guest.Playing() && guest.Playing()->World() == WorldId{42} &&
               guest.Playing()->Entry().phase == EntryPhase::Transfer;
    });
    REQUIRE_FALSE(guest.InParty());
    REQUIRE(host.Playing()->HostItems()->JoinOrder().size() == 1);
    const auto pending = local.native.archive.Open();
    REQUIRE(pending);
    REQUIRE(pending->rewards.size() == 1);
    const auto row = std::ranges::find(pending->characters, id, &Character::id);
    REQUIRE(row != pending->characters.end());
    CHECK(row->bag == carried);
    CHECK(row->receivedThrough == 1);

    REQUIRE(host.Playing()->Grant({kGold, 3}));
    visitor.play.Leave();
    visitor.native.frame.mainMenu = true;
    Until([&] { return visitor.play.Idle() && !host.HasGuests() && ManualSave(local) == SaveAction::Write; });
    local.play.Leave();
    Until([&] { return local.play.Idle(); });

    // Reopen the ordinary party record and choose the host's row without a local import.
    visitor.native.frame.mainMenu = false;
    Host(WorldId{43});
    Dial(visitor);
    Until([&] { return guest.Offer().has_value(); });
    const auto& offer = *guest.Offer();
    REQUIRE(offer.records.size() == 1);
    REQUIRE(offer.records.front().id == id);
    REQUIRE(guest.Choose({offer.world, offer.records.front()}));
    visitor.play.Selected();
    Until([&] { return guest.InParty(); });
    const Bag expected{{plainMug, 2}, {goldStack, 26}};
    CHECK(there.bag == expected);
    const auto returned = host.Playing()->PlayingCharacter(guest.Playing()->Items().Status()->player);
    REQUIRE(returned);
    CHECK(returned->bag == expected);
    CHECK(returned->receivedThrough == 2);
}

TEST_CASE_METHOD(TransportGames, "Leaving as host waits for the inventory reader before passing the party to solo",
                 "[play][transport][records][session-exit][req:features/session:R3]")
{
    there.bag = {{goldStack, 13}};
    Connect();
    const auto previous = local.native.archive.Current();
    REQUIRE(previous);
    here.reader = true;
    REQUIRE(host.Playing()->Grant({kGold, 5}));
    there.bag[plainMug] = 3;
    guest.Callbacks()->changed.Post(mug);
    const auto player = guest.Playing()->Items().Status()->player;
    Until([&] { return host.Playing()->HostItems()->CountStack(player, plainMug) == 3; });
    REQUIRE(ManualSave(local) == SaveAction::Refuse);
    REQUIRE(local.native.archive.Current() == previous);

    local.play.Leave();
    Step();
    REQUIRE(local.play.Leaving());
    CHECK(ManualSave(local) == SaveAction::Refuse);
    here.reader = false;
    Until([&] { return local.play.Idle(); });
    CHECK(ManualSave(local) == SaveAction::Forward);
    CHECK(here.bag == Bag{{goldStack, 5}});
    REQUIRE(local.native.archive.Current() != previous);
    const auto saved = local.native.archive.Open();
    REQUIRE(saved);
    CHECK(saved->rewards == std::vector<Gift>{{kGold, 5}});
    const auto row = std::ranges::find(saved->characters, visitor.account, &Character::account);
    REQUIRE(row != saved->characters.end());
    CHECK(row->bag == Bag{{goldStack, 18}, {plainMug, 3}});
    CHECK(row->receivedThrough == 1);
}

TEST_CASE_METHOD(TransportGames, "A stuck inventory reader cannot trap the host or silently roll back the party",
                 "[play][records][session-exit][req:features/session:R5]")
{
    Host();
    Step();
    const auto previous = local.native.archive.Current();
    REQUIRE(previous);
    here.reader = true;
    host.Callbacks()->changed.Post(mug);
    local.play.Leave();
    Step();
    REQUIRE(local.play.Leaving());
    CHECK(ManualSave(local) == SaveAction::Refuse);
    now += 30000;
    Until([&] { return local.play.Idle(); });
    CHECK(local.native.archive.Current() == previous);
    CHECK_FALSE(local.play.Problem().empty());
    REQUIRE_FALSE(local.native.notices.empty());
    CHECK(local.native.notices.back() == local.play.Problem());
}

TEST_CASE_METHOD(TransportGames, "A picker leaves solo saves alone until a choice actually goes out",
                 "[play][transport][pick][req:features/session:R2]")
{
    Host();
    Dial(visitor);
    Until([&] { return guest.Offer().has_value(); });
    const auto saved = visitor.native.access.Read();
    CHECK(ManualSave(visitor) == SaveAction::Forward);
    CHECK_FALSE(guest.Choose({WorldId{42}, {}}));
    Step();
    CHECK(visitor.native.access.Read() == saved);
    const bool submitted = GENERATE(true, false);
    if (submitted)
    {
        visitor.files.result = LoadResult::Refused;
        Choose(visitor);
        CHECK(ManualSave(visitor) == SaveAction::Refuse);
        CHECK(DecideSaveRequest(SaveRequest::Load, *visitor.native.access.Read()) == SaveAction::Refuse);
    }
    else
        visitor.play.Leave();
    Until([&] { return visitor.play.Idle(); });
    CHECK(visitor.files.fades == (submitted ? 1 : 0));
    CHECK(visitor.native.requests == 0);
    CHECK(visitor.native.restores == 0);
    CHECK(ManualSave(visitor) == SaveAction::Forward);
}

TEST_CASE_METHOD(TransportGames, "Losing the host during creation restores the backed-up solo game after cleanup",
                 "[play][transport][creation][req:features/session:R2]")
{
    Host();
    Dial(visitor);
    Until([&] { return guest.Offer().has_value(); });
    there.bag[plainMug] = 3;
    visitor.native.BackUp();
    visitor.play.Selected();
    CHECK(ManualSave(visitor) == SaveAction::Refuse);
    visitor.play.Displaced();
    there.bag.clear();
    // Creation can reach the menu before the host is lost. This was not a quit from party play.
    visitor.native.frame.mainMenu = true;
    host.Close();
    for (int i = 0; i < 1000 && !guest.Closed(); ++i)
        visitor.Frame(++now, true);
    REQUIRE(guest.Closed());
    CHECK(visitor.play.Leaving());
    CHECK(visitor.native.restores == 0);
    CHECK(ManualSave(visitor) == SaveAction::Refuse);
    visitor.native.pauseLoad = true;
    Step();
    Step();
    CHECK(visitor.native.restores == 1);
    CHECK(visitor.play.Leaving());
    CHECK(ManualSave(visitor) == SaveAction::Refuse);
    visitor.native.pauseLoad = false;
    visitor.native.frame.mainMenu = false;
    Until([&] { return visitor.play.Idle(); });
    CHECK(there.bag.at(plainMug) == 3);
    CHECK(visitor.native.restores == 1);
    CHECK(visitor.native.requests == 0);
    CHECK(ManualSave(visitor) == SaveAction::Forward);
}

TEST_CASE_METHOD(TransportGames, "A single hot reload request survives the guest's return to solo play",
                 "[play][hot-reload][req:features/session:R2][req:features/session:R4]")
{
    visitor.native.BackUp();
    Connect();
    visitor.native.pauseLoad = true;
    CoopReload::Request request;
    request.Start(now);
    visitor.play.Leave();
    Step();
    REQUIRE_FALSE(visitor.play.Idle());
    REQUIRE(request.Poll(now, visitor.play.Idle()) == CoopReload::Step::Wait);

    Until([&] { return visitor.native.restores == 1; });
    CHECK(request.Poll(now, visitor.play.Idle()) == CoopReload::Step::Wait);
    visitor.native.pauseLoad = false;
    Until([&] { return visitor.play.Idle(); });
    CHECK(request.Poll(now, visitor.play.Idle()) == CoopReload::Step::Swap);
    CHECK(request.Poll(now, true) == CoopReload::Step::Idle);
    CHECK(visitor.native.restores == 1);
}

TEST_CASE_METHOD(TransportGames, "Leaving another character returns to the exact solo pair once",
                 "[play][transport][session-exit][save-identity][req:features/session:R1][req:features/session:R2]"
                 "[req:features/session:R4]")
{
    auto& native = visitor.native;
    auto& files = visitor.files;
    // 442580 reads the filename flag. The next F5 will use the running game's flag (35749).
    const bool filenameModded = GENERATE(true, false);
    CAPTURE(filenameModded);
    const SaveIdentity forSaving{0xBADF00Du, true};
    files.gameModded = forSaving.modded;
    files.identity = files.display = {forSaving.id, filenameModded};
    there.bag[plainMug] = 3;
    native.BackUp();
    CHECK(files.identity == forSaving);
    CHECK(files.display == forSaving);
    const auto selections = files.identitySelections;
    CHECK(selections == (filenameModded ? 0 : 1));
    const auto backup = files.saved;
    there.bag[plainMug] = 9;
    Connect();
    REQUIRE(files.observations.HasBackup());
    CHECK(files.identity.id == 0);
    REQUIRE(there.bag.at(plainMug) == 9);
    SECTION("Leave immediately after arriving")
    {
        visitor.play.Leave();
    }
    SECTION("Follow a host reload and then lose the host")
    {
        Prepare(local);
        Step();
        local.native.nextWorld = WorldId{42};
        Loaded(local);
        Until([&] { return guest.InParty() && guest.Playing()->World() == WorldId{42}; });
        CHECK(files.observations.HasBackup());
        host.Close();
    }
    SECTION("System Quit already took the player to the menu")
    {
        native.frame.mainMenu = true;
        native.frame.ready = false;
        Until([&] { return visitor.play.Idle(); });
        CHECK(native.restores == 0);
        CHECK(native.requests == 0);
        CHECK_FALSE(files.observations.HasBackup());
        CHECK(ManualSave(visitor) == SaveAction::Forward);
        return;
    }

    native.pauseLoad = true;
    Until([&] { return native.restores == 1; });
    Step();
    REQUIRE(files.prepared);
    CHECK(files.loaded == backup);
    CHECK(files.identity.id == 0);
    CHECK(ManualSave(visitor) == SaveAction::Refuse);
    now += 180001;
    Step();
    CHECK(native.restores == 1);
    native.pauseLoad = false;
    Until([&] { return visitor.play.Idle(); });
    CHECK(there.bag.at(plainMug) == 3);
    CHECK(files.identity == forSaving);
    CHECK(files.display == forSaving);
    CHECK(files.identitySelections == selections + 1);
    CHECK(native.restores == 1);
    CHECK(native.requests == 0);
    CHECK_FALSE(files.observations.HasBackup());
    CHECK(ManualSave(visitor) == SaveAction::Forward);
    CHECK(DecideSaveRequest(SaveRequest::Quicksave, *native.access.Read()) == SaveAction::Forward);
}

TEST_CASE_METHOD(TransportGames, "Only a displaced solo game needs restoration after a failed transfer",
                 "[play][transport][load][req:features/session:R2]")
{
    Host();
    Dial(visitor);
    there.bag[plainMug] = 3;
    visitor.native.BackUp();
    const bool prepared = GENERATE(false, true);
    if (prepared)
        visitor.files.refusePersonal = true;
    else
        visitor.files.result = LoadResult::Refused;
    Choose(visitor);
    Until([&] { return visitor.play.Idle(); });
    CHECK(there.bag.at(plainMug) == 3);
    CHECK(visitor.native.restores == (prepared ? 1 : 0));
    CHECK(visitor.native.requests == 0);
    CHECK_FALSE(visitor.files.observations.HasBackup());
    CHECK(ManualSave(visitor) == SaveAction::Forward);
}

TEST_CASE_METHOD(TransportGames, "A failed return cannot supply the next character's backup",
                 "[play][transport][session-exit][save-identity][req:features/session:R4]")
{
    auto& native = visitor.native;
    auto& files = visitor.files;
    const SaveIdentity firstPlayer{42, true};
    files.gameModded = true;
    files.identity = files.display = {firstPlayer.id, false};
    there.bag[plainMug] = 2;
    native.BackUp();
    const auto original = files.saved;
    Connect();
    SECTION("A blocked scratch slot expires before Skyrim receives a load")
    {
        native.frame.idleStorage = false;
        visitor.play.Leave();
        Until([&] { return guest.Closed(); });
        CHECK(native.restores == 0);
        CHECK(native.requests == 0);
        now += 180001;
        Step();
        native.frame.idleStorage = true;
        Until([&] { return native.requests == 1; });
        CHECK(native.restores == 0);
    }
    SECTION("A different current character prevents reassigning the catalogue after loading")
    {
        native.afterLoad = [&] { files.identity = {43, true}; };
        visitor.play.Leave();
        Until([&] { return native.requests == 1; });
        CHECK(native.restores == 1);
        CHECK(files.identity.id == 43);
    }
    SECTION("A changed game flag cannot silently refile a private backup")
    {
        native.afterLoad = [&] { files.gameModded = false; };
        visitor.play.Leave();
        Until([&] { return native.requests == 1; });
        CHECK(native.restores == 1);
        CHECK(files.identity.id == 0);
    }
    CHECK(ManualSave(visitor) == SaveAction::Refuse);
    native.frame.mainMenu = true;
    Until([&] { return visitor.play.Idle(); });
    CHECK(visitor.play.Problem() == BackupFailureNotice());
    CHECK_FALSE(files.observations.HasBackup());

    native.afterLoad = {};
    native.frame.mainMenu = false;
    files.gameModded = true;
    files.identity = {44, true};
    there.bag[plainMug] = 5;
    native.BackUp();
    const auto next = files.saved;
    visitor.play.Joining(visitor.account);
    visitor.play.Selected();
    visitor.play.Displaced();
    visitor.play.Leave();
    Until([&] { return visitor.play.Idle(); });
    CHECK(files.loaded == next);
    CHECK(files.identity.id == 44);
    CHECK(there.bag.at(plainMug) == 5);
    const auto recovery = files.observations.TakeRecovery();
    REQUIRE(recovery.size() == 1);
    CHECK(recovery.front().identity == firstPlayer);
    CHECK(recovery.front().files == original);
    CHECK(files.observations.TakeRecovery().empty());
}

TEST_CASE_METHOD(TransportGames, "A failed return or an arrival from the menu needs a confirmed menu exit",
                 "[play][transport][session-exit][req:features/session:R4]")
{
    Host();
    Dial(visitor);
    Until([&] { return guest.Offer().has_value(); });
    auto& native = visitor.native;
    const bool arrived = GENERATE(true, false);
    if (arrived)
    {
        Choose(visitor);
        Until([&] { return guest.InParty(); });
        REQUIRE(native.stored);
        REQUIRE(visitor.files.sheet);
        visitor.files.sheet->personal.damage[0] = -11;
        there.busy = true;
        visitor.play.Leave();
        Step();
        CHECK(visitor.play.Leaving());
        CHECK_FALSE(guest.Closed());
        CHECK(native.stored->sheet == visitor.files.sheet);
        CHECK(native.requests == 0);
        there.busy = false;
    }
    else
    {
        native.BackUp();
        visitor.play.Selected();
        visitor.play.Displaced();
        visitor.files.result = LoadResult::Refused;
        visitor.play.Leave(GuestDeparture::FailedArrival);
    }
    Until([&] { return native.requests == 1; });
    CHECK(native.restores == (arrived ? 0 : 1));
    CHECK(visitor.files.fades == (arrived ? 0 : 1));
    CHECK(ManualSave(visitor) == SaveAction::Refuse);
    now += 4998;
    Step();
    CHECK(native.requests == 1);
    Step();
    CHECK(native.requests == 2);
    now += 5000;
    Step();
    Step();
    REQUIRE(visitor.play.Stalled());
    CHECK(visitor.play.Leaving());
    REQUIRE(native.notices.size() == (arrived ? 1u : 2u));
    if (!arrived)
        CHECK(native.notices.front() == BackupFailureNotice());
    CHECK(native.requests == 2);
    CHECK(ManualSave(visitor) == SaveAction::Refuse);
    native.frame.mainMenu = true;
    Step();
    CHECK(visitor.play.Idle());
    CHECK_FALSE(visitor.play.Stalled());
    CHECK(ManualSave(visitor) == SaveAction::Forward);
    CHECK_FALSE(visitor.files.observations.HasBackup());
    const auto recovery = visitor.files.observations.TakeRecovery();
    REQUIRE(recovery.size() == (arrived ? 0u : 1u));
    if (!arrived)
    {
        CHECK(recovery.front().files == visitor.files.saved);
        CHECK(native.restores == 1);
    }
}

TEST_CASE_METHOD(TransportGames, "A prepared guest load outlives the join clock and protects the world after loss",
                 "[play][transport][session-exit][req:features/session:R4]")
{
    Host();
    Dial(visitor);
    visitor.native.pauseLoad = true;
    Choose(visitor);
    Until([&] { return guest.Playing() && guest.Playing()->Loading() == LoadResult::Reverting; });
    guestOffset = 180001;
    Step();
    REQUIRE(guest.Playing());
    // The listener remains while PrepareForLoad has already closed the old inbox.
    CHECK(guest.Callbacks()->replaced.load());
    host.Close();
    Until([&] { return guest.Closed(); });
    CHECK(there.freeAttempts == 0);
    CHECK(visitor.play.Leaving());
    CHECK(ManualSave(visitor) == SaveAction::Refuse);
    CHECK(visitor.native.requests == 0);
    visitor.native.pauseLoad = false;
    Step();
    CHECK(visitor.native.requests == 1);
    CHECK(ManualSave(visitor) == SaveAction::Refuse);
    visitor.native.frame.mainMenu = true;
    Step();
    CHECK(visitor.play.Idle());
}

TEST_CASE_METHOD(TransportGames, "A long prepared load keeps only its own place while another guest enters",
                 "[play][transport][join][load][req:features/session:R3][req:features/session:R6]")
{
    guestOffset = 900000;
    Host();
    Dial(visitor);
    visitor.native.pauseLoad = true;
    Choose(visitor);
    Until([&] { return guest.Playing() && guest.Playing()->Loading() == LoadResult::Reverting; });
    const auto joining = visitor.native.Current();
    auto& other = Add(install);
    Dial(other);
    Choose(other);
    Until([&] { return other.net.InParty(); });

    for (int i = 0; i < 9; ++i)
    {
        now += 45000;
        Step();
        REQUIRE(guest.Playing());
        REQUIRE_FALSE(host.Playing()->Preview(joining));
        CHECK_FALSE(guest.InParty());
        CHECK(other.net.InParty());
        CHECK(host.Playing()->HostItems()->JoinOrder().size() == 2);
    }
    visitor.native.pauseLoad = false;
    Until([&] { return guest.InParty(); });
    CHECK(visitor.files.loads == 1);
    CHECK(host.Playing()->HostItems()->JoinOrder().size() == 3);
    CHECK(guest.Reason() == JoinReason::None);
}

TEST_CASE_METHOD(TransportGames, "A fresh offer returns the original solo game to its own save gate",
                 "[play][transport][join][req:features/session:R2]")
{
    Host();
    Dial(visitor);
    Until([&] { return guest.Offer().has_value(); });
    REQUIRE(ManualSave(visitor) == SaveAction::Forward);
    Prepare(local);
    Step();
    Choose(visitor);
    REQUIRE(ManualSave(visitor) == SaveAction::Refuse);
    const bool created = GENERATE(false, true);
    if (created)
        visitor.play.Displaced();
    local.native.nextWorld = WorldId{42};
    Loaded(local);
    Until([&] { return guest.Offer() && guest.Offer()->world == WorldId{42}; });
    REQUIRE_FALSE(guest.Playing());
    CHECK(ManualSave(visitor) == (created ? SaveAction::Refuse : SaveAction::Forward));
    Choose(visitor);
    CHECK(ManualSave(visitor) == SaveAction::Refuse);
    Until([&] { return guest.InParty(); });
    CHECK(guest.Playing()->World() == WorldId{42});
    CHECK(ManualSave(visitor) == SaveAction::Refuse);
}

TEST_CASE_METHOD(TransportGames, "A visitor can only send native actions from the installed world",
                 "[play][transport][load][req:features/session:R2]")
{
    Host();
    Dial(visitor);
    Choose(visitor);
    visitor.native.pauseLoad = true;
    Until([&] { return visitor.files.loads != 0; });
    REQUIRE_FALSE(guest.InParty());
    REQUIRE(visitor.native.input);
    CHECK_FALSE(visitor.native.input->CanAct());
    visitor.native.pauseLoad = false;
    Until([&] { return guest.InParty(); });
    REQUIRE(visitor.native.input);
    CHECK(visitor.native.input->CanAct());
    visitor.native.frame.changingWorld = true;
    Step();
    REQUIRE(visitor.native.input);
    CHECK_FALSE(visitor.native.input->CanAct());
    visitor.native.frame.changingWorld = false;
    visitor.native.frame.ready = false;
    Step();
    REQUIRE(visitor.native.input);
    CHECK_FALSE(visitor.native.input->CanAct());
    visitor.native.frame.ready = true;
    Step();
    REQUIRE(visitor.native.input);
    CHECK(visitor.native.input->CanAct());
    visitor.play.Leave();
    CHECK_FALSE(visitor.native.input->CanAct());
}

TEST_CASE_METHOD(TransportGames, "An ordinary save pins a moving guest's own place until the native write",
                 "[play][records][movement][load][req:features/session:R2][req:features/session:R3]")
{
    const Location anchor{SubjectId{123}, 10};
    const Location earlier{anchor.cell, 185, 20, 30, 1.2f, 0.1f};
    const Location later{anchor.cell, 410};
    local.playback.player = anchor;
    visitor.native.afterLoad = [&] { visitor.playback.player = anchor; };
    Connect();
    const auto guestBody = guest.Playing()->Actors().Status()->local;
    const auto at = [&](const Location& place) {
        const auto* track = host.Playing()->Movement().Current(guestBody.actor);
        return track && track->latest.place == place;
    };
    visitor.playback.player = earlier;
    Until([&] { return at(earlier) && ManualSave(local) == SaveAction::Write; });
    const auto pinned = local.native.access.Read();
    visitor.playback.player = later;
    Until([&] { return at(later) && ManualSave(local) == SaveAction::Write; });
    const auto current = local.native.access.Read();
    CHECK(pinned->records == current->records);
    SECTION("A stale location cannot cost the party its save")
    {
        auto stale = *pinned;
        REQUIRE(stale.samples.size() == 1);
        stale.samples.front().body.life = LifeId{55};
        const auto fallback = WriteParty(stale);
        REQUIRE(fallback);
        CHECK(*fallback == *pinned->records);
        stale.samples.insert(stale.samples.begin(), pinned->samples.front());
        const auto mixed = WriteParty(stale);
        REQUIRE(mixed);
        const auto valid = ReadRecords(*mixed);
        REQUIRE(valid);
        CHECK(valid->characters.back().position == earlier);
    }
    SECTION("Loading a valid location follows the selected save")
    {
        const auto bytes = WriteParty(*pinned);
        REQUIRE(bytes);
        const auto saved = ReadRecords(*bytes);
        REQUIRE(saved);
        REQUIRE(saved->characters.size() == 2);
        CHECK_FALSE(saved->characters.front().position);
        CHECK(saved->characters.back().position == earlier);
        CHECK(saved->motion.empty());
        const auto newer = WriteParty(*current);
        REQUIRE(newer);
        const auto moved = ReadRecords(*newer);
        REQUIRE(moved);
        CHECK(moved->characters.back().position == later);

        Prepare(local);
        Step();
        bool move = false;
        bool stalled = false;
        SECTION("A lost movement confirmation cannot refuse an otherwise restored guest")
        {
            local.native.archive.Replace(bytes);
            move = true;
            stalled = true;
        }
        SECTION("The native move must finish before admission")
        {
            local.native.archive.Replace(bytes);
            move = true;
        }
        SECTION("This world predates the guest")
        {
            auto before = *saved;
            before.characters.pop_back();
            local.native.archive.Replace(std::make_shared<const std::string>(WriteRecords(before)));
        }
        SECTION("There is no party record")
        {
            local.native.archive.Replace({});
        }
        SECTION("The saved cell is no longer attached")
        {
            local.native.archive.Replace(bytes);
            visitor.playback.unreachable = true;
        }
        local.native.nextWorld = WorldId{42};
        visitor.playback.deferPlacement = true;
        Loaded(local);
        if (move)
        {
            Until([&] { return visitor.playback.placements == 1; });
            Step();
            CHECK_FALSE(guest.InParty());
            CHECK(visitor.playback.player == anchor);
            if (stalled)
                now += 3000;
            else
                visitor.playback.player = earlier; // Skyrim finishes the queued move.
        }
        Until([&] { return guest.InParty() && guest.Playing()->World() == WorldId{42}; });
        const auto expected = move && !stalled ? earlier : anchor;
        CHECK(visitor.playback.player == expected);
        CHECK(visitor.playback.placements == (move ? 1 : 0));
        Until([&] { return at(expected); });
        CHECK(local.playback.player == anchor);
    }
}

TEST_CASE_METHOD(TransportGames, "A voluntary return ignores the saved place even for a host-kept character",
                 "[play][join][join-placement][movement][req:features/session:R2][req:features/travel:R3]")
{
    const Location anchor{SubjectId{123}, 10};
    auto kept = visitor.native.Current();
    kept.position = Location{anchor.cell, 300};
    WorldSave records;
    records.key = {world, ActionId{4}};
    records.story = kept.lastWorld;
    const auto owner = local.native.Current();
    records.player = owner.id;
    records.characters = {owner, kept};
    local.native.archive.Replace(std::make_shared<const std::string>(WriteRecords(records)));
    visitor.native.afterLoad = [&] { visitor.playback.player = anchor; };
    Host();
    Dial(visitor);
    Until([&] { return guest.Offer().has_value(); });
    REQUIRE(guest.Offer()->records.size() == 1);
    REQUIRE(guest.Choose({guest.Offer()->world, guest.Offer()->records.front()}));
    visitor.play.Selected();
    Until([&] { return guest.InParty(); });
    CHECK(visitor.playback.placements == 0);
    CHECK(visitor.playback.player == anchor);
    const auto projection = ReadRecords(visitor.files.loaded);
    REQUIRE(projection);
    REQUIRE(projection->characters.size() == 1);
    CHECK_FALSE(projection->characters.front().position);
}

TEST_CASE_METHOD(TransportGames, "Guest save and load requests stay closed through transfer and open on leaving",
                 "[play][save][load][join][session-exit][req:features/session:R3][req:features/session:R4]")
{
    Host();
    Dial(visitor);
    Choose(visitor);
    auto& gate = visitor.native.access;
    const auto refused = [&](SaveRequest aRequest) {
        const auto view = gate.Read();
        REQUIRE(DecideSaveRequest(aRequest, *view) == SaveAction::Refuse);
        return gate.Refusal(aRequest, DeniedSave(aRequest, view->mode));
    };
    CHECK(refused(SaveRequest::Load).notice.contains("Only the host loads"));
    CHECK(refused(SaveRequest::QueueAutosave).notice.contains("Only the host saves"));
    Until([&] { return guest.InParty(); });
    CHECK(visitor.files.loads == 1);
    CHECK(refused(SaveRequest::Autosave).notice.empty());
    CHECK(refused(SaveRequest::QueueAutosave).notice.empty());
    CHECK(refused(SaveRequest::Save).notice.contains("Only the host saves"));
    CHECK(refused(SaveRequest::Console).notice.contains("Only the host saves"));
    CHECK(refused(SaveRequest::QueuedLoad).notice.contains("Only the host loads"));
    CHECK(refused(SaveRequest::Load).clearFade);
    CHECK(visitor.files.saves == 0);
    Until([&] { return ManualSave(local) == SaveAction::Write; });

    visitor.play.Leave();
    Until([&] { return visitor.native.requests == 1; });
    CHECK(ManualSave(visitor) == SaveAction::Refuse);
    visitor.native.frame.mainMenu = true;
    Until([&] { return visitor.play.Idle() && !host.HasGuests(); });
    CHECK(guest.Closed());
    CHECK(host.Hosting());
    CHECK(ManualSave(visitor) == SaveAction::Forward);
    CHECK(DecideSaveRequest(SaveRequest::Load, *gate.Read()) == SaveAction::Forward);

    visitor.native.frame.mainMenu = false;
    std::erase_if(accounts, [&](const auto& row) { return row.second == visitor.account; });
    Dial(visitor);
    Until([&] { return guest.Offer().has_value(); });
    REQUIRE(guest.Offer()->records.size() == 1);
    REQUIRE(guest.Choose({guest.Offer()->world, guest.Offer()->records.front()}));
    visitor.play.Selected();
    Until([&] { return guest.InParty(); });
    CHECK_FALSE(visitor.play.Leaving());
    CHECK(refused(SaveRequest::Autosave).notice.contains("Only the host saves"));
    CHECK(visitor.files.loads == 2);
}

TEST_CASE_METHOD(TransportGames, "A guest quitting to the main menu leaves the session",
                 "[play][session-exit][req:features/session:R4]")
{
    Connect();
    const auto player = guest.Playing()->Items().Status()->player;
    visitor.native.frame.mainMenu = true;
    Until([&] { return visitor.play.Idle() && !host.HasGuests(); });
    CHECK(guest.Closed());
    CHECK(host.Hosting());
    CHECK_FALSE(host.Playing()->PlayingCharacter(player));
    CHECK(host.Playing()->HostItems()->JoinOrder().size() == 1);
    CHECK(visitor.native.requests == 0);
    CHECK(ManualSave(visitor) == SaveAction::Forward);
}

TEST_CASE_METHOD(TransportGames, "The host's return to the menu ends the visit and says the host ended it",
                 "[play][session][network][session-exit][req:features/session:R4][req:features/session:R5]")
{
    Connect();
    local.native.frame.mainMenu = true;
    Until([&] { return local.play.Idle() && visitor.native.requests == 1; });
    CHECK(host.Closed());
    CHECK(guest.Closed());
    CHECK(guest.Reason() == JoinReason::HostLeft);
    CHECK(visitor.play.Problem() == JoinReasonText(JoinReason::HostLeft));
    visitor.native.frame.mainMenu = true;
    Until([&] { return visitor.play.Idle(); });
    CHECK(ManualSave(visitor) == SaveAction::Forward);
    local.native.frame.mainMenu = false;
    Host(WorldId{42});
    Step();
    CHECK_FALSE(host.HasGuests());
    CHECK(guest.Closed());
}

TEST_CASE_METHOD(TransportGames, "A spell the guest readies just before a host save is in its hand after the load",
                 "[play][transport][save][load][req:features/session:R2]")
{
    Connect();
    REQUIRE(visitor.files.sheet);
    constexpr uint32_t firebolt = 0x12fcd;
    // A favourites key selects it: no menu closes, only the equip event of 38826 bumps the revision.
    visitor.files.sheet->personal.rightSpell = firebolt;
    ++visitor.native.revision;
    const auto reads = visitor.native.progressReads;
    Until([&] {
        if (ManualSave(local) != SaveAction::Write)
            return false;
        const auto records = ReadRecords(*WriteParty(*local.native.access.Read()));
        return records && std::ranges::any_of(records->characters, [&](const Character& aCharacter) {
                   return aCharacter.account == visitor.account && aCharacter.sheet &&
                          aCharacter.sheet->personal.rightSpell == firebolt;
               });
    });
    CHECK(visitor.native.progressReads == reads + 1);
    const auto chosen = WriteParty(*local.native.access.Read());
    REQUIRE(chosen);

    visitor.files.sheet->personal.rightSpell = 0;
    Prepare(local);
    Step();
    REQUIRE(host.Held());
    local.native.archive.Replace(chosen);
    local.native.nextWorld = WorldId{42};
    Loaded(local);
    Until([&] { return guest.InParty() && guest.Playing()->World() == WorldId{42}; });
    CHECK(visitor.files.sheet->personal.rightSpell == firebolt);
}

TEST_CASE_METHOD(TransportGames, "Two loads of the chosen save restore three guests and the world on the same listener",
                 "[play][load][join][saves][transport][arrival-stack]"
                 "[req:features/session:R3][req:party/between-players:R5]")
{
    const Location anchor{SubjectId{123}, 10};
    local.playback.player = anchor;
    here.objects[cup] = true;
    here.stacks[cup] = {plainMug, 1};
    const bool together = GENERATE(true, false);
    const std::array guests{&visitor, &Add(install), &Add(install)};
    Host();
    std::array<Location, 3> places{};
    for (size_t i = 0; i < guests.size(); ++i)
    {
        auto& player = *guests[i];
        player.native.afterLoad = [&player, anchor] { player.playback.player = anchor; };
        Dial(player);
        Choose(player);
        Until([&] { return player.net.InParty(); });
        CHECK(player.playback.player == anchor);
        CHECK(local.playback.player == anchor);
        places[i] = together ? anchor : Location{anchor.cell, static_cast<float>(i + 1) * 500};
        player.playback.player = places[i];
    }

    Until([&] {
        if (ManualSave(local) != SaveAction::Write)
            return false;
        const auto access = local.native.access.Read();
        return std::ranges::all_of(guests, [&](const auto* player) {
            return std::ranges::any_of(access->samples, [&](const auto& position) {
                return position.account == player->account && position.place == player->playback.player;
            });
        });
    });
    const auto chosen = WriteParty(*local.native.access.Read());
    REQUIRE(chosen);
    const auto saved = ReadRecords(*chosen);
    REQUIRE(saved);
    REQUIRE(saved->characters.size() == 4);

    host.Callbacks()->pickups.Post(cup);
    for (auto* player : guests)
    {
        REQUIRE(player->files.sheet);
        player->files.sheet->level = 22;
        ++player->native.revision;
    }
    Until([&] {
        return ManualSave(local) == SaveAction::Write && std::ranges::all_of(guests, [&](const auto* player) {
                   const auto current =
                       host.Playing()->PlayingCharacter(player->net.Playing()->Items().Status()->player);
                   return current && current->sheet && current->sheet->level == 22 && !player->items.objects.at(cup);
               });
    });
    const auto newer = WriteParty(*local.native.access.Read());
    REQUIRE(newer);
    CHECK(*newer != *chosen);

    for (const auto next : {WorldId{42}, WorldId{43}})
    {
        Prepare(local);
        Step();
        REQUIRE(host.Held());
        here.objects[cup] = true;
        here.stacks[cup] = {plainMug, 1};
        here.bag.clear();
        local.native.archive.Replace(chosen);
        local.native.nextWorld = next;
        const auto before = local.files.saves;
        Loaded(local);
        Until([&] {
            return std::ranges::all_of(guests, [&](const auto* player) {
                return player->net.InParty() && player->net.Playing()->World() == next;
            });
        });
        CHECK(local.files.saves == before + 1);
        CHECK(host.Playing()->HostItems()->JoinOrder().size() == 4);
        CHECK(local.playback.player == anchor);
        for (size_t i = 0; i < guests.size(); ++i)
        {
            const auto& player = *guests[i];
            REQUIRE(player.files.sheet);
            CHECK(player.files.sheet->name == std::to_string(player.account));
            CHECK(player.files.sheet->level == 12);
            CHECK(player.items.objects.at(cup));
            CHECK(player.playback.player == places[i]);
        }
    }
}

TEST_CASE_METHOD(TransportGames, "Two visitors follow host difficulty and the returning one keeps its own preference",
                 "[session][settings][transport][req:features/tools:R4][req:features/session:R4]")
{
    auto& other = Add(install);
    Host();
    host.Playing()->Tools().ChooseDifficulty(4);
    for (auto* player : {&visitor, &other})
    {
        Dial(*player);
        Choose(*player);
        Until([&] { return player->net.InParty() && player->net.Playing()->Tools().Difficulty() == 4; });
    }
    auto setting = FollowDifficulty(1, guest.Playing()->Tools().Difficulty(), {});
    CHECK(setting.apply == 4);
    host.Playing()->Tools().ChooseDifficulty(5);
    Until([&] { return guest.Playing()->Tools().Difficulty() == 5 && other.net.Playing()->Tools().Difficulty() == 5; });
    guest.Playing()->Tools().ChooseDifficulty(0);
    Step();
    Step();
    setting = FollowDifficulty(0, guest.Playing()->Tools().Difficulty(), setting.previous);
    CHECK(setting.apply == 5);
    CHECK(setting.previous == 1);
    guest.Close();
    Until([&] { return guest.Closed() && host.Playing()->HostItems()->JoinOrder().size() == 2; });
    const auto restored = FollowDifficulty({}, {}, setting.previous);
    REQUIRE(restored.apply == 1);
    CHECK(host.Playing()->Tools().Difficulty() == 5);
    CHECK(other.net.Playing()->Tools().Difficulty() == 5);

    visitor.native.frame.mainMenu = true;
    Until([&] { return visitor.play.Idle(); });
    visitor.native.frame.mainMenu = false;
    std::erase_if(accounts, [&](const auto& row) { return row.second == visitor.account; });
    Dial(visitor);
    Until([&] { return guest.Offer().has_value(); });
    REQUIRE(guest.Offer()->records.size() == 1);
    REQUIRE(guest.Choose({world, guest.Offer()->records.front()}));
    visitor.play.Selected();
    Until([&] { return guest.InParty() && guest.Playing()->Tools().Difficulty() == 5; });
    const auto again = FollowDifficulty(restored.apply, guest.Playing()->Tools().Difficulty(), {});
    CHECK(again.apply == 5);
    guest.Close();
    Until([&] { return guest.Closed(); });
    CHECK(FollowDifficulty({}, {}, again.previous).apply == 1);
}

namespace
{
struct NamedParty : TransportGames
{
    static void Name(TransportPlayer& aOwner, const std::string& aName)
    {
        if (!aOwner.copies.player)
            aOwner.copies.player = Dressed({});
        aOwner.copies.player->looks.name = aName;
        // FakeSave and FakeCopies read the same player base in Skyrim.
        if (aOwner.files.sheet)
            aOwner.files.sheet->name = aName;
    }

    bool Named()
    {
        for (auto& viewer : players)
        {
            if (!viewer.net.InParty())
                return false;
            const auto list = viewer.net.Playing()->Tools().Roster();
            if (list.size() + 1 != players.size())
                return false;
            for (auto& owner : players)
            {
                if (&viewer == &owner)
                    continue;
                if (!owner.net.InParty())
                    return false;
                const auto view = owner.net.Playing()->Actors().Status();
                if (!view)
                    return false;
                const auto member = std::ranges::find(list, view->here, &PartyRow::player);
                const auto found = viewer.copies.actors.find(view->local.actor);
                const auto& name = owner.copies.player->looks.name;
                if (member == list.end() || member->name != name || found == viewer.copies.actors.end() ||
                    found->second.key.body != view->local || found->second.looks.name != name)
                    return false;
            }
        }
        return true;
    }

    void StartPair()
    {
        Name(local, "Ana");
        Name(visitor, "Ben");
        Connect();
        Until([&] { return Named(); });
        REQUIRE(visitor.files.sheet);
    }
};
} // namespace

TEST_CASE_METHOD(NamedParty, "Connection measurements follow direct routes and the current character names",
                 "[transport][diagnostics][infrastructure]")
{
    auto& other = Add(install);
    Name(local, "Ana");
    Name(visitor, "Ben");
    Name(other, "Björn");
    Host();
    Dial(visitor);
    Until([&] { return guest.Offer().has_value(); });
    CHECK(host.Connections().empty());
    CHECK(guest.Connections().empty());

    uint64_t toVisitor{};
    host.ObservePackets([&](const PacketView& aPacket) {
        if (!aPacket.incoming)
            toVisitor = aPacket.peer;
    });
    Choose(visitor);
    Until([&] { return guest.InParty(); });
    host.ObservePackets({});
    REQUIRE(toVisitor != 0);
    Dial(other);
    Choose(other);
    Until([&] { return Named(); });
    CHECK(host.Playing()->Tools().Submit("/perf").action == ChatAction::Performance);
    CHECK(guest.Playing()->Tools().Submit("/perf").action == ChatAction::Performance);
    const auto rows = host.Connections();
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].quality.Connection != rows[1].quality.Connection);
    for (const auto* owner : {&visitor, &other})
    {
        const auto id = owner->net.Playing()->Actors().Status()->here;
        const auto row = std::ranges::find(rows, id, &PlayerConnection::player);
        REQUIRE(row != rows.end());
        CHECK(row->name == owner->copies.player->looks.name);
        CHECK(row->quality.Connection != 0);
        if (owner == &visitor)
            CHECK(row->quality.Connection == toVisitor);
        CHECK(row->quality.LossPercent >= 0);
        CHECK(row->quality.LossPercent <= 100);
        CHECK_FALSE(row->steamPingMs);

        // The other guest is in the roster but has no connection to this game.
        const auto away = owner->net.Connections();
        REQUIRE(away.size() == 1);
        CHECK(away.front().player == PlayerId{1});
        CHECK(away.front().name == "Ana");
        CHECK(away.front().quality.Connection != 0);
        CHECK_FALSE(away.front().steamPingMs);
    }

    guest.Close();
    CHECK(guest.Connections().empty());
    Until([&] { return host.Playing()->Tools().Roster().size() == 1; });
    const auto remaining = host.Connections();
    REQUIRE(remaining.size() == 1);
    CHECK(remaining.front().name == "Björn");
}

TEST_CASE_METHOD(NamedParty, "Three player lists and copies distinguish equal names and preserve UTF-8 at join",
                 "[names][shared][transport][req:features/tools:R3][req:features/actors:E3]")
{
    auto& other = Add(install);
    Name(local, "Prisoner");
    Name(visitor, "Prisoner");
    Name(other, "Björn");
    Host();
    Dial(visitor);
    Dial(other);
    Choose(visitor);
    Choose(other);
    Until([&] { return Named(); });
    CHECK(host.Playing()->Tools().Roster().size() == 2);
    CHECK(guest.Playing()->Tools().Name(PlayerId{1}) == "Prisoner");
    CHECK(other.net.Playing()->Tools().Roster().size() == 2);
    for (auto* owner : {&visitor, &local})
    {
        owner->copies.raceMenu = true;
        Name(*owner, owner == &visitor ? "Rinara" : "Ana");
        now += 110;
        Step();
        CHECK_FALSE(Named());
        owner->copies.raceMenu = false;
        ++owner->native.revision;
        Until([&] { return Named(); });
    }

    const auto remaining = other.net.Playing()->Actors().Status()->here;
    guest.Close();
    Until([&] {
        return host.InParty() && other.net.InParty() && host.Playing()->Tools().Roster().size() == 1 &&
               other.net.Playing()->Tools().Roster().size() == 1;
    });
    CHECK(host.Playing()->Tools().Roster().front().player == remaining);
    CHECK(other.net.Playing()->Tools().Roster().front().player == PlayerId{1});
}

TEST_CASE_METHOD(NamedParty, "Two successive guest renames reach the next save and the player's own file",
                 "[names][shared][records][transport][req:features/tools:R3][req:features/session:R2]")
{
    StartPair();
    const bool menu = GENERATE(false, true);
    const auto id = visitor.native.Current().id;
    for (const auto* name : {"Rinara", "Rinara Again"})
    {
        const auto before = visitor.native.progressReads;
        visitor.copies.raceMenu = menu;
        Name(visitor, name);
        if (menu)
        {
            now += 110;
            Step();
            CHECK_FALSE(Named());
            visitor.copies.raceMenu = false;
            ++visitor.native.revision;
        }
        // Form.SetName in the other path raises no event. Allow the 100 ms actor read.
        now += 110;
        const auto start = now;
        const auto player = guest.Playing()->Items().Status()->player;
        Until([&] {
            const auto current = host.Playing()->PlayingCharacter(player);
            return Named() && current && current->sheet && current->sheet->name == name &&
                   ManualSave(local) == SaveAction::Write;
        });
        const auto saved = local.native.archive.Open();
        REQUIRE(saved);
        const auto row = std::ranges::find(saved->characters, id, &Character::id);
        REQUIRE(row != saved->characters.end());
        REQUIRE(row->sheet);
        CHECK(row->sheet->name == name);
        REQUIRE(visitor.native.stored);
        REQUIRE(visitor.native.stored->sheet);
        CHECK(visitor.native.stored->sheet->name == name);
        CHECK(now - start < 60);
        now += 110;
        Step();
        CHECK(visitor.native.progressReads == before + 1);
    }
}

TEST_CASE_METHOD(NamedParty, "The host's race menu rename survives a guest leaving and rejoining",
                 "[names][shared][transport][req:features/tools:R3][req:general/arriving-later:R1]")
{
    StartPair();
    local.copies.raceMenu = true;
    Name(local, "Rinara");
    now += 110;
    Step();
    CHECK(guest.Playing()->Tools().Name(PlayerId{1}) == "Ana");
    local.copies.raceMenu = false;
    ++local.native.revision;
    Until([&] { return Named(); });
    visitor.play.Leave();
    visitor.native.frame.mainMenu = true;
    Until([&] { return visitor.play.Idle() && !host.HasGuests(); });
    visitor.native.frame.mainMenu = false;
    std::erase_if(accounts, [&](const auto& row) { return row.second == visitor.account; });
    Dial(visitor);
    Until([&] { return guest.Offer().has_value(); });
    const auto& offer = *guest.Offer();
    REQUIRE(offer.records.size() == 1);
    REQUIRE(guest.Choose({offer.world, offer.records.front()}));
    visitor.play.Selected();
    Until([&] { return Named(); });
    CHECK(guest.Playing()->Tools().Name(PlayerId{1}) == "Rinara");
    const auto rows = guest.Connections();
    REQUIRE(rows.size() == 1);
    CHECK(rows.front().name == "Rinara");
    CHECK(visitor.files.loads == 2);
}

TEST_CASE_METHOD(NamedParty, "Loading a different host character replaces both the party label and the copy",
                 "[names][transport][req:features/session:R3][req:general/arriving-later:R1]")
{
    StartPair();
    Prepare(local);
    Step();
    REQUIRE(host.Held());
    Name(local, "Loaded");
    local.native.nextWorld = WorldId{42};
    local.native.archive.Replace({});
    Loaded(local);
    Until([&] { return guest.InParty() && guest.Playing()->World() == WorldId{42} && Named(); });
    CHECK(guest.Playing()->Tools().Name(PlayerId{1}) == "Loaded");
    CHECK(visitor.files.loads == 2);
}

TEST_CASE_METHOD(NamedParty, "A silent rename waits out an inventory reader without losing the checkpoint",
                 "[names][records][transport][req:features/session:R2]")
{
    StartPair();
    const auto reads = visitor.native.progressReads;
    const auto writes = visitor.native.writes;
    visitor.items.reader = true;
    Name(visitor, "Rinara");
    now += 110;
    Step();
    CHECK(visitor.native.progressReads == reads);
    REQUIRE(visitor.native.stored);
    REQUIRE(visitor.native.stored->sheet);
    CHECK(visitor.native.stored->sheet->name == "Ben");

    // The reader skipped capture. The first free frame can try immediately.
    const bool refused = GENERATE(false, true);
    visitor.items.reader = false;
    visitor.native.readable = !refused;
    Step();
    REQUIRE(visitor.native.progressReads == reads + 1);
    if (refused)
    {
        CHECK(visitor.native.writes == writes);
        CHECK(visitor.native.stored->sheet->name == "Ben");
        visitor.native.readable = true;
        now += 248;
        Step(); // 249 ms after the failed read.
        CHECK(visitor.native.progressReads == reads + 1);
        Step();
        CHECK(visitor.native.progressReads == reads + 2);
    }
    REQUIRE(visitor.native.stored);
    REQUIRE(visitor.native.stored->sheet);
    CHECK(visitor.native.stored->sheet->name == "Rinara");
    now += 250;
    Step();
    CHECK(visitor.native.progressReads == reads + (refused ? 2 : 1));
    CHECK(visitor.native.writes == writes + 1);
}

TEST_CASE_METHOD(NamedParty, "A menu checkpoint between two identical name samples still sees a silent reversal",
                 "[names][records][transport][req:features/session:R2]")
{
    StartPair();
    now += 110;
    Step(); // The actor sampler just saw Ben.
    const auto before = visitor.native.progressReads;
    Name(visitor, "Rinara");
    ++visitor.native.revision;
    Step(); // Race menu closed before the next 100 ms actor read.
    REQUIRE(visitor.native.stored);
    REQUIRE(visitor.native.stored->sheet);
    REQUIRE(visitor.native.stored->sheet->name == "Rinara");
    Step();
    REQUIRE(visitor.native.progressReads == before + 1);

    const bool reverted = GENERATE(false, true);
    if (reverted)
        Name(visitor, "Ben");
    now += 110;
    Step();
    const auto& expected = visitor.copies.player->looks.name;
    CHECK(visitor.native.progressReads == before + (reverted ? 2 : 1));
    CHECK(visitor.native.stored->sheet->name == expected);
    const auto player = guest.Playing()->Items().Status()->player;
    Until([&] {
        const auto current = host.Playing()->PlayingCharacter(player);
        return current && current->sheet && current->sheet->name == expected && Named();
    });
}
