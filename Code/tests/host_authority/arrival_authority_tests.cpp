#include <Messages/ArrivalMessages.h>
#include <Messages/InventoryMessages.h>
#include <Messages/PartyToolsMessages.h>
#include <PartySize.h>
#include <fake/FakeScenes.h>
#include <fake/FixtureGame.h>
#include <fake/SaveGames.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE("The last Steam lobby seat belongs to its arrival until it leaves or starts playing",
          "[join][session][req:features/session:R6]")
{
    Session host(world, ana, ana);
    REQUIRE(host.Admit(ana));
    static_assert(kMaxPartyPlayers == 250);
    for (uint32_t id = 1; id <= kMaxPartyPlayers - 2; ++id)
        REQUIRE(host.Admit(PlayerId{id}));

    REQUIRE(host.Reserve(ben));
    CHECK_FALSE(host.Reserve(cy));
    CHECK_FALSE(host.Admit(cy));
    host.Leave(ben);
    CHECK_FALSE(host.Reserve(ben));
    REQUIRE(host.Reserve(cy));
    host.Activate(cy);
    CHECK_FALSE(host.Reserve(PlayerId{500}));
    host.Leave(cy);
    REQUIRE(host.Admit(PlayerId{500}));
}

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
    host.UpdateAt(now);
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

TEST_CASE("A waiting player can chat but cannot acknowledge a save or play through a retired connection",
          "[join][router][req:features/respawn:R4][req:features/session:R4]")
{
    Session host(world, ana, ana);
    REQUIRE(host.Admit(ana));
    REQUIRE(host.Reserve(ben, true));
    const auto waiting = host.Bind(ben);
    Session sender(world, ben, ana);
    sender.Send(MessageFrom<RequestTake>({cup, second}));
    sender.Send(MessageFrom<RequestEntry>({{}, EntryPhase::Installed}));
    sender.Send(MessageFrom<RequestChatLine>({"Still here"}));
    for (auto& packet : sender.Outgoing())
        waiting.Receive(std::move(packet.bytes));
    const auto batch = host.Drain();
    REQUIRE(batch.size() == 1);
    CHECK(batch.front().sender == ben);
    REQUIRE(batch.front().request);
    CHECK(MessageAs<RequestChatLine>(*batch.front().request));

    host.Leave(ben);
    Session loaded(rewindWorld, ana, ana);
    loaded.ContinueConnections(host);
    REQUIRE(loaded.Admit(ana));
    CHECK_FALSE(loaded.Reserve(ben));
    REQUIRE(loaded.Admit(cy));

    // Replaying the same current-world bytes from the old connection must not count twice.
    Session returning(rewindWorld, cy, ana);
    returning.Send(MessageFrom<RequestTake>({cup, second}));
    const auto bytes = returning.Outgoing().front().bytes;
    waiting.Receive(bytes);
    loaded.Bind(cy).Receive(bytes);
    const auto requests = loaded.Drain();
    REQUIRE(requests.size() == 1);
    CHECK(requests.front().sender == cy);
    REQUIRE(requests.front().request);
    CHECK(MessageAs<RequestTake>(*requests.front().request));
}

TEST_CASE("A joiner keeps each scene's remaining controls when the same scene disables movement twice",
          "[cutscene][join][req:general/arriving-later:R1][req:party/the-partys:R10]")
{
    FakeInventory a, b;
    FakeScenes home, visitor;
    FixtureGame host{world, ana, ana, first, {.inventory = a, .scenes = &home}};
    Game guest{world, ben, ana, second, {.inventory = b, .scenes = &visitor}};
    REQUIRE(host.Join(ana, {first}));
    const auto settle = [&] {
        for (int frame = 0; frame < 2; ++frame)
        {
            host.UpdateAt(0);
            for (auto& packet : host.Outgoing())
                guest.Bind(ana).Receive(std::move(packet.bytes));
            guest.UpdateAt(0);
            host.BetweenFrames();
            guest.BetweenFrames();
        }
    };
    const auto input = host.ScreenInput();
    const SceneSource quest{{world}, 99}, carriage{{world}, 100};
    constexpr auto both = Control::move | Control::fight;
    REQUIRE(input->Post(quest, {.op = ScreenOp::Controls, .flags = both}));
    REQUIRE(input->Post(quest, {.op = ScreenOp::Controls, .flags = Control::move}));
    REQUIRE(input->Post(carriage, {.op = ScreenOp::Controls, .flags = Control::move}));
    settle();
    REQUIRE(host.Join(ben, {second}));
    settle();
    CHECK(visitor.view.enabled == ~both);

    REQUIRE(input->Post(quest, {.op = ScreenOp::Controls, .release = true, .flags = both}));
    settle();
    CHECK(visitor.view.enabled == ~Control::move);
    REQUIRE(input->Post(carriage, {.op = ScreenOp::Controls, .release = true, .flags = Control::move}));
    settle();
    CHECK(visitor.view.enabled == UINT32_MAX);
}

TEST_CASE("Adopting a world keeps its local notices ahead of messages on the existing connection",
          "[load][session][req:features/tools:R4]")
{
    Session previous(world, ana, ana);
    REQUIRE(previous.Admit(ana));
    REQUIRE(previous.Admit(ben));
    const auto connection = previous.Bind(ben);
    HostOutput(previous).SendTo(ana, MessageFrom<NotifyDifficulty>({1}));

    Session fresh(rewindWorld, ana, ana);
    REQUIRE(fresh.Admit(ana));
    REQUIRE(fresh.Admit(ben));
    HostOutput(fresh).SendTo(ana, MessageFrom<NotifyDifficulty>({5}));
    Session guest(rewindWorld, ben, ana);
    guest.Send(MessageFrom<RequestDifficulty>({2}));
    const auto bytes = guest.Outgoing().front().bytes;
    connection.Receive(bytes);

    fresh.ContinueConnections(previous);
    const auto delivered = fresh.Drain();
    REQUIRE(delivered.size() == 2);
    REQUIRE(delivered.front().notice);
    const auto* setting = MessageAs<NotifyDifficulty>(*delivered.front().notice);
    REQUIRE(setting);
    CHECK(setting->value == 5);
    REQUIRE(delivered.back().request);
    CHECK(delivered.back().sender == ben);
    CHECK(MessageAs<RequestDifficulty>(*delivered.back().request));

    connection.Receive(bytes);
    CHECK(fresh.Drain().size() == 1);
}
