#include <Messages/BodyMessages.h>
#include <fake/BodyGames.h>

using namespace Coop;
using namespace Coop::Tests;
namespace
{
void SendBodyRequest(const Game& aHost, PlayerId aPlayer, const RequestMessage& aRequest)
{
    Session remote(world, aPlayer, ana);
    remote.Send(aRequest);
    for (auto& packet : remote.Outgoing())
        aHost.Bind(aPlayer).Receive(std::move(packet.bytes));
}
} // namespace

TEST_CASE_METHOD(BodyGames, "Only a real contact source and a matching player's current life can start motion",
                 "[Physics][physics][mover]")
{
    auto sample = away.native.At().sample;
    sample.tick = 101;
    BodyEdit edit{BodyChange::Touch, first, sample};
    SendBodyRequest(host, ben, MessageFrom<RequestBodyEdit>(edit));
    edit.player = second;
    edit.change = BodyChange::Wake;
    SendBodyRequest(host, ben, MessageFrom<RequestBodyEdit>(edit));
    edit.change = BodyChange::Spread;
    edit.source = saucer;
    edit.sourceAction = ActionId{37};
    SendBodyRequest(host, ben, MessageFrom<RequestBodyEdit>(edit));
    edit.change = BodyChange::Touch;
    edit.sample.parts.push_back({});
    SendBodyRequest(host, ben, MessageFrom<RequestBodyEdit>(edit));
    Frame(4);
    CHECK_FALSE(host.Physics().Current(bucket));
    away.native.At().touched = true;
    Frame(6);
    const auto accepted = home.Track();
    auto fake = accepted.latest;
    fake.tick += 500;
    fake.parts[0].position.x = 999;
    JoinObserver();
    SendBodyRequest(host, cy, MessageFrom<RequestBodySample>(fake));
    fake.action = ActionId{};
    SendBodyRequest(host, ben, MessageFrom<RequestBodySample>(fake));
    Frame(3);
    CHECK(home.Track().latest.parts == accepted.latest.parts);
}

TEST_CASE_METHOD(BodyGames, "The mouse springs cannot own both an item and a corpse", "[Physics][physics][corpse-drag]")
{
    Fall(true);
    const bool dragFirst = GENERATE(true, false);
    if (dragFirst)
    {
        away.native.At(fallen).held = true;
        Frame(6);
        REQUIRE(home.Track(fallen).dragger == second);
    }
    REQUIRE(away.items.TryGrab(bucket.subject));
    Frame(6);
    if (dragFirst)
    {
        CHECK_FALSE(away.items.held);
        CHECK(home.Track(fallen).dragger == second);
    }
    else
    {
        REQUIRE(away.items.held);
        away.native.At(fallen).held = true;
        Frame(6);
        CHECK(away.native.releases == 1);
        CHECK(home.Track(fallen).dragger == ActorLife{});
        CHECK(away.items.held);
    }
}
