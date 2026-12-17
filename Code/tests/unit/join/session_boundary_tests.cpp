#include <catch2/catch.hpp>
#include <copy/rules/Population.h>
#include <join/rules/Capture.h>
#include <join/rules/CharacterMenu.h>
#include <join/rules/Connections.h>
#include <join/rules/Creation.h>
#include <join/rules/Friends.h>
#include <join/rules/LoadProof.h>
#include <join/rules/Lobby.h>
#include <join/rules/Personal.h>
#include <join/rules/Picker.h>
#include <join/rules/Play.h>
#include <join/rules/Progress.h>
#include <join/rules/Seats.h>
#include <join/rules/Travelers.h>
#include <join/rules/Visits.h>
#include <join/rules/WorldEntry.h>
#include <tools/rules/Difficulty.h>

using namespace Coop;

TEST_CASE("Host publication preserves the refusal and the private slot boundary", "[join][save]")
{
    const auto question = DecideHostSave(PlayerId{2}, true, SaveRequest::Save);
    CHECK(question.reason == SaveFailure::Question);
    CHECK(question.chooser == PlayerId{2});
    CHECK_FALSE(question.closeGift);
    CHECK_FALSE(DecideHostSave({}, {}, SaveRequest::Save).closeGift);
    CHECK(DecideHostSave({}, true, SaveRequest::Save).closeGift);
    CHECK(DecideSlot(false, false, true, false, true, true) == CaptureSlot::Bypass);
    CHECK(DecideSlot(false, false, true, false, true, false) == CaptureSlot::Check);
    CHECK(DecideSlot(false, true, true, false, true, true) == CaptureSlot::Block);
    const SaveKey key{WorldId{1}, ActionId{4}};
    CHECK_FALSE(CaptureSubmitted(key, false, {}));
    CHECK_FALSE(CaptureSubmitted(key, false, SaveKey{WorldId{1}, ActionId{5}}));
    CHECK(CaptureSubmitted(key, false, key) == EntryPhase::Refused);
    CHECK_FALSE(SamplePools(PlayerId{1}, PlayerId{1}, true, true, true));
    const auto ordinary = PlanSample(PlayerId{2}, PlayerId{1}, InventoryImage::Ordinary, false, nullptr);
    CHECK_FALSE(ordinary.position);
    CHECK(ordinary.heldDrop);
    const auto fresh = PlanSample(PlayerId{2}, PlayerId{1}, InventoryImage::Fresh, false, nullptr);
    CHECK(fresh.position);
    CHECK_FALSE(fresh.heldDrop);
}

TEST_CASE("Only a changed transfer restarts the guest budget", "[join]")
{
    GuestStatus guest{.connected = true, .selected = true, .world = WorldId{8}, .phase = EntryPhase::Transfer};
    CHECK(AdvanceGuest(guest, WorldId{8}, 10, 20).since == 10);
    CHECK(AdvanceGuest(guest, WorldId{7}, 10, 20).since == 20);
    guest.load = LoadResult::Loaded;
    CHECK_FALSE(AdvanceGuest(guest, WorldId{8}, 10, 20).since);
    guest.load = LoadResult::Playing;
    guest.waiting = true;
    CHECK_FALSE(AdvanceGuest(guest, WorldId{8}, 10, 20).since);
    CHECK(AdvanceJoin({}, WorldId{8}, false, 14999) == HostHandshake::Wait);
    CHECK(AdvanceJoin({}, WorldId{8}, false, 15000) == HostHandshake::Timeout);
    const PendingJoin join{42, WorldId{8}, true, true, 0};
    CHECK(AdvanceJoin(join, WorldId{8}, false, 1) == HostHandshake::Wait);
    CHECK(AdvanceJoin(join, WorldId{9}, false, 1) == HostHandshake::Offer);
    CHECK(AdmitChoice(false, true) == AdmissionResult::Queue);
    CHECK(AdmitChoice(true, false) == AdmissionResult::Busy);
    CHECK(AdmitChoice(true, true) == AdmissionResult::Attempt);
    CHECK(AdmitChoice(true, true, false) == AdmissionResult::Busy);
    CHECK(AdmitChoice(true, true, true) == AdmissionResult::Entered);
}

