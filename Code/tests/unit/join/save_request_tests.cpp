#include <SaveInvocation.h>
#include <catch2/catch.hpp>
#include <core/Posted.h>
#include <join/SavePublication.h>
#include <join/rules/SaveRequests.h>
#include <memory>
#include <string>
#include <string_view>

using namespace Coop;

TEST_CASE("A loaded save keeps its character and uses the next save's flag except at id zero",
          "[save][save-identity][req:features/session:R2][req:features/session:R3]")
{
    const bool filenameModded = GENERATE(false, true);
    const bool gameModded = GENERATE(false, true);
    const SaveIdentity loaded{0xBADF00Du, filenameModded};
    CHECK(IdentityForSave(loaded, gameModded) == SaveIdentity{loaded.id, gameModded});
    const SaveIdentity debug{0, filenameModded};
    CHECK(IdentityForSave(debug, gameModded) == debug);
}

TEST_CASE("Returning from a private load requires id zero and the exact safe backup pair",
          "[save][save-identity][req:features/session:R4]")
{
    const SaveIdentity saved{42, true};
    CHECK(CanRestoreIdentity({0, false}, saved, true));
    CHECK_FALSE(CanRestoreIdentity({0, true}, saved, false));
    CHECK_FALSE(CanRestoreIdentity({43, false}, saved, true));
    CHECK_FALSE(CanRestoreIdentity(saved, saved, true));
    CHECK(CanRestoreIdentity({0, true}, {0, false}, true));
    CHECK(CanRestoreIdentity({0, false}, {0, true}, false));
}

TEST_CASE("Only an explicit write can dismiss the gift picker", "[save][gift-menu][req:features/dialogue:R5]")
{
    for (const auto request : {SaveRequest::Save, SaveRequest::Console, SaveRequest::Quicksave})
        CHECK(MayCloseGift(request));
    for (const auto request : {SaveRequest::Autosave, SaveRequest::QueueAutosave, SaveRequest::QueueQuicksave,
                               SaveRequest::Load, SaveRequest::QueuedLoad, SaveRequest::Private})
        CHECK_FALSE(MayCloseGift(request));
    CHECK_FALSE(MayCloseGift({}));
}

TEST_CASE("One autosave warning belongs to the visit across changing worlds", "[save][req:features/session:R3]")
{
    SavePublication gate;
    for (int visit = 0; visit < 2; ++visit)
    {
        gate.Begin(SaveMode::Guest, 0);
        CHECK_FALSE(gate.Refusal(SaveRequest::Autosave, SaveFailure::GuestSave).notice.empty());
        for (const auto world : {1u, 2u})
        {
            gate.Begin(SaveMode::Guest, world);
            CHECK(gate.Refusal(SaveRequest::QueueAutosave, SaveFailure::GuestSave).notice.empty());
            CHECK_FALSE(gate.Refusal(SaveRequest::Save, SaveFailure::GuestSave).notice.empty());
        }
        gate.Begin(SaveMode::Solo, 0);
    }
}

TEST_CASE("Solo forwards even console saves, and guests refuse direct and queued requests",
          "[save][load][req:features/session:R3]")
{
    for (const auto request :
         {SaveRequest::Save, SaveRequest::Console, SaveRequest::Autosave, SaveRequest::Quicksave,
          SaveRequest::QueueAutosave, SaveRequest::QueueQuicksave, SaveRequest::Load, SaveRequest::QueuedLoad,
          SaveRequest::Journal})
    {
        CHECK(DecideSaveRequest(request, {}) == SaveAction::Forward);
        CHECK(DecideSaveRequest(request, {SaveMode::Guest, 1}) == SaveAction::Refuse);
    }
}

TEST_CASE("A host permits native queueing but needs this boundary's records at the actual save",
          "[save][load][req:features/session:R3]")
{
    SaveAccess host{SaveMode::Host, 7};
    for (const auto request :
         {SaveRequest::QueueAutosave, SaveRequest::QueueQuicksave, SaveRequest::Load, SaveRequest::QueuedLoad})
        CHECK(DecideSaveRequest(request, host) == SaveAction::Forward);

    for (const auto request : {SaveRequest::Save, SaveRequest::Quicksave, SaveRequest::Autosave})
    {
        host.records.reset();
        CHECK(DecideSaveRequest(request, host) == SaveAction::Refuse);
        host.records = std::make_shared<const std::string>();
        CHECK(DecideSaveRequest(request, host) == SaveAction::Refuse);
        host.records = std::make_shared<const std::string>("party");
        CHECK(DecideSaveRequest(request, host) == SaveAction::Write);
    }
}

