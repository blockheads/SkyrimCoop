#include <Messages/StealthMessages.h>
#include <fake/FightGames.h>
#include <stealth/HostStealth.h>
#include <stealth/rules/Detection.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE("Eye readings are private, change driven, and cleared once when the guest unloads", "[HostAuthority][Eye]")
{
    Session session(world, ana, ana);
    REQUIRE(session.Admit(ana));
    REQUIRE(session.Admit(ben));
    REQUIRE(session.Admit(cy));
    HostStealth host(session);
    host.Report(ben, second, {});
    CHECK(session.Outgoing().empty());
    Detection seen{{{guard, 31, true}}};
    host.Report(ben, second, seen);
    auto packets = session.Outgoing();
    REQUIRE(packets.size() == 1);
    CHECK(packets.front().destination == ben);
    CHECK(packets.front().reliable);
    seen.witnesses.front().level = 33;
    host.Report(ben, second, seen);
    CHECK(session.Outgoing().empty());
    seen.witnesses.front().level = -4;
    host.Report(ben, second, seen);
    CHECK(session.Outgoing().size() == 1);
    seen.stealth = 0.f;
    host.Report(ben, second, seen);
    CHECK(session.Outgoing().size() == 1);
    host.Report(ben, second, {});
    host.Report(ben, second, {});
    CHECK(session.Outgoing().size() == 1);
    host.Report(ben, second, seen);
    CHECK(session.Outgoing().size() == 1);
}

TEST_CASE("Only the current owner can supply the senses of a living player", "[HostAuthority][Eye]")
{
    const ActorFacts player{second, ben, true, true};
    const Exposure own{second, 100, 20, 1.f};
    CHECK(AcceptExposure(ben, own, player));
    CHECK_FALSE(AcceptExposure(cy, own, player));
    CHECK_FALSE(AcceptExposure(ben, own, {{second.actor, LifeId{2}}, ben, true, true}));
    CHECK_FALSE(AcceptExposure(ben, own, {second, ben, true, false}));
    CHECK_FALSE(AcceptExposure(ben, own, {second, ben, false, true}));
}

TEST_CASE("Only the current writer's new light can overtake a reliable noise change", "[HostAuthority][Eye]")
{
    Session session(world, ana, ana);
    HostStealth host(session);
    const ActorFacts current{second, ben, true, true};
    const Exposure loud{second, 100, 20, 1.f};
    host.ExposureOf(ben, loud, current, 10);
    host.Light(cy, second, current, 20, 80);
    host.Light(ben, {second.actor, LifeId{2}}, current, 20, 80);
    CHECK(host.Players().at(second.actor) == loud);
    host.Light(ben, second, current, 30, 42);
    host.Light(ben, second, current, 24, 15);
    host.ExposureOf(ben, {second, 0, 15, .5f}, current, 25);
    CHECK(host.Players().at(second.actor) == Exposure{second, 0, 42, .5f});
    host.ExposureOf(ben, {second, 0, 8, .5f}, current, 40);
    host.Light(ben, second, current, 39, 20);
    CHECK(host.Players().at(second.actor).light == 8);
    host.Retire(second);
    CHECK(host.Players().empty());
}
