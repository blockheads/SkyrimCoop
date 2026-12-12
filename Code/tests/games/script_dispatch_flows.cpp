#include <Messages/StoryCallMessages.h>
#include <array>
#include <fake/ConversationGames.h>
#include <fake/FakeScripts.h>
#include <game/GameInput.h>
#include <scripts/DirectTypes.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr uint32_t innkeeper = 0x13486;
constexpr ActorLife speaker{SubjectId{innkeeper}, LifeId{1}};
constexpr uint64_t lever = 0xffff00001234;

struct ScriptGames
{
    FakeInventory homeBag, awayBag, thirdBag;
    FakeCopies homeActors, awayActors;
    FakeScripts home, away;
    FakeConversation dialogue, mirror;
    Game host{
        world, ana, ana, first, {.inventory = homeBag, .copies = &homeActors, .dialogue = &dialogue, .scripts = &home}};
    Game guest{
        world, ben, ana, second, {.inventory = awayBag, .copies = &awayActors, .dialogue = &mirror, .scripts = &away}};
    Game witness{world, cy, ana, third, {.inventory = thirdBag}};
    GameInput input;
    std::shared_ptr<ScriptCallbacks> vm = host.ScriptInput();
    uint64_t now{1000};

    ScriptGames()
    {
        REQUIRE(host.Join(ana, {first}, {{goldStack, 1}}));
        REQUIRE(host.Join(ben, {second}, {{goldStack, 5}}));
        REQUIRE(host.Join(cy, {third, false}, {{goldStack, 5}}));
        homeActors.population = std::vector<NpcObservation>{{innkeeper, 22, Dressed({})}};
        awayActors.player = Dressed(second);
        input.PublishLife(host);
        input.playing = true;
        Frames(14);
        REQUIRE(input.scripts.load() == vm);
        REQUIRE(homeActors.actors.contains(second.actor));
        REQUIRE(awayActors.actors.contains(speaker.actor));
    }

    void Frames(int aCount = 6)
    {
        for (int i = 0; i < aCount; ++i)
        {
            now += 16;
            for (auto* side : {&guest, &witness})
                for (auto& packet : side->Outgoing())
                    host.Bind(side == &guest ? ben : cy).Receive(std::move(packet.bytes));
            input.Deliver(host, true);
            host.UpdateAt(now);
            for (auto& packet : host.Outgoing())
                (packet.destination == ben ? guest : witness).Bind(ana).Receive(std::move(packet.bytes));
            guest.UpdateAt(now);
            witness.UpdateAt(now);
            // The fake's build changes on the same published facts the native reader observes.
            dialogue.reading.build = input.JudgementRevision();
            host.BetweenFrames();
            guest.BetweenFrames();
            witness.BetweenFrames();
        }
    }

    DialogueVote Ask()
    {
        guest.Conversations().Vote({DialogueAction::Talk, second, speaker});
        Frames();
        REQUIRE(mirror.screen.open);
        return MakeVote(guest.Conversations().Current(), second, DialogueAction::Pick, 0);
    }

    ScriptCause Pick()
    {
        guest.Conversations().Vote(Ask());
        Frames();
        REQUIRE(dialogue.picks.size() == 1);
        const auto line = dialogue.picks.front();
        REQUIRE(line.player == ben);
        REQUIRE(line.character == second);
        REQUIRE(line.info == 13);
        return {world, line, 1};
    }
};
} // namespace

TEST_CASE_METHOD(ScriptGames, "Travel blocks new script work and a replaced input never reopens",
                 "[scripts][req:party/who-the-player-is:R2]")
{
    REQUIRE(input.ActiveScripts() == vm);
    input.playing = false;
    CHECK_FALSE(input.ActiveScripts());
    input.playing = true;
    CHECK(input.ActiveScripts() == vm);
    input.replaced = true;
    CHECK_FALSE(input.ActiveScripts());
}