TEST_CASE("A new boundary closes the previous save and a late capture cannot replace a guest",
          "[save][req:features/session:R3]")
{
    SavePublication saves;
    CHECK(saves.Read()->mode == SaveMode::Solo);
    const auto first = saves.Begin(SaveMode::Host, 7);
    const auto pinned = saves.Publish(first, std::make_shared<const std::string>("first"));
    REQUIRE(pinned);
    CHECK(pinned == saves.Read());
    REQUIRE(pinned->records);
    CHECK_FALSE(saves.Publish(pinned, std::make_shared<const std::string>("duplicate")));
    CHECK(saves.Read() == pinned);
    CHECK(DecideSaveRequest(SaveRequest::Autosave, *pinned) == SaveAction::Write);

    const auto next = saves.Begin(SaveMode::Host, 7);
    CHECK(DecideSaveRequest(SaveRequest::Quicksave, *saves.Read()) == SaveAction::Refuse);
    CHECK_FALSE(saves.Publish(first, std::make_shared<const std::string>("late")));
    CHECK(*pinned->records == "first");
    const auto latest = saves.Begin(SaveMode::Host, 7);
    CHECK_FALSE(saves.Publish(next, std::make_shared<const std::string>("earlier frame")));
    CHECK_FALSE(saves.Publish(latest, std::make_shared<const std::string>("")));
    const auto guest = saves.Begin(SaveMode::Guest, 8);
    CHECK_FALSE(saves.Publish(latest, std::make_shared<const std::string>("old world")));
    CHECK_FALSE(saves.Publish(guest, std::make_shared<const std::string>("guest")));
    CHECK(saves.Read() == guest);
    CHECK(DecideSaveRequest(SaveRequest::Save, *saves.Read()) == SaveAction::Refuse);
}

TEST_CASE("Destructive preparation withdraws host records before the next frame",
          "[save][save-freeze][req:features/session:R3]")
{
    SavePublication saves;
    const auto bytes = std::make_shared<const std::string>("party");
    const auto solo = saves.Read();
    saves.PreparingLoad();
    CHECK(saves.Read() == solo);
    const auto guest = saves.Begin(SaveMode::Guest, 7);
    saves.PreparingLoad();
    CHECK(saves.Read() == guest);

    const auto host = saves.Begin(SaveMode::Host, 7);
    const auto ready = saves.Publish(host, bytes);
    REQUIRE(ready);
    saves.PreparingLoad();
    CHECK(saves.Read()->mode == SaveMode::Host);
    CHECK_FALSE(saves.Read()->records);
    CHECK_FALSE(saves.Publish(saves.Read(), bytes));
    CHECK(DecideSaveRequest(SaveRequest::Save, *saves.Read()) == SaveAction::Refuse);
    CHECK(DecideSaveRequest(SaveRequest::Console, *saves.Read(), 7) == SaveAction::Cancel);
    CHECK(ready->records == bytes);
    const auto replacement = saves.Begin(SaveMode::Host, 8);
    CHECK(saves.Publish(replacement, bytes));
}

TEST_CASE("A private capture needs no ordinary save publication and only reports through the join",
          "[save][save-freeze][req:features/session:R1][req:features/session:R3]")
{
    for (const auto mode : {SaveMode::Solo, SaveMode::Host})
        CHECK(DecideSaveRequest(SaveRequest::Private, {mode, 23}) == SaveAction::Write);
    CHECK(DecideSaveRequest(SaveRequest::Private, {SaveMode::Guest, 23}) == SaveAction::Cancel);
    for (const auto reason : {SaveFailure::Interrupted, SaveFailure::NativeFailed, SaveFailure::Busy,
                              SaveFailure::CleaningUp, SaveFailure::Question, SaveFailure::NotReady})
    {
        const auto message = ExplainRefusal(SaveRequest::Private, reason, false);
        CHECK(message.notice.empty());
        CHECK_FALSE(message.clearFade);
    }
}

TEST_CASE("An interrupted write warns even after an earlier refused autosave", "[save-freeze][req:features/session:R3]")
{
    const auto message = ExplainRefusal(SaveRequest::Autosave, SaveFailure::Interrupted, true);
    CHECK(message.notice.find("Save again") != std::string::npos);
    CHECK_FALSE(message.clearFade);
}

TEST_CASE("A UI job posts one owned save request and preserves a generated name",
          "[save][journal-save][req:features/session:R3]")
{
    Posted<Hooks::DeferredSave> pending;
    char name[] = "before";
    pending.Post({9, Hooks::SaveCall::Console, {nullptr, 2, 5, name}});
    pending.Post({9, Hooks::SaveCall::Journal, {nullptr, 2, 0, nullptr}});
    pending.Post({9, Hooks::SaveCall::Journal, {nullptr, 2, 0, name, 123}});
    name[0] = 'X';
    const auto batch = pending.Drain();
    REQUIRE(batch.size() == 3);
    CHECK(pending.Drain().empty());
    const auto console = batch[0].Replay(nullptr);
    REQUIRE(console.name);
    CHECK(std::string_view(console.name) == "before");
    CHECK(console.outputStats == 5);
    CHECK(batch[1].call == Hooks::SaveCall::Journal);
    CHECK(batch[1].Replay(nullptr).name == nullptr);
    const auto replacement = batch[2].Replay(nullptr);
    CHECK(replacement.overwriteTime == 123);
    REQUIRE(replacement.name);
    CHECK(std::string_view(replacement.name) == "before");
}

