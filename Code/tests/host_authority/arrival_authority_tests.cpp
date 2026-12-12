#include <Messages/ArrivalMessages.h>
#include <Messages/InventoryMessages.h>
#include <fake/SaveGames.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(SaveGames, "An arrival cannot acknowledge another image or attach gameplay to its acknowledgement",
                 "[join][save-sync]")
{
    REQUIRE(host.Enter(ben, brought));
    Frame();
    PickUp();
    Frame();
    REQUIRE(guest.Entry().phase == EntryPhase::Transfer);
    const auto send = [&](EntryStatus reply) {
        Session sender(world, ben, ana);
        reply.phase = EntryPhase::Installed;
        sender.Send(MessageFrom<RequestEntry>(reply));
        sender.Send(MessageFrom<RequestTake>({cup, second}));
        for (const auto& packet : sender.Outgoing())
            host.Bind(ben).Receive(packet.bytes);
    };
    send(guest.Entry());
    Frame();
    REQUIRE(host.HostItems()->Count(ben, kGold) == 0);
    Frame(2);
    REQUIRE(reader.loads == 1);
    auto wrong = guest.Entry();
    wrong.digest.front() ^= 1;
    send(wrong);
    wrong = guest.Entry();
    wrong.key.action = ActionId{9999};
    send(wrong);
    host.Update();
    REQUIRE(host.HostItems()->Count(ben, kGold) == 0);
    Frame(2);
    REQUIRE(guest.Entry().phase == EntryPhase::Installed);
    CHECK_FALSE(guest.Items().PickUp(cup));
    // Inject the request immediately after a valid acknowledgement, even though local input is closed.
    send(guest.Entry());
    Frame(4);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(host.HostItems()->Count(ben, kGold) == 41);
    CHECK(host.Items().Status()->objects.at(cup).present);
    CHECK(host.HostItems()->Count(ben, mug) == 0);
    Tap(guest);
    Frame(4);
    CHECK(host.HostItems()->Count(ben, mug) == 1);
}

TEST_CASE_METHOD(SaveGames, "A grant that overflows the arriving character advances no one", "[join][rewards]")
{
    brought.bag[token] = INT32_MAX;
    REQUIRE(host.Enter(ben, brought));
    CHECK_FALSE(host.Grant({token, 1}));
    CHECK(host.HostItems()->Count(ana, token) == 0);
    Frame();
    const auto records = ReadRecords(writer.saved.records);
    REQUIRE(records);
    CHECK(records->rewards.empty());
    PickUp();
    Frame(13);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(host.HostItems()->Count(ben, token) == INT32_MAX);
    CHECK_FALSE(host.Grant({token, 1}));
    CHECK(host.HostItems()->Count(ana, token) == 0);
}