TEST_CASE("Seat availability and native load ownership survive recovery", "[join]")
{
    CHECK_FALSE(CanReceiveSeat(false, true, false, true));
    CHECK_FALSE(CanReceiveSeat(false, false, true, false));
    CHECK(CanReceiveSeat(false, false, true, true));
    CHECK_FALSE(CanReceiveSeat(true, false, true, true));
    CHECK(CanReceiveSeat(false, false, false, false));
    CHECK(SelectAdmission(true, true, false, true) == AdmissionPath::Wait);
    CHECK(SelectAdmission(true, true, false, false) == AdmissionPath::EnterAndInterruptRest);
    CHECK(SelectAdmission(true, true, true, false) == AdmissionPath::Refuse);
    CHECK(PlanArchive(ArchiveUse::Private).interruptGifts);
    CHECK_FALSE(PlanArchive(ArchiveUse::Private).foldSamples);
    CHECK(PlanArchive(ArchiveUse::Departure).foldSamples);
    CHECK_FALSE(PlanArchive(ArchiveUse::Ordinary).interruptGifts);
    CHECK_FALSE(StartSeat(CharacterId{1}, {.playing = true}, true, true, false, 5));
    CHECK_FALSE(StartSeat(CharacterId{1}, {.waiting = true}, true, true, false, 5));
    CHECK_FALSE(StartSeat(CharacterId{1}, {.visiting = true}, true, true, false, 5));
    CHECK(StartSeat(CharacterId{1}, {}, true, true, false, 5) == 5);
    CHECK(SelectSeatRequest(true, true, false) == SeatRequest::Offence);
    CHECK(SelectSeatRequest(true, false, true) == SeatRequest::Holder);
    CHECK(SelectSeatRequest(false, false, true) == SeatRequest::Ignore);
    CHECK(SelectSeatRequest(false, true, false) == SeatRequest::Ignore);
    CHECK(LeaveSeat(PlayerId{2}, PlayerId{1}, true, true) == SeatDeparture::Defer);
    CHECK(LeaveSeat(PlayerId{2}, PlayerId{1}, false, true) == SeatDeparture::Settle);
    CHECK(OnHostReload(VisitPath::Joining, false).alert);
    CHECK_FALSE(OnHostReload(VisitPath::Following, false).alert);
    CHECK(ReplacingWorld(true, LoadResult::Pending) == Replacement::Wait);
    CHECK(ReplacingWorld(true, LoadResult::Refused) == Replacement::Close);
    CHECK(AbandonOnClose(false, LoadResult::Reverting));
    CHECK_FALSE(ArmGuestLoot(false, LoadResult::Playing, LootWorld::Home));
    CHECK_FALSE(BeforeUpdate(false, true, true, true).ready);
    CHECK(AfterUpdate(true, WorldId{1}, WorldId{2}, false, LoadResult::Loaded).renew);
}

TEST_CASE("An installed guest starts tracking before readers allow progress", "[join]")
{
    const PlayFrame reading{.ready = true, .readingItems = true};
    CHECK(ProgressAtFrame(reading, true, true) == CaptureProgress::StartGuest);
    CHECK(ProgressAtFrame(reading, true, false) == CaptureProgress::WaitForItems);
    CHECK_FALSE(EnableInput(reading, true, true, true));
    CHECK_FALSE(RestorePicker(reading, true, true, true, false));
    CHECK(PlanQuit({GuestDeparture::Quit}, reading, false, false, true, true).warnIfMissing);
    CHECK(QuitAfterFlush(false, GuestDeparture::Quit, true) == AfterFlush::FinishGuest);
    CHECK(AfterBackupLoad(LoadResult::Reverting) == BackupReturn::Wait);
    CHECK(AfterBackupLoad(LoadResult::Failed) == BackupReturn::Warn);
    CHECK(PendingLobby(3, std::array<uint64_t, 2>{10, 17}) == 17);
}