TEST_CASE("Journal replay checks the current host publication before a write or overwrite",
          "[save][journal-save][req:features/session:R3]")
{
    SaveAccess host{SaveMode::Host, 7};
    CHECK(DecideSaveRequest(SaveRequest::Journal, host) == SaveAction::Defer);
    CHECK(DecideSaveRequest(SaveRequest::Journal, host, 7) == SaveAction::Refuse);
    host.records = std::make_shared<const std::string>("ready");
    CHECK(DecideSaveRequest(SaveRequest::Journal, host, 7) == SaveAction::Write);
    CHECK(DecideSaveRequest(SaveRequest::Journal, host, 8) == SaveAction::Cancel);
    CHECK(DecideSaveRequest(SaveRequest::Journal, {}, 7) == SaveAction::Cancel);
    CHECK(DecideSaveRequest(SaveRequest::Journal, {SaveMode::Guest, 7}, 7) == SaveAction::Cancel);
    CHECK(DecideSaveRequest(SaveRequest::Journal, {}) == SaveAction::Forward);
    CHECK(MayCloseGift(SaveRequest::Journal));
}

TEST_CASE("A deferred console save needs a fresh host publication in the same world",
          "[save][req:features/session:R3]")
{
    SaveAccess host{SaveMode::Host, 7, std::make_shared<const std::string>("first")};
    CHECK(DecideSaveRequest(SaveRequest::Console, host) == SaveAction::Defer);
    const auto queued = host.world;
    host.records.reset();
    CHECK(DecideSaveRequest(SaveRequest::Console, host, queued) == SaveAction::Refuse);
    host.records = std::make_shared<const std::string>("second");
    CHECK(DecideSaveRequest(SaveRequest::Console, host, queued) == SaveAction::Write);
    for (const auto request : {SaveRequest::Save, SaveRequest::Autosave, SaveRequest::Quicksave})
        CHECK(DecideSaveRequest(request, host, queued) == SaveAction::Cancel);
    ++host.world;
    CHECK(DecideSaveRequest(SaveRequest::Console, host, queued) == SaveAction::Cancel);
    CHECK(DecideSaveRequest(SaveRequest::Console, {}, queued) == SaveAction::Cancel);
    CHECK(DecideSaveRequest(SaveRequest::Console, {SaveMode::Guest, queued}, queued) == SaveAction::Cancel);
}

TEST_CASE("Both roles quiet repeated autosave refusals and still explain manual and quick saves",
          "[save][req:features/session:R3]")
{
    for (const auto mode : {SaveMode::Guest, SaveMode::Host})
    {
        const auto reason = DeniedSave(SaveRequest::Autosave, mode);
        CHECK(reason == (mode == SaveMode::Guest ? SaveFailure::GuestSave : SaveFailure::NotReady));
        const auto first = ExplainRefusal(SaveRequest::Autosave, reason, false);
        CHECK_FALSE(first.clearFade);
        CHECK_FALSE(first.notice.empty());
        CHECK(ExplainRefusal(SaveRequest::Autosave, reason, true).notice.empty());
        CHECK(ExplainRefusal(SaveRequest::QueueAutosave, reason, true).notice.empty());
        CHECK(ExplainRefusal(SaveRequest::Save, reason, true).notice == first.notice);
        CHECK(ExplainRefusal(SaveRequest::Quicksave, reason, true).notice == first.notice);
    }
    const auto queued = ExplainRefusal(SaveRequest::QueueAutosave, SaveFailure::GuestSave, false);
    CHECK(queued.notice.starts_with("Only the host saves"));
    CHECK(DeniedSave(SaveRequest::QueueQuicksave, SaveMode::Guest) == SaveFailure::GuestSave);
    CHECK_FALSE(ExplainRefusal(SaveRequest::Console, SaveFailure::NotReady, true).notice.empty());
}

TEST_CASE("Refusals during a write explain the failure even after a quiet autosave", "[save][req:features/session:R3]")
{
    const auto cleanup = ExplainRefusal(SaveRequest::Save, SaveFailure::CleaningUp, false);
    CHECK(cleanup.notice.find("Close menus") != std::string_view::npos);
    for (const auto reason : {SaveFailure::Busy, SaveFailure::NativeFailed, SaveFailure::RecordFailed,
                              SaveFailure::MissingRecord, SaveFailure::CleaningUp})
    {
        CHECK(ExplainRefusal(SaveRequest::Autosave, reason, true).notice.empty());
        const auto journal = ExplainRefusal(SaveRequest::Save, reason, true);
        CHECK_FALSE(journal.notice.empty());
        CHECK_FALSE(journal.clearFade);
    }
}

