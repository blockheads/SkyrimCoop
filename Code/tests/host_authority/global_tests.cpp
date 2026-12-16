#include <Messages/ScriptMessages.h>
#include <Messages/WorldMessages.h>
#include <cmath>
#include <fake/ActorGames.h>
#include <fake/ConversationGames.h>
#include <fake/FakeWorld.h>
#include <fake/FixtureGame.h>
#include <limits>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE("A guest gets the current globals once, then only exact changes", "[HostAuthority][WorldState][globals]")
{
    constexpr uint32_t friends = 0x87e1c, encounters = 0xb8ec1, local = 0xfe101822;
    FakeWorld engine;
    FakeInventory bag;
    FixtureGame host{world, ana, ana, first, {.inventory = bag, .objects = &engine}};
    REQUIRE(host.Join(ana, {first}));
    REQUIRE(host.Join(ben, {second}));
    Session viewer(world, ben, ana), late(world, cy, ana);
    const auto update = [&] {
        host.UpdateAt(0);
        host.BetweenFrames();
        for (auto& packet : host.Outgoing())
            (packet.destination == ben ? viewer : late).Bind(ana).Receive(std::move(packet.bytes));
    };
    const auto globals = [](Session& aGame) {
        std::vector<GlobalValue> result;
        for (const auto& delivery : aGame.Drain())
            if (delivery.notice)
                if (const auto* changes = MessageAs<NotifyGlobals>(*delivery.notice))
                    result.insert(result.end(), changes->Values.begin(), changes->Values.end());
        return result;
    };
    const auto input = host.Objects().Inputs();
    engine.globals[friends] = {friends};
    engine.globals[encounters] = {encounters, std::numeric_limits<float>::quiet_NaN()};
    engine.globals[0x38] = {.form = 0x38, .calendar = true};
    engine.globals[local] = {local, 12.f};
    input->Wrote({local, true});
    engine.globals[0x990] = {0x990, 19.f}; // Unchanged since Skyrim loaded this save.
    update();
    CHECK(globals(viewer).empty());
    input->Wrote({friends});
    input->Wrote({encounters});
    update();
    CHECK(globals(viewer).size() == 2);
    input->Wrote({friends});
    input->Wrote({encounters});
    input->Wrote({0x38});
    update();
    CHECK(globals(viewer).empty());
    REQUIRE(host.Join(cy, {third}));
    engine.globals[friends].value = -0.f;
    for (int i = 0; i < 10; ++i)
        input->Wrote({friends});
    const int before = engine.reads;
    update();
    auto delta = globals(viewer);
    REQUIRE(delta.size() == 1);
    CHECK(delta.front().Id == GameId{0, friends});
    CHECK(std::signbit(delta.front().Value));
    const auto all = globals(late);
    REQUIRE(all.size() == 2);
    CHECK(std::signbit(all.front().Value));
    CHECK(engine.reads == before + 1);
    CHECK(engine.globalEdits == 0);
    update();
    CHECK(globals(viewer).empty());
    CHECK(globals(late).empty());
    CHECK(engine.scans == 0);
}

TEST_CASE("The first write after an empty table also reaches a guest", "[HostAuthority][WorldState][globals]")
{
    FakeInventory bag;
    FakeWorld engine;
    FixtureGame host{world, ana, ana, first, {.inventory = bag, .objects = &engine}};
    REQUIRE(host.Join(ana, {first}));
    REQUIRE(host.Join(ben, {second}));
    host.UpdateAt(0);
    host.BetweenFrames();
    static_cast<void>(host.Outgoing());
    constexpr uint32_t form = 0xfe22c123;
    engine.globals[form] = {form, 4.f};
    host.Objects().Inputs()->Wrote({form});
    host.UpdateAt(0);
    host.BetweenFrames();
    Session viewer(world, ben, ana);
    for (auto& packet : host.Outgoing())
        viewer.Bind(ana).Receive(std::move(packet.bytes));
    std::vector<GlobalValue> sent;
    for (const auto& event : viewer.Drain())
        if (event.notice)
            if (const auto* batch = MessageAs<NotifyGlobals>(*event.notice))
                sent = batch->Values;
    CHECK(sent == std::vector<GlobalValue>{{GameId{0xfe, 0x22c123}, 4.f}});
    CHECK(engine.scans == 0);
}

TEST_CASE("The host judges a guest's craft at the placed workbench for that character alone",
          "[world][story][req:party/who-the-player-is:R1][req:features/world:E5]")
{
    ConversationGames games(true);
    games.JoinThird();
    constexpr uint32_t craft = 0x54465243; // CRFT
    const StorySchema schema{
        craft, StorySource::Ordinary, {StoryField::Handle, StoryField::Location, StoryField::Form}};
    games.home.quests.schemas[craft] = schema;
    const StoryDeed made{second,
                         craft,
                         {{StoryKind::Reference, 0x1a2b3}, {StoryKind::Form, 0x18a56}, {StoryKind::Form, 0x1397e}}};
    Session impostor(world, cy, ana);
    impostor.Send(MessageFrom<StoryEventRequest>(made));
    games.host.Bind(cy).Receive(impostor.Outgoing().front().bytes);
    games.Frame();
    CHECK(games.home.quests.raised.empty());

    games.guest.quests.handles[71] = {0x1a2b3, false};
    games.guest.game.JournalInput()->deeds.Post({second, {schema, {71, 0x18a56, 0x1397e}}});
    games.Frame();

    const auto& raised = games.home.quests.raised;
    REQUIRE(raised.size() == 1);
    CHECK(raised.front().first == made);
    CHECK(raised.front().second == games.home.copies.actors.at(second.actor).key);
    CHECK(games.guest.quests.raised.empty());
    CHECK(games.witness.quests.raised.empty());
}