TEST_CASE("Cancellation and stale callbacks cannot admit a new character", "[join][creation]")
{
    CHECK(BeginChoice(MenuPhase::Creating) == StartChoice::Cancel);
    CHECK_FALSE(EndChoice(MenuPhase::Cancelling, GuestDeparture::Quit));
    const auto exit = EndChoice(MenuPhase::Creating, GuestDeparture::LostHost);
    REQUIRE(exit);
    CHECK(exit->cancel);
    CHECK_FALSE(exit->clearReason);
    CHECK(AfterCreation(3, 4, true, true) == CreatedChoice::Ignore);
    CHECK(AfterCreation(3, 3, true, false) == CreatedChoice::Fail);
    CHECK_FALSE(SubmittedChoice(true, 3, 4).selected);
    CHECK_FALSE(FailedCreation(JoinReason::TimedOut).report);
    CHECK(AfterChoiceBackup(MenuResponse::Create, false, 3, 3, true).reason == JoinReason::CreationUnavailable);
    CHECK(AfterChoiceBackup(MenuResponse::Create, true, 3, 3, false).stop);
    CHECK(ObserveCreation(CreationStep::Dress, {}, false, true, 2, 10).since == 10);
    CHECK(ObserveCreation(CreationStep::Settle, {}, false, true, 2, 10).since == 2);
    CHECK(AfterCreationStep(CreationStep::EnterRoom, false).next == CreationStep::Closing);
    CHECK(AfterCreationStep(CreationStep::EnterRoom, true).displaced);
}

TEST_CASE("Unsubmitted world transfers are replaceable and submitted ones stay pinned", "[join]")
{
    const EntryWindow queued{false, LoadResult::Requested};
    const EntryWindow waiting{false, LoadResult::Pending};
    CHECK(queued.Paused());
    CHECK(queued.CanEnter(WorldId{2}, false));
    CHECK_FALSE(queued.CanEnter(WorldId{2}, true));
    CHECK_FALSE(waiting.CanEnter(WorldId{2}, false));
    const SaveKey key{WorldId{2}, ActionId{3}};
    CHECK(MatchLoad(LoadResult::Requested, key, {key, LoadResult::Loaded}) == LoadStep::Ignore);
    CHECK(MatchLoad(LoadResult::Pending, {}, {key, LoadResult::Loaded}) == LoadStep::Ignore);
    CHECK(MissingImage(true, false) == EntryPhase::MissingBase);
    CHECK(MissingImage(true, true) == EntryPhase::Failed);
    const EntryStatus entry{key, EntryPhase::Transfer, "announced"};
    CHECK(ReceiveStream(false, false, true, false, false, false, true, "stale", entry) == StreamUse::Ignore);
    CHECK(ReceiveStream(false, false, true, false, false, false, true, "announced", entry) == StreamUse::Current);
    CHECK_FALSE(ReportInstallation(InstallPhase::Finished, false));
    CHECK(ReportInstallation(InstallPhase::Failed, false)->depart);
}

TEST_CASE("A missing learned list fails installation before any talent timeout", "[join]")
{
    const auto missing = CheckLearning({}, false);
    CHECK(missing.phase == InstallPhase::Failed);
    CHECK(missing.problem == "Skyrim could not verify the selected perks and spells.");
    CHECK_FALSE(missing.timeout);
    CHECK(CheckLearning({}, true).problem == missing.problem);

    const TalentObservation pending{TalentStatus::Waiting, 42, "adding spell"};
    CHECK(CheckLearning(pending, false).phase == InstallPhase::Learning);
    const auto expired = CheckLearning(pending, true);
    CHECK(expired.phase == InstallPhase::Failed);
    REQUIRE(expired.timeout);
    CHECK(expired.timeout->form == pending.form);
    CHECK(expired.timeout->action == pending.action);
    CHECK(CheckLearning(TalentObservation{TalentStatus::Failed, 42}, false).timeout.has_value());
    CHECK(CheckLearning(TalentObservation{}, true).phase == InstallPhase::Dress);
}

TEST_CASE("Installation waits for equipment but tolerates a missed placement", "[join]")
{
    CHECK(CheckEquipment(EquipmentAccess::Busy, InstallPhase::Dress, false, true).step == OutfitStep::Wait);
    CHECK(CheckEquipment(EquipmentAccess::Observed, InstallPhase::Personal, false, false).step == OutfitStep::Fail);
    CHECK(AfterInventory(InstallPhase::Inventory, true, true) == InstallPhase::Personal);
    CHECK(AfterInventory(InstallPhase::Inventory, false, false) == InstallPhase::Finished);
    CHECK(PlaceGuest(true, true, true, 3, 2002, false) == GuestPlacementStep::Request);
    CHECK(PlaceGuest(true, true, true, 3, 2003, true) == GuestPlacementStep::Finish);
    CHECK(InstallTimeout(InstallPhase::Placement).phase == InstallPhase::Finished);
    CHECK(InstallTimeout(InstallPhase::Personal).phase == InstallPhase::Failed);
}

