#include <Messages/BodyMessages.h>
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
    REQUIRE(guest.Pick(Swing()));
    Frame(2);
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
    OtherClipsEnd(guest, active.pair);
    Frame(5);
    REQUIRE(Dead(guard));
    REQUIRE(host.Movement().Current(guard.actor));
    CHECK(host.Movement().Current(guard.actor)->writer == ben);
    CHECK(host.Movement().Current(guard.actor)->latest.place == completed.place);

    guest.bones.Add(fallen, completed.place.x, BodyPhase::Dead).sample.root = completed.place;
    Frame(4);
    REQUIRE(host.Physics().Current(fallen));
    // Only the injected packets can change the track during the rejection checks.
    guest.bones.unloaded.insert(fallen);
    const auto bones = *host.Physics().Current(fallen);
    REQUIRE(host.Movement().Current(guard.actor));
    const auto fall = *host.Movement().Current(guard.actor);
    REQUIRE(bones.writer == ben);
    REQUIRE(bones.latest.action == fall.latest.action);
    REQUIRE_FALSE(bones.resting);
    CHECK(fall.writer == ben);
    CHECK(fall.latest.place == completed.place);
    Send(host, ben, MessageFrom<RequestBlow>(forged));
    BodyEdit drag{BodyChange::Drag, second, bones.latest};
    Send(host, cy, MessageFrom<RequestBodyEdit>(drag));
    drag.sample.action = active.pair;
    Send(host, ben, MessageFrom<RequestBodyEdit>(drag));
    Frame(4);
    REQUIRE(host.Physics().Current(fallen));
    CHECK(*host.Physics().Current(fallen) == bones);
    REQUIRE(host.Movement().Current(guard.actor));
    CHECK(*host.Movement().Current(guard.actor) == fall);
    CHECK(guest.native.awards.size() == 1);
    CHECK(observer.native.awards.empty());
    CHECK(home.native.deaths.size() == 1);
}

TEST_CASE_METHOD(PairGames, "A guest cannot grant itself a frozen, summoned or missing host NPC",
                 "[kill-move][authority][req:features/kill-moves:R2]")
{
    Session session(world, ana, ana);
    Activities roles;
    KillMoves local(session, first, &home.native);
    HostPairs pairs(session, roles, local);
    const ActorFacts attacker{second, ben, true, true};
    const ActorFacts victim{guard, ana, false, true};
    auto& npc = home.native.eligibility.at(guard.actor);
    REQUIRE(guest.native.Eligibility(guard)->processMe);
    SECTION("The host stopped processing the victim")
    {
        npc.processMe = false;
    }
    SECTION("A player's summon")
    {
        npc.playerSummon = true;
    }
    SECTION("The host lost the registration")
    {
        home.native.actors.erase(guard.actor);
    }
    SECTION("The host has already observed death")
    {
        home.native.At(guard).dead = true;
    }
    SECTION("A load withdrew the worker view")
    {
        local.Callbacks()->Detach();
    }
    pairs.Select(ben, Swing(), attacker, victim);
    CHECK(pairs.Settled());
    CHECK_FALSE(roles.Use(second));
    CHECK_FALSE(roles.Use(guard));
    CHECK_FALSE(local.Callbacks()->Protected(guard));
    CHECK(home.native.calls.empty());
}

TEST_CASE_METHOD(PairGames, "The host protects at the grant and reconciles a confirmed victim on cancellation once",
                 "[kill-move][authority][req:features/kill-moves:R1]")
{
    Session session(world, ana, ana);
    Activities roles;
    KillMoves local(session, first, &home.native);
    HostPairs pairs(session, roles, local);
    ActorFacts attacker{second, ben, true, true};
    ActorFacts victim{guard, ana, false, true};
    pairs.Select(ben, Swing(), attacker, victim);
    attacker.use = roles.Use(second);
    victim.use = roles.Use(guard);
    REQUIRE(attacker.use);
    REQUIRE(victim.use);
    CHECK(attacker.use->action == victim.use->action);
    CHECK_FALSE(pairs.Settled());
    CHECK_FALSE(local.Settled());
    CHECK(local.Callbacks()->Protected(guard));
    CHECK_FALSE(local.Callbacks()->Protected(second));
    CHECK(home.native.calls.empty());

    const PairStep cancel{victim.use->action, second, guard, 1, PairPhase::Retired};
    CHECK_FALSE(pairs.Confirm(ben, victim));
    CHECK_FALSE(pairs.Step(cy, cancel, attacker, victim));
    CHECK_FALSE(pairs.Settled());
    SECTION("No owner's confirmation")
    {
        CHECK_FALSE(pairs.Step(ben, cancel, attacker, victim));
    }
    SECTION("Confirmed death without an accepted blow")
    {
        REQUIRE(pairs.Confirm(ana, victim));
        CHECK(pairs.Step(ben, cancel, attacker, victim) == guard);
    }
    SECTION("Already accepted")
    {
        REQUIRE(pairs.Confirm(ana, victim));
        victim.alive = false;
        CHECK_FALSE(pairs.Step(ben, cancel, attacker, victim));
    }
    CHECK(pairs.Settled());
    CHECK_FALSE(roles.Use(second));
    CHECK_FALSE(roles.Use(guard));
    CHECK_FALSE(pairs.Step(ben, cancel, attacker, victim));
    CHECK_FALSE(pairs.Gone(second));
    CHECK(home.native.awards.empty());
}

TEST_CASE_METHOD(PairGames, "A new observer sees the playing pair and its release when the victim disappears",
                 "[kill-move][holds][req:features/kill-moves:R1][req:general/arriving-later:R1]")
{
    const auto attack = Swing();
    const auto started = Begin(guest, attack);
    REQUIRE(home.Input()->Protected(guard));

    constexpr PlayerId late{4};
    REQUIRE(host.Join(late, {{SubjectId{44}, LifeId{1}}}));
    host.Actors().RetireNpc(guard);
    host.UpdateAt(now);

    Session viewer(world, late, ana);
    for (auto& packet : host.Outgoing())
        if (packet.destination == late)
            viewer.Bind(ana).Receive(std::move(packet.bytes));
    std::vector<Pair> changes;
    for (const auto& event : viewer.Drain())
        if (event.notice)
            if (const auto* pair = MessageAs<NotifyPair>(*event.notice))
                changes.push_back(*pair);

    REQUIRE(changes.size() == 2);
    CHECK(changes.front().id == started.pair);
    CHECK(changes.front().starter == ben);
    CHECK(changes.front().attack == attack);
    CHECK(changes.front().phase == PairPhase::Playing);
    CHECK(changes.front().layout.partner == guest.native.At(guard).place);
    CHECK(changes.back().id == started.pair);
    CHECK(changes.back().phase == PairPhase::Retired);

    host.BetweenFrames();
    host.UpdateAt(now + 33);
    host.BetweenFrames();
    CHECK_FALSE(home.Input()->Protected(guard));
}
