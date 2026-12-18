#include <Messages/ObjectMessages.h>
#include <Messages/TravelMessages.h>
#include <Wire/Archive.h>
#include <Wire/Buffer.h>
#include <fake/TravelGames.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
void Request(const Game& aHost, PlayerId aSender, const TravelRequest& aRequest)
{
    Session sender(world, aSender, ana);
    sender.Send(MessageFrom<PartyTravelRequest>(aRequest));
    for (const auto& packet : sender.Outgoing())
        aHost.Bind(aSender).Receive(packet.bytes);
}
} // namespace

TEST_CASE_METHOD(TravelGames, "Only a current player life can lead and a queued number is spent once",
                 "[travel][authority][req:features/travel:R1]")
{
    Request(host, ben, {first, TravelEvent::Door, 1, {}, cave});
    Request(host, ben, {{second.actor, LifeId{1}}, TravelEvent::Door, 2, {}, cave});
    Request(host, ben, {second, TravelEvent::Door, 3, ActionId{1}, cave});
    Frames(6);
    Together(inn);
    CHECK(home.native.follows.empty());
    away.native.queue = QueuedMove{jail};
    Frames(10);
    Together(jail);
    Request(host, ben, {second, TravelEvent::Door, 1, {}, cave});
    Request(host, ben, {second, TravelEvent::Forced, 1, {}, cave});
    Frames(6);
    Together(jail);
    CHECK(home.native.follows.size() == 1);
    host.Leave(ben);
    Request(host, ben, {second, TravelEvent::Door, 4, {}, cave});
    Frames(6);
    CHECK(home.native.Here() == jail);
}

TEST_CASE_METHOD(TravelGames, "Only the leader's matching arrival can correct a trip",
                 "[travel][authority][req:features/travel:R3]")
{
    away.native.loading = true;
    away.native.queue = QueuedMove{jail};
    Frames(10);
    REQUIRE_FALSE(home.native.signals.empty());
    const auto action = home.native.signals.back().trip;
    Request(host, ben, {second, TravelEvent::Arrived, 99, action, cave});
    Request(host, ben, {second, TravelEvent::Arrived, 1, ActionId{1}, cave});
    Request(host, cy, {second, TravelEvent::Arrived, 1, action, cave});
    Frames(5);
    CHECK(home.native.Here() == jail);
    auto at = jail;
    at.place.yaw = 2.4f;
    away.native.landing = at;
    away.native.loading = false;
    Frames(10);
    Together(at);
    Request(host, ben, {second, TravelEvent::Arrived, 1, action, cave});
    Frames(5);
    Together(at);
}

TEST_CASE_METHOD(TravelGames, "The host cannot approve a fast travel on behalf of a silent player",
                 "[travel][authority][req:features/travel:R1]")
{
    // Keep Cy connected but never dispatch its check.
    away.native.markers[73] = cave;
    away.native.queue = QueuedMove{{}, 73};
    for (unsigned i = 0; i < 12; ++i)
    {
        for (auto& packet : guest.Outgoing())
            host.Bind(ben).Receive(std::move(packet.bytes));
        home.Frame(++now);
        for (auto& packet : host.Outgoing())
            if (packet.destination == ben)
                guest.Bind(ana).Receive(std::move(packet.bytes));
        away.Frame(now);
    }
    REQUIRE(away.native.checks == 1);
    CHECK(home.native.Here() == inn);
    CHECK(away.native.Here() == inn);
    SECTION("Disconnecting removes the pending vote")
    {
        host.Leave(cy);
        Frames(12);
        CHECK(home.native.Here() == cave);
        CHECK(away.native.Here() == cave);
    }
    SECTION("A timeout refuses the request")
    {
        now += 10000;
        Frames(10);
        Together(inn);
        CHECK(away.native.cancelled == 1);
    }
}

TEST_CASE("A replaced native target cannot use the approval for a previous marker", "[travel][authority]")
{
    TravelGate gate;
    const QueuedMove one{{}, 41}, two{{}, 42};
    const auto firstPass = gate.Before(one);
    CHECK(firstPass.step == TravelGate::Step::Wait);
    REQUIRE(gate.Drain().queued);
    CHECK(gate.Before(one).number == firstPass.number);
    CHECK_FALSE(gate.Drain().queued);
    const auto current = gate.Before(two);
    CHECK(current.number > firstPass.number);
    gate.Release(firstPass.number, TravelGate::Step::Run, ActionId{7});
    CHECK(gate.Before(two).step == TravelGate::Step::Wait);
    gate.Release(current.number, TravelGate::Step::Cancel);
    CHECK(gate.Before(two).step == TravelGate::Step::Cancel);
    CHECK_FALSE(gate.Drain().queued);
    const auto follow = gate.Following({jail}, ActionId{8});
    const auto pass = gate.Before({jail});
    REQUIRE(pass.following);
    CHECK(pass.number == follow);
    CHECK(pass.step == TravelGate::Step::Run);
    gate.Moved(pass);
    const auto events = gate.Drain();
    REQUIRE(events.arrived);
    CHECK(events.arrived->trip == ActionId{8});
    CHECK_FALSE(gate.Drain().arrived);
    CHECK(gate.Before({jail}).step == TravelGate::Step::Wait);
    gate.Retire();
    gate.Moved(pass);
    CHECK_FALSE(gate.Drain().arrived);
    CHECK(gate.Before({jail}).step == TravelGate::Step::Cancel);
    CHECK(gate.Before({cave}).step == TravelGate::Step::Wait);
}

TEST_CASE_METHOD(TravelGames, "Only the host's own clear of temp effects reaches the party",
                 "[travel][world][visual][authority][req:general/same-on-every-game:R2]")
{
    // A guest's Game.ClearTempEffects stays on its game; the clear's notice has no request form.
    guest.Objects().Inputs()->Visual({.stop = true, .clear = true});
    CHECK(guest.Objects().Inputs()->Drain().empty());
    // Session::Send takes only requests: forge the notice's bytes as the host would write them.
    Wire::Buffer buffer;
    Wire::Buffer::Writer writer(&buffer);
    Wire::Write(writer, world);
    MessageFrom<NotifyWorldVisual>(WorldVisual{.stop = true}).Serialize(writer);
    const auto forged = buffer.ToString(writer.Size());
    host.Bind(ben).Receive(forged);
    Frames(10);
    for (const auto* side : {&home, &away, &other})
        CHECK(side->objects.clears == 0);
    // The same bytes from the host are a clear.
    guest.Bind(ana).Receive(forged);
    Frames(2);
    CHECK(away.objects.clears == 1);
    host.Objects().Inputs()->Visual({.stop = true, .clear = true});
    Frames(10);
    CHECK(away.objects.clears == 2);
    CHECK(other.objects.clears == 1);
    CHECK(home.objects.clears == 0);
}