TEST_CASE("Backup recovery distinguishes a missing identity and a detached transfer", "[join]")
{
    CHECK(PlanBackup(false, false, false, LoadStatus::Missing) == BackupSource::Solo);
    CHECK(PlanBackup(false, false, true, LoadStatus::Present) == BackupSource::Refuse);
    CHECK(*BackupProof({}) == "Solo");
    CHECK(PlanReturn(LoadResult::Playing, false, 1, 2) == ReturnAction::Wait);
    CHECK(CompleteReturn(LoadResult::Loaded, false) == LoadResult::Failed);
    CHECK(CompleteReturn(LoadResult::Refused, false) == LoadResult::Refused);
    CHECK_FALSE(CanSubmitLoad(false, {}, false, true));
    CHECK(ReportLoad({}, LoadResult::Playing, LoadResult::Pending, false, false).backup);
    const SaveKey key{WorldId{2}, ActionId{3}};
    CHECK_FALSE(ReportLoad(key, LoadResult::Pending, LoadResult::Loaded, false, false).project);
    CHECK(ReportLoad(key, LoadResult::Pending, LoadResult::Loaded, true, false).project);
    CHECK(RecoverArchive(LoadResult::Loaded, kInterruptedWorldVersion));
}

TEST_CASE("A failed projection releases a visitor only after the host world is known", "[join]")
{
    CHECK(RefuseVisit(VisitPath::AwaitingWorld, EntryPhase::Failed).defer);
    CHECK_FALSE(RefuseVisit(VisitPath::AwaitingWorld, EntryPhase::TimedOut).defer);
    CHECK_FALSE(RefuseVisit(VisitPath::Following, EntryPhase::Failed).alert);
    CHECK(RefuseVisit(VisitPath::Joining, {}).alert);
    CHECK_FALSE(KeepFollower(VisitPath::Following, EntryPhase::Waiting, true));
    CHECK(KeepFollower(VisitPath::Following, EntryPhase::Waiting, false));
    const auto actor = SubjectId{1};
    const std::array reserved{ReservedActor{actor, true}};
    CHECK(ReserveActor(actor, true, false, reserved) == Reservation::Reject);
    CHECK(ReserveActor(actor, false, true, {}) == Reservation::Reject);
    CHECK(NextTransfer(VisitPath::Joining, true, 0, 1, 0, 0, false) == VisitTransfer::Failed);
    CHECK(NextTransfer(VisitPath::AwaitingWorld, false, 0, 1, 0, 0) == VisitTransfer::Wait);
    const SaveKey key{WorldId{3}, ActionId{1}};
    CHECK(CheckPickup(key, "record", {key}) == FileResult::Abort);
    CHECK(CheckPickup(key, "record", {}) == FileResult::Wait);
}

TEST_CASE("Ready guests share a single background piece each interval", "[join]")
{
    const auto due = ScheduleUpload(200, 200, 3);
    CHECK(due.turns == 3);
    CHECK(due.pieces == 1);
    CHECK(due.next == 325);
    CHECK(ScheduleUpload(324, due.next, 3).pieces == 0);
    CHECK(ScheduleUpload(325, due.next, 2).pieces == 1);
    const auto idle = ScheduleUpload(325, due.next, 0);
    CHECK(idle.pieces == 0);
    CHECK(idle.next == due.next);
}

TEST_CASE("A busy guest yields a background upload and retains the base", "[join]")
{
    const std::vector<std::string> held{"b"};
    const PlayerId host{1}, player{2};
    SaveAudience audience{{"a", "b"}};
    audience.Consider(host, host, &held);
    CHECK_FALSE(audience.offered);
    audience.Consider(player, host, &held);
    REQUIRE(audience.common.size() == 1);
    CHECK(audience.common.front() == "b");
    CHECK_FALSE(NeedsUpload(player, host, &held, "a", "save"));
    CHECK(NeedsUpload(player, host, &held, "b", "save"));
    CHECK_FALSE(NeedsUpload(player, host, &held, "", "b"));
    CHECK(ScheduleUpload(1, 2, 4).turns == 0);
    CHECK(ScheduleUpload(2, 2, 4).next == 127);
    CHECK(DecideUploadTurn(true, false) == UploadTurn::Defer);
    CHECK(DecideUploadTurn(false, true) == UploadTurn::Skip);
}

