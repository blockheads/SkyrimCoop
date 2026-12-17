#include <array>
#include <catch2/catch.hpp>
#include <join/rules/CharacterMenu.h>

using namespace Coop;

TEST_CASE("Only retryable picker refusals expire with a character offer", "[join][pick][req:features/session:R6]")
{
    CHECK(ExpiresWithOffer(JoinReason::Refused));
    CHECK(ExpiresWithOffer(JoinReason::CreationUnavailable));
    for (const auto reason : {JoinReason::None, JoinReason::CreationFailed, JoinReason::LostConnection,
                              JoinReason::HostLeft, JoinReason::TimedOut})
        CHECK_FALSE(ExpiresWithOffer(reason));
}

TEST_CASE("Menu decisions apply only to the offered revision and visible source",
          "[join][pick][req:features/session:R2]")
{
    const std::array rows{PickRow{{CharacterId{3}, "Mara", 17}, CharacterSourceRow::Current}};
    JoinFacts facts{.room = RoomState::Connected, .hasOffer = true, .inGame = true, .rows = rows, .revision = 4};
    const auto panel = DescribeJoin(facts);
    const auto pick = DecideJoinAction(panel, 4, 0);
    const auto create = DecideJoinAction(panel, 4, 1);
    const auto back = DecideJoinAction(panel, 4, {});
    CHECK(DecideMenuResponse(pick, facts) == MenuResponse::Select);
    CHECK(DecideMenuResponse(create, facts) == MenuResponse::Create);
    CHECK(DecideMenuResponse(back, facts) == MenuResponse::Stop);
    facts.inGame = false;
    CHECK(DecideMenuResponse(create, facts) == MenuResponse::Create);
    auto wrong = pick;
    wrong.character->source = CharacterSourceRow::Local;
    CHECK(DecideMenuResponse(wrong, facts) == MenuResponse::Ignore);
    auto unstamped = pick;
    unstamped.revision.reset();
    CHECK(DecideMenuResponse(unstamped, facts) == MenuResponse::Ignore);
    ++facts.revision;
    for (const auto& old : {pick, create, back})
        CHECK(DecideMenuResponse(old, facts) == MenuResponse::Ignore);
    facts.reason = JoinReason::CreationUnavailable;
    const auto dismiss = DecideJoinAction(DescribeJoin(facts), facts.revision, {});
    CHECK(DecideMenuResponse(dismiss, facts) == MenuResponse::Resume);
    facts.hasOffer = false;
    CHECK(DecideMenuResponse(dismiss, facts) == MenuResponse::Dismiss);
}

TEST_CASE("A choice protects only the solo world still being played", "[join][pick][req:features/session:R2]")
{
    const auto response = GENERATE(MenuResponse::Select, MenuResponse::Create);
    const bool create = response == MenuResponse::Create;
    const bool backup = GENERATE(false, true);
    MenuStatus status{.inGame = true, .hasBackup = backup};

    const auto solo = PrepareChoice(response, status, false);
    CHECK(solo.save);
    CHECK(solo.forget == backup);
    CHECK(solo.create == create);

    status.invalidRecords = true;
    const auto invalid = PrepareChoice(response, status, false);
    CHECK(invalid.stop);
    CHECK_FALSE((invalid.save || invalid.forget));
    CHECK(invalid.reason == (create ? JoinReason::CreationUnavailable : JoinReason::Refused));
    CHECK(invalid.warning.contains("party record"));

    // The creation room must never displace the player's original solo backup.
    status.invalidRecords = GENERATE(false, true);
    const auto created = PrepareChoice(response, status, true);
    CHECK_FALSE((created.stop || created.forget || created.save));
    CHECK(created.create == create);

    const auto menu = PrepareChoice(response, {.mainMenu = true, .hasBackup = backup}, false);
    CHECK(menu.forget == backup);
    CHECK_FALSE((menu.stop || menu.save));
    CHECK(menu.create == create);
}

TEST_CASE("Only a missing preview waiting on an inventory reader retries after the menu closes",
          "[join][picker-input][req:features/session:R2][req:features/session:R6]")
{
    MenuStatus status{.inGame = true, .readingItems = true};
    CHECK_FALSE(RetryCurrent(status, true, JoinReason::None));
    status.readingItems = false;
    CHECK_FALSE(RetryCurrent(status, false, JoinReason::None));
    CHECK_FALSE(RetryCurrent(status, true, JoinReason::Refused));
    CHECK(RetryCurrent(status, true, JoinReason::None));
    CHECK_FALSE(RetryCurrent({.mainMenu = true}, true, JoinReason::None));
}

TEST_CASE("The picker times out only while waiting for a game or menu outside a load",
          "[join][pick][req:features/session:R6]")
{
    using enum MenuPhase;
    MenuStatus status{.inGame = true};
    CHECK(DecideOffer(Waiting, status, false, false, false) == OfferStep::None);
    CHECK(DecideOffer(Waiting, status, true, false, false) == OfferStep::Offer);
    CHECK(DecideOffer(Choosing, status, true, true, true) == OfferStep::None);
    CHECK(DecideOffer(Choosing, status, true, false, false) == OfferStep::Offer);
    CHECK(DecideOffer(Choosing, status, false, false, false) == OfferStep::Clear);
    CHECK(DecideOffer(Sent, status, true, false, false) == OfferStep::Offer);
    CHECK(DecideOffer(Sent, {.hasGame = true}, false, false, false) == OfferStep::Retire);
    CHECK(DecideOffer(Creating, status, true, false, false) == OfferStep::CancelCreation);
    CHECK(DecideOffer(Creating, status, false, false, false) == OfferStep::LostHost);
    status.loading = true;
    CHECK(DecideOffer(Choosing, status, true, true, false) == OfferStep::WaitForLoad);
    CHECK(DecideOffer(Waiting, status, true, false, true) == OfferStep::WaitForLoad);
    CHECK(DecideOffer(Creating, status, true, true, true) == OfferStep::Pump);
    CHECK(DecideOffer(Cancelling, status, false, false, true) == OfferStep::Pump);
    status = {};
    CHECK(DecideOffer(Waiting, status, true, false, false) == OfferStep::WaitForReady);
    CHECK(DecideOffer(Waiting, status, true, false, true) == OfferStep::TimedOut);
    status.mainMenu = true;
    CHECK(DecideOffer(Waiting, status, true, false, false) == OfferStep::Offer);
}