TEST_CASE_METHOD(ScriptGames,
                 "A guest lever pull survives a wait and a chained activation while a host event interleaves",
                 "[scripts][req:party/who-the-player-is:R1][req:party/who-the-player-is:R2]")
{
    const auto copy = homeActors.actors.at(second.actor).key.form;
    CHECK_FALSE(guest.ScriptInput()->Event({lever, "OnActivate"}, {}));
    const auto pull = vm->Event({lever, "OnActivate"}, {});
    REQUIRE(pull);
    vm->Query(10, pull, lever, std::array{copy});
    Frames(1);
    vm->Start(10, 100);
    vm->Query(11, vm->Event({lever, "OnActivate"}, {}), lever, std::array{0x14U});
    vm->Start(11, 101);
    Frames();
    const auto guestRead = vm->Native(100, lever).Plan({{"Game", "GetPlayer"}});
    REQUIRE(guestRead.remote);
    CHECK(guestRead.cause.line.character == second);
    CHECK(vm->SamePlayer(100, copy, 0x14));
    CHECK_FALSE(vm->SamePlayer(101, copy, 0x14));
    const auto child = vm->Event({lever + 1, "OnActivate"}, guestRead.cause);
    vm->Query(12, child, lever + 1, {});
    vm->End(100);
    Frames();
    vm->Start(12, 102);
    CHECK(vm->SamePlayer(102, copy, 0x14));
    CHECK_FALSE(vm->SamePlayer(100, copy, 0x14));
    CHECK(vm->Native(101, lever).Plan({{"Game", "GetPlayer"}}).cause.line.character == first);
}

TEST_CASE_METHOD(ScriptGames, "The dialogue payer survives a timer and a queued removal, including a dead purse",
                 "[scripts][req:features/dialogue:R5][req:party/party-payment:R1][req:party/party-payment:R2]")
{
    const auto cause = Pick();
    CHECK(DirectTest{48, true}.Judge(*vm->View(), cause).value == 11.f);
    vm->Query(21, cause, 12, {});
    vm->Start(21, 201);
    const auto check = vm->Native(201, 12).Plan({{"ObjectReference", "GetItemCount"}, 0x14, 15});
    CHECK(check.answer == 11);
    vm->Registered(12, NativeKind{"Form", "RegisterForSingleUpdate"}.timer, check.cause);
    vm->End(201);
    Frames();
    vm->Query(22, vm->Event({12, "OnUpdate"}, {}), 12, {});
    vm->Start(22, 202);
    const auto remove = vm->Native(202, 12).Plan({{"ObjectReference", "RemoveItem"}, 0x14, 15});
    REQUIRE(remove.debit);
    REQUIRE(remove.cause.line.player == ben);
    REQUIRE(remove.cause.line.info == 13);
    vm->Queue(31, DelayedScript{202, remove.cause, remove.debit});
    Frames();
    REQUIRE(homeBag.bag[goldStack] == 1);
    REQUIRE(awayBag.bag[goldStack] == 5);
    const auto job = vm->Run(31, 202);
    REQUIRE(job);
    vm->Removed(job->cause, kGold, 11);
    CHECK_FALSE(vm->Run(31, 202));
    vm->End(202);
    Frames();
    CHECK(homeBag.bag[goldStack] == 0);
    CHECK(awayBag.bag[goldStack] == 1);
    CHECK(thirdBag.bag[goldStack] == 1);
    CHECK(DirectTest{48, true}.Judge(*vm->View(), cause).value == 2.f);
    // Skyrim asks for more than the remaining balance. Do not run another affordability check.
    vm->Removed(cause, kGold, 99);
    Frames();
    CHECK(awayBag.bag[goldStack] == 0);
    CHECK(thirdBag.bag[goldStack] == 0);
}

TEST_CASE_METHOD(ScriptGames, "A host save cannot capture the old balance after Skyrim finishes charging",
                 "[scripts][save][req:party/party-payment:R4]")
{
    REQUIRE(host.SavingRecords());
    vm->Removed({world}, kGold, 3);
    CHECK(vm->PaymentPending());
    CHECK_FALSE(host.SavingRecords());
    CHECK_FALSE(host.SavePoint());
    Frames();
    CHECK_FALSE(vm->PaymentPending());
    CHECK(host.SavingRecords());
    CHECK(homeBag.bag[goldStack] == 0);
    CHECK(awayBag.bag[goldStack] == 4);
    CHECK(thirdBag.bag[goldStack] == 4);
}

