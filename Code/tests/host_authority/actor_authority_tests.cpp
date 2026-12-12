#include <Messages/CopyMessages.h>
#include <fake/ActorGames.h>
#include <fake/ArrivalPackets.h>
#include <fake/FightGames.h>
#include <limits>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE("Only the host declares NPCs and each player reports just their admitted life",
          "[Characters][copies][req:general/same-on-every-game:R4]")
{
    ActorGames p;
    REQUIRE_FALSE(p.host.Join(cy, {first}));
    p.guest.Actors().Report(Dressed(first));
    p.guest.Actors().Report(Dressed(guard));
    p.guest.Actors().Report(Dressed({second.actor, LifeId{17}}));
    p.host.Actors().Report(Dressed(second));
    auto corrupt = Dressed(second);
    corrupt.state.alpha = std::numeric_limits<float>::quiet_NaN();
    p.guest.Actors().Report(corrupt);
    p.Settle();
    CHECK(p.home.actors.empty());
    CHECK(p.away.actors.empty());
    p.host.Actors().Report(Dressed(guard));
    p.guest.Actors().Report(Dressed(second));
    p.Settle();
    p.guest.Actors().RetireNpc(guard);
    p.host.Actors().RetireNpc(second);
    p.Settle();
    CHECK(p.away.actors.contains(guard.actor));
    CHECK(p.home.actors.contains(second.actor));
    const auto old = p.host.Bind(ben);
    p.guest.Actors().Report(Dressed(second));
    const auto input = p.guest.Outgoing();
    REQUIRE(input.size() == 1);
    old.Receive(input.front().bytes);
    p.host.Leave(ben);
    old.Receive(input.front().bytes);
    p.Settle();
    CHECK(p.home.actors.empty());
    CHECK_FALSE(p.host.Actors().Status()->actors.contains(second.actor));
}

TEST_CASE("A package refresh addresses one current NPC and only the requesting guest", "[copies][records][ai]")
{
    Session session(world, ana, ana);
    HostActors actors(session);
    for (const auto& [player, body] : {std::pair{ana, first}, std::pair{ben, second}, std::pair{cy, third}})
    {
        REQUIRE(session.Admit(player));
        actors.Join(player, body, true);
    }
    auto report = Dressed(guard);
    report.state.package = 0x5c84b;
    CHECK_FALSE(actors.OnRequest(ana, MessageFrom<RequestActorReport>(report)));
    CHECK_FALSE(actors.OnRequest(ana, MessageFrom<RequestActorReport>(Dressed(first))));
    static_cast<void>(session.Outgoing());
    CHECK_FALSE(actors.OnRequest(ben, MessageFrom<RequestNpcRefresh>(first)));
    CHECK_FALSE(actors.OnRequest(ben, MessageFrom<RequestNpcRefresh>({guard.actor, LifeId{1}})));
    CHECK_FALSE(actors.OnRequest(ben, MessageFrom<RequestNpcRefresh>(guard)));
    const auto packets = session.Outgoing();
    REQUIRE(packets.size() == 1);
    CHECK(packets.front().destination == ben);
    const auto message = ReadNotice(packets.front());
    const auto* current = MessageAs<NotifyActorRecord>(*message);
    REQUIRE(current);
    CHECK(current->actor == report);
    REQUIRE(actors.OnRequest(ana, MessageFrom<RequestRetireActor>({guard})) == guard);
    static_cast<void>(session.Outgoing());
    CHECK_FALSE(actors.OnRequest(ben, MessageFrom<RequestNpcRefresh>(guard)));
    CHECK(session.Outgoing().empty());
}

TEST_CASE_METHOD(FightGames, "A late player inherits only the owner's level, fortified pools and faction ranks",
                 "[copies][values][factions][req:general/arriving-later:R1][req:features/tools:R3]")
{
    auto mage = Dressed(first);
    mage.state.level = 32;
    mage.state.magicka = {175, 30, 205};
    host.Actors().Report(mage);
    const Attribute carry{300, 0, 45, -5};
    home.actors.SetValue(0x14, 32, carry);
    home.actors.factions[0x14] = {{0x1234, 2}};
    home.actors.factionChanges.insert(0x14);
    Frames();

    // A missing level in a later reading must not erase the last known level.
    mage.state.level = 0;
    host.Actors().Report(mage);
    Frames();
    auto forged = mage;
    forged.state.level = 99;
    forged.state.magicka = {175, 900, 1075};
    Session sender(world, ben, ana);
    sender.Send(MessageFrom<RequestActorReport>(forged));
    sender.Send(MessageFrom<RequestAttributes>({first, {{32, {900}}}}));
    sender.Send(MessageFrom<RequestActorFactions>({first, {}}));
    for (auto& packet : sender.Outgoing())
        host.Bind(ben).Receive(std::move(packet.bytes));
    Frames();

    JoinThird();
    for (const auto* side : {&guest, &other})
    {
        const auto& copy = side->actors.actors.at(first.actor);
        CHECK(copy.state.magicka == mage.state.magicka);
        CHECK(side->actors.values.at(first.actor).at(32) == carry);
        CHECK(side->actors.factions.at(copy.key.form) == home.actors.factions.at(0x14));
        const auto roster = side->game.Tools().Roster();
        REQUIRE_FALSE(roster.empty());
        CHECK(roster.front().player == ana);
        CHECK(roster.front().level == 32);
    }
}
