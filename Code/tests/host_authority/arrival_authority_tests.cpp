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
    REQUIRE(host.HostItems()->CountStack(ben, goldStack) == 0);
    Frame(2);
    REQUIRE(reader.loads == 1);
    auto wrong = guest.Entry();
    wrong.digest.front() ^= 1;
    send(wrong);
    wrong = guest.Entry();
    wrong.key.action = ActionId{9999};
    send(wrong);
    host.Update();
    REQUIRE(host.HostItems()->CountStack(ben, goldStack) == 0);
    Frame(2);
    REQUIRE(guest.Entry().phase == EntryPhase::Installed);
    CHECK_FALSE(guest.Items().PickUp(cup));
    // Inject the request immediately after a valid acknowledgement, even though local input is closed.
    send(guest.Entry());
    Frame(4);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(host.HostItems()->CountStack(ben, goldStack) == 41);
    CHECK(host.Items().Status()->objects.at(cup).present);
    CHECK(host.HostItems()->CountStack(ben, plainMug) == 0);
    Tap(guest);
    Frame(4);
    CHECK(host.HostItems()->CountStack(ben, plainMug) == 1);
}

TEST_CASE_METHOD(SaveGames, "Only the loading guest's current image renews its wait without admitting it",
                 "[join][load][save-sync][req:features/session:R6]")
{
    reader.result = LoadResult::Pending;
    REQUIRE(host.Enter(ben, brought));
    Frame();
    PickUp();
    Frame(12);
    REQUIRE(guest.Loading() == LoadResult::Pending);
    REQUIRE(guest.Entry().phase == EntryPhase::Transfer);
    const auto report = [&](const EntryStatus& aStatus) {
        Session sender(world, ben, ana);
        sender.Send(MessageFrom<RequestEntry>(aStatus));
        sender.Send(MessageFrom<RequestTake>({cup, second}));
        for (auto& packet : sender.Outgoing())
            host.Bind(ben).Receive(std::move(packet.bytes));
    };

    now += 150000;
    report(guest.Entry());
    host.UpdateAt(now);
    CHECK_FALSE(host.PlayingCharacter(ben));
    CHECK(host.Items().Status()->objects.at(cup).present);
    auto wrong = guest.Entry();
    wrong.digest.front() ^= 1;
    report(wrong);
    wrong = guest.Entry();
    wrong.key.action = ActionId{9999};
    report(wrong);
    host.UpdateAt(now + 179999);
    REQUIRE_FALSE(host.Preview(brought));
    host.UpdateAt(now + 180000);
    CHECK(host.Preview(brought));
    CHECK(host.Items().Status()->objects.at(cup).present);
    CHECK(host.CanReceivePlayer());
}

TEST_CASE_METHOD(SaveGames, "A grant that overflows the arriving character advances no one", "[join][rewards]")
{
    brought.bag[StackKey{token}] = INT32_MAX;
    REQUIRE(host.Enter(ben, brought));
    CHECK_FALSE(host.Grant({token, 1}));
    CHECK(host.HostItems()->CountStack(ana, StackKey{token}) == 0);
    Frame();
    const auto records = ReadRecords(writer.saved);
    REQUIRE(records);
    CHECK(records->rewards.empty());
    PickUp();
    Frame(13);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(host.HostItems()->CountStack(ben, StackKey{token}) == INT32_MAX);
    CHECK_FALSE(host.Grant({token, 1}));
    CHECK(host.HostItems()->CountStack(ana, StackKey{token}) == 0);
}