TEST_CASE_METHOD(ScriptGames, "A change of purse invalidates the old pick even when the same row is still visible",
                 "[scripts][req:features/dialogue:R3][req:party/party-payment:R3]")
{
    const auto old = Ask();
    const auto revision = input.JudgementRevision();
    vm->Removed({world, {{}, {}, ben, second}, -1, true}, kGold, 2);
    Frames();
    CHECK(input.JudgementRevision() > revision);
    guest.Conversations().Vote(old);
    Frames();
    CHECK(dialogue.picks.empty());
    CHECK(awayBag.bag[goldStack] == 3);
    CHECK(homeBag.bag[goldStack] == 1);
    CHECK(thirdBag.bag[goldStack] == 5);
}

TEST_CASE_METHOD(ScriptGames, "Only the picker sees the scripted menu, with its own live merchant or follower",
                 "[scripts][req:features/dialogue:R5][req:party/each-players-own:R4][req:party/each-players-own:R8]")
{
    const auto cause = Pick();
    const auto operation = GENERATE(ScriptOp::Barter, ScriptOp::Training, ScriptOp::Inventory);
    NativeCall open{{"Actor", "ShowBarterMenu"}, innkeeper};
    if (operation == ScriptOp::Training)
        open = {{"Game", "ShowTrainingMenu"}, 0, innkeeper};
    if (operation == ScriptOp::Inventory)
        open.kind = {"Actor", "OpenInventory"};
    vm->Query(10, cause, 42, {});
    Frames();
    vm->Start(10, 30);
    const auto plan = vm->Native(30, 42).Plan(open);
    REQUIRE(plan.open);
    vm->Open(plan.cause, plan.task, innkeeper);
    Frames();
    CHECK(home.menus.empty());
    REQUIRE(away.menus == std::vector<ScriptMenu>{{operation, second, speaker}});
    CHECK(away.targets.front() == awayActors.actors.at(speaker.actor).key);
    Frames();
    CHECK(away.menus.size() == 1);
}

TEST_CASE_METHOD(ScriptGames, "A picker waits briefly for the trainer and never replays an expired menu",
                 "[scripts][req:features/dialogue:R5][req:party/each-players-own:R8]")
{
    const auto cause = Pick();
    away.ready = false;
    vm->Open(cause, NativeTask::Training, innkeeper);
    Frames();
    REQUIRE(away.menus.empty());
    SECTION("The actor becomes usable")
    {
        away.ready = true;
        Frames();
        CHECK(away.menus.size() == 1);
    }
    SECTION("The actor stays unavailable")
    {
        static_cast<void>(guest.Tools().DrainChat());
        now += 2500;
        Frames();
        away.ready = true;
        Frames();
        CHECK(away.menus.empty());
        const auto lines = guest.Tools().DrainChat();
        REQUIRE_FALSE(lines.empty());
        CHECK(lines.back().text.find("unavailable") != std::string::npos);
    }
}

TEST_CASE_METHOD(ScriptGames, "A foreign order is refused and a departing picker leaves only the party's price",
                 "[scripts][req:party/who-the-player-is:R2]")
{
    Wire::Buffer bytes;
    Wire::Buffer::Writer writer(&bytes);
    Wire::Write(writer, world);
    MessageFrom<RequestScriptAction>({ScriptOp::Price, ben, second, {}, kGold, 100}).Serialize(writer);
    host.Bind(ben).Receive(bytes.ToString(writer.Size()));
    Frames();
    CHECK(awayBag.bag[goldStack] == 5);
    const auto cause = Pick();
    vm->Removed({world, cause.line, -1, true}, kGold, 100);
    vm->Removed(cause, kGold, 2);
    host.Leave(ben);
    Frames();
    CHECK(homeBag.bag[goldStack] == 0);
    CHECK(thirdBag.bag[goldStack] == 4);
}