TEST_CASE("Steam membership, recovery and named invitations have distinct UI outcomes", "[join]")
{
    CHECK(MayInvite(RoomState::Hosting, 1, 2, 1));
    CHECK_FALSE(MayInvite(RoomState::Hosting, 1, 1, 1));
    CHECK(PlanTunnel(1, 2, 3, 3, true, false) == TunnelAction::OwnerChanged);
    CHECK(PlanTunnel(1, 2, 2, 2, false, false) == TunnelAction::Wait);
    CHECK_FALSE(AcceptRoute(RoomState::Hosting, 1, 1, 2, 3));
    CHECK_FALSE(ResolveInvite(1, "missing", nullptr).problem.empty());
    CHECK(NextInvite(0, RoomState::Creating) == SendInvite::Wait);
    CHECK(NextInvite(0, RoomState::Hosting) == SendInvite::Overlay);
    CHECK(NextInvite(2, RoomState::Hosting) == SendInvite::Direct);
    CHECK(EndedReason(JoinReason::None, JoinReason::None, "problem") == JoinReason::Ended);
    CHECK_FALSE(ShowParty({}, false, true, false).picker);
    CHECK(ShowParty({}, false, true, true).picker);
}

TEST_CASE("A new character starts with just the removable starter outfit and any gold", "[join][creation]")
{
    const auto outfit = CreationOutfit();
    REQUIRE(outfit.clear);
    Bag items;
    for (const auto base : outfit.garments)
    {
        StackKey garment{ItemId{base}};
        garment.worn = true;
        items[garment] = 1;
    }
    items[StackKey{kGold}] = 15;
    CHECK(outfit.Matches(items));
    items[StackKey{ItemId{99}}] = 1;
    CHECK_FALSE(outfit.Matches(items));
    const NameEvent name{123, true};
    CHECK(name.Completes(123));
    CHECK_FALSE(name.Completes(124));
    CHECK(NameEvent::Named(true, 0));
    CHECK_FALSE(NameEvent::Named(false, 0));
}

TEST_CASE("An effect list must survive the complete recast", "[join]")
{
    const std::array effects{Personal::SpellEffect{0, 1, 0}, Personal::SpellEffect{18, 1, 4}};
    CHECK(Personal::CarrySpell(std::span(effects).first(1)));
    CHECK_FALSE(Personal::CarrySpell(effects));
    CHECK_FALSE(Personal::CarrySpell({}));
    CHECK(MenuSignals::Closed(ProgressMenu::Gift).bag);
    CHECK_FALSE(MenuSignals::Closed(ProgressMenu::Gift).progress);
    CHECK_FALSE(MenuSignals::Closed(ProgressMenu::Book).bag);
    CHECK(MenuSignals::Closed(ProgressMenu::Container).progress);
    CHECK(ProgressProjection(true, false, true) == ProgressRead::Unavailable);
    CHECK(ProgressProjection(false, false, false) == ProgressRead::Full);
    CHECK_FALSE(StepCopyMovement(true, true));
    CHECK(BlockLocalSimulation(ActorMode::Hidden));
    const DifficultyUpdate previous{WorldId{1}, 2};
    CHECK(SyncDifficulty(previous, WorldId{1}, false, 2, {}, true).refuse);
    CHECK_FALSE(SyncDifficulty(previous, WorldId{2}, false, 2, {}, true).refuse);
}

TEST_CASE("Only a playable character fills the last slot of the host catalogue", "[join][pick]")
{
    const CharacterLabel label{CharacterId{1}, "Mara", 17};
    CHECK_FALSE(ListCharacter(254, label).full);
    CHECK_FALSE(ListCharacter(255, {}).full);
    const auto last = ListCharacter(255, label);
    CHECK(last.full);
    CHECK(last.label == label);
    CHECK_FALSE(ListCharacter(256, label).label);
}
