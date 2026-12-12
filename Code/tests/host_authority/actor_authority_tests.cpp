#include <Messages/CopyMessages.h>
#include <fake/ActorGames.h>
#include <fake/ArrivalPackets.h>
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
