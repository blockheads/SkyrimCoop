#include <Messages/PairMessages.h>
#include <fake/PairGames.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
void Send(const Game& aHost, PlayerId aSender, const RequestMessage& aMessage)
{
    Session remote(world, aSender, ana);
    remote.Send(aMessage);
    for (auto& packet : remote.Outgoing())
        aHost.Bind(aSender).Receive(std::move(packet.bytes));
}
} // namespace

TEST_CASE_METHOD(PairGames, "A pair request cannot borrow another owner, life or spent swing", "[kill-move][holds]")
{
    Send(host, cy, MessageFrom<RequestPair>(Swing()));
    Send(host, ben, MessageFrom<RequestPair>(Swing({second.actor, LifeId{42}})));
    Send(host, ben, MessageFrom<RequestPair>(Swing(second, {guard.actor, LifeId{50}})));
    Frame(2);
    CHECK_FALSE(home.Input()->Protected(guard));
    Send(host, ben, MessageFrom<RequestPair>(Swing()));
    Frame(2);
    CHECK_FALSE(home.Input()->Protected(guard));
    const auto active = Begin(guest, Swing(second, guard, 2));
    REQUIRE(home.Input()->Protected(guard));
    const PairStep exit{active.pair, second, guard, 2, PairPhase::Retired};
    Send(host, cy, MessageFrom<RequestPairStep>(exit));
    Send(host, ben, MessageFrom<RequestPairStep>({active.pair, second, guard, 1, PairPhase::Retired}));
    Frame(3);
    CHECK(home.Input()->Protected(guard));
    guest.Input()->Ended(active);
    Frame(6);
    CHECK_FALSE(home.Input()->Protected(guard));
    const auto next = Begin(guest, Swing(second, guard, 3));
    CHECK(next.pair != active.pair);
    Send(host, ben, MessageFrom<RequestPairStep>(exit));
    Frame(3);
    CHECK(home.Input()->Protected(guard));
}

TEST_CASE_METHOD(PairGames, "Only the confirmed starter of this pair can end this life and supply its fall",
                 "[kill-move][authority]")
{
    REQUIRE(guest.game.SelectPair(Swing()));
    Frame();
    const auto active = guest.Active();
    const Blow forged{active.pair, second, guard, {guard, {}, 911, {hall, 909}}};
    // Arrives before the starter's native result, even though the grant already exists.
    Send(host, ben, MessageFrom<RequestBlow>(forged));
    Frame(4);
    CHECK_FALSE(Dead(guard));
    Send(host, cy, MessageFrom<RequestBlow>(forged));
    Send(host, ben, MessageFrom<RequestBlow>({active.pair, third, guard, forged.fall}));
    Send(host, ben, MessageFrom<RequestBlow>({active.pair, second, {guard.actor, LifeId{3}}, forged.fall}));
    Send(host, ben, MessageFrom<RequestBlow>({active.pair, second, guard, {bay, {}, 917, {hall}}}));
    Send(host, ben, MessageFrom<RequestBlow>({ActionId{809}, second, guard, forged.fall}));
    Frame(4);
    CHECK_FALSE(Dead(guard));
    CHECK_FALSE(host.Movement().Current(guard.actor));
    CHECK(guest.native.awards.empty());

    const auto completed = guest.Execute(guest.Queue(active));
    Frame(5);
    REQUIRE(Dead(guard));
    REQUIRE(host.Movement().Current(guard.actor));
    const auto fall = *host.Movement().Current(guard.actor);
    CHECK(fall.writer == ben);
    CHECK(fall.latest.place == completed.place);
    Send(host, ben, MessageFrom<RequestBlow>(forged));
    Send(host, cy, MessageFrom<RequestBodyDrag>({guard, second, fall.latest.action}));
    Send(host, ben, MessageFrom<RequestBodyDrag>({guard, second, active.pair}));
    Frame(4);
    CHECK(*host.Movement().Current(guard.actor) == fall);
    CHECK(guest.native.awards.size() == 1);
    CHECK(observer.native.awards.empty());
    CHECK(home.native.deaths.size() == 1);
}
