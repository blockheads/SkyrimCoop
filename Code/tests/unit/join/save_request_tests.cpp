#include <catch2/catch.hpp>
#include <join/rules/SaveRequests.h>

using namespace Coop;

TEST_CASE("Host and solo requests keep Skyrim's normal save and load choices",
          "[save][load][req:features/session:R3]")
{
    for (auto request : {SaveRequest::Save, SaveRequest::Autosave, SaveRequest::Load, SaveRequest::QueuedLoad})
    {
        const auto answer = DecideSaveRequest(request, false, true);
        CHECK(answer.allowed);
        CHECK_FALSE(answer.clearFade);
        CHECK(answer.notice.empty());
    }
}

TEST_CASE("Every guest save is refused and only repeated autosaves are quiet", "[save][req:features/session:R3]")
{
    const auto first = DecideSaveRequest(SaveRequest::Autosave, true, false);
    CHECK_FALSE(first.allowed);
    CHECK_FALSE(first.clearFade);
    CHECK(first.notice.starts_with("Only the host saves"));

    const auto again = DecideSaveRequest(SaveRequest::Autosave, true, true);
    CHECK_FALSE(again.allowed);
    CHECK(again.notice.empty());
    const auto manual = DecideSaveRequest(SaveRequest::Save, true, true);
    CHECK_FALSE(manual.allowed);
    CHECK(manual.notice == first.notice);
}

TEST_CASE("The guest cannot open a file through a direct or queued load", "[load][req:features/session:R3]")
{
    const auto direct = DecideSaveRequest(SaveRequest::Load, true, true);
    CHECK_FALSE(direct.allowed);
    CHECK(direct.clearFade);
    CHECK(direct.notice.starts_with("Only the host loads"));
    const auto queued = DecideSaveRequest(SaveRequest::QueuedLoad, true, true);
    CHECK_FALSE(queued.allowed);
    CHECK_FALSE(queued.clearFade);
    CHECK(queued.notice == direct.notice);
}

TEST_CASE("Leaving a guest world waits for the transfer, submits one fade and observes the menu",
          "[session-exit][req:features/session:R3][req:features/session:R4][req:features/session:R5]")
{
    for (auto cause : {GuestDeparture::LostHost, GuestDeparture::Quit, GuestDeparture::FailedArrival})
    {
        ExitFacts facts{.loading = true, .mainMenu = true};
        const auto pending = DecideGuestExit(cause, facts);
        CHECK(pending.step == ExitStep::Wait);
        CHECK_FALSE(pending.reason.empty());
        facts = {};
        CHECK(DecideGuestExit(cause, facts).step == ExitStep::ReturnToMenu);
        facts.requested = true;
        CHECK(DecideGuestExit(cause, facts).step == ExitStep::Wait);
        facts.mainMenu = true;
        const auto done = DecideGuestExit(cause, facts);
        CHECK(done.step == ExitStep::Finished);
        CHECK(done.reason == pending.reason);
    }
}

TEST_CASE("Quitting through Skyrim needs no second fade", "[session-exit][req:features/session:R4]")
{
    CHECK(DecideGuestExit(GuestDeparture::None, {}).step == ExitStep::Playing);
    const auto quit = DecideGuestExit(GuestDeparture::None, {.mainMenu = true});
    CHECK(quit.step == ExitStep::Finished);
    CHECK_FALSE(quit.reason.empty());
}
