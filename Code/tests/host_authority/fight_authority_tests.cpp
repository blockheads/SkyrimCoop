#include <Messages/FightMessages.h>
#include <fake/FightGames.h>
#include <fake/RideGames.h>
using namespace Coop;
using namespace Coop::Tests;

namespace
{
void SubmitFight(const Game& aHost, const RequestMessage& aMessage, WorldId aWorld = world)
{
    Session remote(aWorld, ben, ana);
    remote.Send(aMessage);
    for (auto& packet : remote.Outgoing())
        aHost.Bind(ben).Receive(std::move(packet.bytes));
}
} // namespace

TEST_CASE_METHOD(FightGames, "A guest cannot borrow an attacker or deliver the same strike twice", "[Combat]")
{
    const Strike hit{second, guard, 20, .4f, 22};
    SubmitFight(host, MessageFrom<RequestStrike>({first, guard, 50, 0, 20}));
    SubmitFight(host, MessageFrom<RequestStrike>({second, {guard.actor, LifeId{8}}, 50, 0, 21}));
    SubmitFight(host, MessageFrom<RequestStrike>(hit), WorldId{9});
    Frames();
    CHECK(home.native.hits.empty());
    SubmitFight(host, MessageFrom<RequestStrike>(hit));
    SubmitFight(host, MessageFrom<RequestStrike>(hit));
    Frames();
    CHECK(home.native.hits == std::vector{hit});
}

TEST_CASE_METHOD(FightGames, "A guest cannot author an NPC group or turn a player against a player", "[Combat]")
{
    SubmitFight(host, MessageFrom<RequestFight>({guard, 1, 7, first, {first}}));
    SubmitFight(host, MessageFrom<RequestFight>({second, 1, 7, first, {first}}));
    Frames();
    CHECK_FALSE(host.InCombat(ana));
    CHECK(home.native.copies.at(second.actor).enemies.empty());
    CHECK(home.native.enemies.empty());
    CHECK_FALSE(guest.native.Dot(guard, first));
}

TEST_CASE_METHOD(RideGames, "A passenger's strike cannot target the driver even with separate boarding actions",
                 "[Combat][mounts][passengers]")
{
    Drive(cyGame);
    JoinSeat(benGame);
    REQUIRE(home.Ride().passengers.at(ben).boarding != home.HorseAt().ride);
    const auto reachesDriver = [&](uint64_t aSequence) {
        SubmitFight(host, MessageFrom<RequestStrike>({second, third, 7, 0, aSequence}));
        host.UpdateAt(now++);
        Session inbox(world, cy, ana);
        for (auto& packet : host.Outgoing())
            if (packet.destination == cy)
                inbox.Bind(ana).Receive(std::move(packet.bytes));
        for (const auto& delivery : inbox.Drain())
            if (delivery.notice && MessageAs<NotifyStrike>(*delivery.notice))
                return true;
        return false;
    };
    CHECK_FALSE(reachesDriver(1));
    benGame.Dismount();
    Frame(5);
    CHECK_FALSE(reachesDriver(1));
    CHECK(reachesDriver(2));
}