TEST_CASE("Only a refused direct load can leave the Journal's fade", "[load][req:features/session:R3]")
{
    const auto reason = DeniedSave(SaveRequest::Load, SaveMode::Guest);
    CHECK(reason == SaveFailure::GuestLoad);
    CHECK(DeniedSave(SaveRequest::QueuedLoad, SaveMode::Guest) == reason);
    const auto direct = ExplainRefusal(SaveRequest::Load, reason, true);
    CHECK(direct.clearFade);
    CHECK(direct.notice.starts_with("Only the host loads"));
    const auto queued = ExplainRefusal(SaveRequest::QueuedLoad, reason, true);
    CHECK_FALSE(queued.clearFade);
    CHECK(queued.notice == direct.notice);
}

TEST_CASE("A required record needs a positive synchronous SKSE result as well as native success",
          "[save][req:features/session:R3]")
{
    for (const bool required : {false, true})
    {
        CHECK(DecideSaveResult(false, required, {}) == SaveFailure::NativeFailed);
        CHECK(DecideSaveResult(false, required, true) == SaveFailure::NativeFailed);
        CHECK(DecideSaveResult(false, required, false) == SaveFailure::RecordFailed);
        CHECK(DecideSaveResult(true, required, false) == SaveFailure::RecordFailed);
        CHECK(DecideSaveResult(true, required, true) == SaveFailure::None);
    }
    CHECK(DecideSaveResult(true, true, {}) == SaveFailure::MissingRecord);
    CHECK(DecideSaveResult(true, false, {}) == SaveFailure::None);
}

TEST_CASE("A guest stays protected through departure and answers as solo at Finished",
          "[session-exit][req:features/session:R3][req:features/session:R4][req:features/session:R5]")
{
    for (const auto cause : {GuestDeparture::LostHost, GuestDeparture::Quit, GuestDeparture::FailedArrival})
    {
        ExitFacts facts{.loading = true, .mainMenu = true};
        const auto pending = DecideGuestExit(cause, facts);
        CHECK(pending.step == ExitStep::Wait);
        CHECK_FALSE(pending.reason.empty());
        facts = {};
        CHECK(DecideGuestExit(cause, facts).step == ExitStep::ReturnToMenu);
        facts.attempts = 1;
        const auto waiting = DecideGuestExit(cause, facts);
        CHECK(waiting.step == ExitStep::Wait);
        CHECK(DecideSaveRequest(SaveRequest::QueuedLoad, {waiting.Mode()}) == SaveAction::Refuse);
        facts.mainMenu = true;
        const auto done = DecideGuestExit(cause, facts);
        CHECK(done.step == ExitStep::Finished);
        CHECK(done.reason == pending.reason);
        CHECK(done.Mode() == SaveMode::Solo);
        CHECK(DecideSaveRequest(SaveRequest::QueuedLoad, {done.Mode()}) == SaveAction::Forward);
        CHECK(DecideSaveRequest(SaveRequest::Console, {done.Mode()}) == SaveAction::Forward);
    }
}

TEST_CASE("A missed fade gets one retry and a late menu still finishes", "[session-exit][req:features/session:R4]")
{
    constexpr auto cause = GuestDeparture::LostHost;
    ExitFacts facts{.attempts = 1, .elapsedMs = 4999};
    CHECK(DecideGuestExit(cause, facts).step == ExitStep::Wait);
    ++facts.elapsedMs;
    facts.loading = true;
    CHECK(DecideGuestExit(cause, facts).step == ExitStep::Wait);
    facts.loading = false;
    CHECK(DecideGuestExit(cause, facts).step == ExitStep::ReturnToMenu);
    facts.attempts = 2;
    facts.elapsedMs = 0;
    CHECK(DecideGuestExit(cause, facts).step == ExitStep::Wait);
    facts.elapsedMs = 5000;
    const auto stalled = DecideGuestExit(cause, facts);
    CHECK(stalled.step == ExitStep::Stalled);
    CHECK(stalled.Mode() == SaveMode::Guest);
    facts.mainMenu = true;
    CHECK(DecideGuestExit(cause, facts).step == ExitStep::Finished);
}

TEST_CASE("Quitting through Skyrim needs no second fade", "[session-exit][req:features/session:R4]")
{
    CHECK(DecideGuestExit(GuestDeparture::None, {}).step == ExitStep::Playing);
    const auto quit = DecideGuestExit(GuestDeparture::None, {.mainMenu = true});
    CHECK(quit.step == ExitStep::Finished);
    CHECK_FALSE(quit.reason.empty());
}
