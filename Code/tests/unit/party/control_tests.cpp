#include <catch2/catch.hpp>
#include <crime/rules/Settlement.h>
#include <dialogue/rules/Participation.h>
#include <holders/rules/Access.h>
#include <party/rules/Activities.h>
#include <party/rules/Actors.h>
#include <party/rules/Control.h>
#include <travel/rules/Permissions.h>
#include <world/rules/Visuals.h>

using namespace Coop;

TEST_CASE("A spectator can answer forced dialogue without creating a new ride or transfer", "[party]")
{
    const PlayerControl fallen{true, false, true};
    CHECK(DeliverVote(fallen, true, DialogueAction::Force));
    CHECK_FALSE(DeliverVote(fallen, true, DialogueAction::Talk));
    CHECK_FALSE(fallen.Ride(true));
    CHECK(fallen.Ride(false));
    CHECK(fallen.Pickup(false) == PickupQueue::Keep);
    CHECK(fallen.Pickup(true) == PickupQueue::Drain);
    CHECK_FALSE(CanTransferStack(LootWorld::Guest, fallen.Control(), 2, 2, true));
    CHECK_FALSE(CanTransferStack(LootWorld::Guest, true, 2, 3, true));
    CHECK(CanTransferStack(LootWorld::Guest, true, 2, 2, true));
    CHECK_FALSE(RequestHolderList(LootWorld::Guest, 2, true));
    CHECK(LootOnLoad(LootWorld::Joining) == LootWorld::Guest);
    CHECK_FALSE(RelayVisual(true, false, true, false, true));
    CHECK_FALSE(PlanTalk(true, true, false).drain);
    CHECK(PlanTalk(true, false).drain);
    CHECK_FALSE(ReceiveNotices(true).world);
    CHECK_FALSE(PlanFrameActions(true, true).captureActors);
}

TEST_CASE("Actor reports separate ownership from death consequences", "[party]")
{
    const PlayerId player{2};
    const ActorLife body{SubjectId{3}, LifeId{4}};
    const ActorRole role{body, player, true, false};
    ActorReport report{.body = body};
    report.state.dead = true;
    const ActorRecord record{player, true, report};
    CHECK(AfterReport(player, report, &role, &record).pools);
    CHECK_FALSE(AfterReport(PlayerId{3}, report, &role, &record).pools);
    CHECK(AfterReport(player, report, &role, &record).stopActivities);
    report.body.life = LifeId{5};
    CHECK_FALSE(AfterReport(player, report, &role, &record).pools);
    CHECK_FALSE(AfterReport(player, report, &role, &record).stopActivities);
    const ActorFacts actor{body, player, true, true};
    CHECK(AfterDeath(actor, false).fall == player);
    CHECK_FALSE(AfterDeath(actor, true).stopPair);
    CHECK_FALSE(CanTalk(actor, report.body));
    CHECK_FALSE(CanClaimTogether(actor, {{SubjectId{5}, LifeId{1}}, {}, false, true}, {}, {}, {}));
    CHECK_FALSE(PartyCombat(false, true));
    CHECK_FALSE(CanViewBodies(false));
    CHECK(RetireHorseGraph(&role, nullptr));
    CHECK(ContactActor(actor, {}).owner == PlayerId{});
}

TEST_CASE("Travel, training and sentence choices use the current player", "[party]")
{
    const PlayerId player{2};
    const ActorLife body{SubjectId{3}, LifeId{4}};
    const ActorRole role{body, player, true};
    CHECK_FALSE(AcceptGuestMove({WorldId{1}, player, body}, WorldId{2}, true, &role));
    CHECK(ReviewTravel(player, {body, TravelEvent::Fast}, &role, false) == TravelReview::CheckCombat);
    CHECK(ReviewTravel(player, {body, TravelEvent::Checked}, &role, false) == TravelReview::Observe);
    CHECK_FALSE(StartTrip(true).endConversation);
    CHECK(PlanTuition(true, 0, nullptr) == TuitionStep::Ignore);
    CHECK(PlanTuition(true, 1, nullptr) == TuitionStep::RereadGold);
    CHECK(PayFineFirst(PlayerId{1}, player, true) == player);
    CHECK(PayFineFirst(PlayerId{1}, player, false) == PlayerId{1});
    const int32_t held = 2;
    CHECK(ReturnConfiscation({}, {}, 5, &held).count == 2);
}