TEST_CASE_METHOD(ScriptGames, "A causeless statue picks one living target when its cast runs",
                 "[scripts][req:party/who-the-player-is:R3][req:party/which-player:R1]")
{
    vm->Query(3, {}, lever, {});
    vm->Start(3, 7);
    NativeCall cast{{"Spell", "Cast"}};
    cast.target = 0x14;
    const auto action = vm->Native(7, lever).Plan(cast);
    REQUIRE(action.targetPlayer);
    vm->Queue(5, DelayedScript{7, action.cause, false, {}, action.targetPlayer});
    vm->End(7);
    Frames();
    const auto job = vm->Run(5, 7);
    REQUIRE(job);
    REQUIRE(job->targetPlayer);
    const std::array fromStatue{ScriptRange{ana, 1000.f}, ScriptRange{ben, 20.f}, ScriptRange{cy, 1.f}};
    const auto view = vm->View();
    const auto* chosen = view->Directed(job->cause, fromStatue);
    REQUIRE(chosen);
    CHECK(chosen->body == second);
    // A source may outlive the player's current 3D. A shared cast can use the reachable host.
    const ScriptCause pulled{world, {{}, {}, ben, second}};
    const std::array onlyHost{ScriptRange{ana, 1000.f}};
    const auto* fallback = view->Directed(pulled, onlyHost);
    REQUIRE(fallback);
    CHECK(fallback->body == first);
    CHECK_FALSE(view->Directed({world, pulled.line, -1, true}, onlyHost));
    CHECK_FALSE(vm->Run(5, 7));
}

TEST_CASE_METHOD(ScriptGames, "A timer and a party cost follow the returning doer, an old personal debit cannot",
                 "[scripts][req:party/who-the-player-is:R2][req:party/party-payment:R4]")
{
    const ScriptCause picked{world, {{}, speaker, ben, second}};
    vm->Registered(lever, NativeKind{"Form", "RegisterForSingleUpdate"}.timer, picked);
    vm->Queue(6, DelayedScript{11, picked, true});
    host.SetPlayer(ben, {second, false});
    Frames();
    const ActorLife returned{second.actor, LifeId{412}};
    host.SetPlayer(ben, {returned});
    Frames();
    const auto event = vm->Event({lever, "OnUpdate"}, {});
    REQUIRE(event);
    vm->Query(10, event, lever, {});
    vm->Start(10, 20);
    CHECK(vm->Native(20, lever).Plan({{"Game", "GetPlayer"}}).cause.line.character == returned);
    const auto job = vm->Run(6, 11);
    REQUIRE(job);
    vm->Removed(job->cause, kGold, 3);
    vm->Removed({world, picked.line, -1, true}, kGold, 99);
    Frames();
    CHECK(homeBag.bag[goldStack] == 0);
    CHECK(awayBag.bag[goldStack] == 4);
    CHECK(thirdBag.bag[goldStack] == 4);
}

TEST_CASE_METHOD(ScriptGames, "The same ingredient counts for the whole collection quest and only one seller",
                 "[scripts][req:party/party-payment:R5][req:party/who-the-player-is:R1]")
{
    const ItemId plant{0x59b86};
    const StackKey stack{plant};
    homeBag.bag[stack] = 6;
    awayBag.bag[stack] = 6;
    host.Items().StackChanged(plant);
    guest.Items().StackChanged(plant);
    Frames();
    REQUIRE(home.heard == std::vector<FakeScripts::Change>{{ben, plant, 6}});
    CHECK(away.heard.empty());
    const auto copy = homeActors.actors.at(second.actor).key.form;
    const auto event = vm->Event({lever, "OnActivate"}, {});
    vm->Query(1, event, lever, std::array{copy});
    vm->Start(1, 11);
    NativeCall read{{"ObjectReference", "GetItemCount"}, 0x14, 0x59b86};
    REQUIRE(vm->Native(11, lever).Plan(read).answer == 6);
    read.watch = {0x53308, 4};
    REQUIRE(vm->Native(11, lever).Plan(read).answer == 12);
    read.kind = {"ObjectReference", "RemoveItem"};
    const auto take = vm->Native(11, lever).Plan(read);
    REQUIRE(take.debit);
    vm->Queue(5, DelayedScript{11, take.cause, take.debit, read.watch});
    Frames();
    const auto job = vm->Run(5, 11);
    REQUIRE(job);
    vm->Removed(job->cause, plant, 9, job->watch);
    Frames();
    CHECK(homeBag.bag[stack] == 2);
    CHECK(awayBag.bag[stack] == 1);
    CHECK(home.heard == std::vector<FakeScripts::Change>{{ben, plant, 6}, {ben, plant, -5}});
}
