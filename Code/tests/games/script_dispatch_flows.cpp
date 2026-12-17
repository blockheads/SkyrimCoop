#include <Messages/CopyMessages.h>
#include <Messages/StoryCallMessages.h>
#include <algorithm>
#include <array>
#include <core/rules/NpcSubject.h>
#include <death/rules/Recovery.h>
#include <fake/ConversationGames.h>
#include <fake/FakeHolders.h>
#include <fake/FakeScripts.h>
#include <fake/FakeWorld.h>
#include <fake/FixtureGame.h>
#include <game/GameInput.h>
#include <game/Save.h>
#include <party/rules/Ownership.h>
#include <scripts/DirectTypes.h>
#include <utility>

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
    FakeWorld homeWorld, awayWorld;
    FakeHolders holders{homeBag}, replicas{awayBag};
    FakeConversation dialogue, mirror;
    FixtureGame host{
        world,
        ana,
        ana,
        first,
        {.inventory = homeBag, .copies = &homeActors, .holders = &holders, .dialogue = &dialogue,
         .objects = &homeWorld, .scripts = &home}};
    Game guest{
        world,
        ben,
        ana,
        second,
        {.inventory = awayBag, .copies = &awayActors, .holders = &replicas, .dialogue = &mirror,
         .objects = &awayWorld, .scripts = &away}};
    Game witness{world, cy, ana, third, {.inventory = thirdBag}};
    GameInput input, guestInput;
    std::shared_ptr<ScriptCallbacks> vm = host.ScriptInput();
    uint64_t now{1000};

    explicit ScriptGames(FakeScripts::Installed aHome = {}, FakeScripts::Installed aAway = {})
        : home(std::move(aHome)), away(std::move(aAway))
    {
        REQUIRE(host.Join(ana, {first}, {{goldStack, 1}}));
        REQUIRE(host.Join(ben, {second}, {{goldStack, 5}}));
        REQUIRE(host.Join(cy, {third, false}, {{goldStack, 5}}));
        homeActors.population = std::vector<NpcObservation>{{innkeeper, 22, Dressed({})}};
        awayActors.player = Dressed(second);
        input.PublishLife(host);
        input.playing = true;
        guestInput.playing = true;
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
            guestInput.Deliver(guest, true);
            guest.UpdateAt(now);
            witness.UpdateAt(now);
            // The fake's build changes on the same published facts the native reader observes.
            dialogue.reading.build = input.JudgementRevision();
            host.BetweenFrames();
            guest.BetweenFrames();
            witness.BetweenFrames();
            homeActors.Render();
            awayActors.Render();
        }
    }

    void Place(WaitingStack aStack, ScriptPlacement aWhat)
    {
        const auto calls = guest.ScriptInput();
        const auto cause = calls->Event({0xffff00000014, "OnEffectStart"}, {});
        REQUIRE(cause);
        calls->Query(41, cause, 0xffff00000014, {});
        calls->Start(41, aStack.instance);
        const auto request = calls->Native(aStack.instance, 0xffff00000014).Place(0x14, aWhat);
        REQUIRE(request);
        REQUIRE(calls->WaitForPlacement(aStack, *request) == ScriptPost::Queued);
        CHECK(away.placed.empty());
    }

    void CreateMarker(uint32_t aForm)
    {
        home.onPlace = [this, aForm](const ActorKey& aPlayer, const ScriptPlacement& aWhat) {
            auto& made = homeWorld.Put(aForm, ObjectKind::Other);
            made.state.pose = homeWorld.actorPlaces.at(aPlayer.body.actor);
            made.base = aWhat.base;
            host.Objects().Inputs()->Created(made.address);
            return CreatedReference{made.address, false, true};
        };
        home.onDiscard = [this](const CreatedReference& aMade) {
            auto& entry = homeWorld.At(aMade.address.form);
            if (entry.address == aMade.address)
                entry.state.flags = {true, true};
        };
        homeWorld.actorPlaces[second.actor] = {0x30a4f, {12, 31, 4}};
    }

    void QueueItem(uintptr_t aJob, NativeCall aCall)
    {
        const auto call = vm->Native(72, lever).Plan(aCall);
        REQUIRE(call.items);
        REQUIRE_FALSE(call.debit);
        REQUIRE_FALSE(call.suppress);
        vm->Queue(aJob, DelayedScript{72, call.cause, false, {}, false, call.items});
        if (call.nextSeller)
            vm->RememberSeller(72, *call.nextSeller);
    }

    void RunItem(uintptr_t aJob, ScriptItemRun aRun)
    {
        const auto job = vm->Run(aJob, 72);
        REQUIRE(job);
        vm->CompleteItem(*job, aRun);
        CHECK_FALSE(vm->Run(aJob, 72));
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

TEST_CASE_METHOD(ScriptGames, "A child activation cannot make the host stand in for a departed guest",
                 "[departed-deed][scripts][req:party/who-the-player-is:R2][req:party/each-players-own:R8]")
{
    const auto copy = homeActors.actors.at(second.actor).key.form;
    vm->Query(10, vm->Event({lever, "OnActivate"}, {}), lever, std::array{copy});
    vm->Start(10, 100);
    host.Leave(ben);
    Frames();
    const auto parent = vm->Native(100, lever).Plan({{"Game", "GetPlayer"}}).cause;
    REQUIRE(parent.departed);
    vm->Query(12, vm->Event({lever + 1, "OnActivate"}, parent), lever + 1, std::array{0x14U});
    vm->End(100);
    vm->Start(12, 102);
    const auto child = vm->Native(102, lever + 1);
    CHECK(child.cause.departed);
    CHECK(child.Plan({{"Actor", "ShowBarterMenu"}, innkeeper}).suppress);
    CHECK(child.Plan({{"ObjectReference", "RemoveItem"}, 0x14, 26}).suppress);
    CHECK(child.Plan({{"ObjectReference", "RemoveItem"}, 0x14, 15}).debit);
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

TEST_CASE_METHOD(ScriptGames,
                 "A guest dialogue fragment keeps its player when a tasklet re-queues a non-tasklet-safe native",
                 "[scripts][req:party/who-the-player-is:R2][req:features/dialogue:R5]")
{
    const auto copy = homeActors.actors.at(second.actor).key.form;
    const StackKey claw{ItemId{0x39647}};
    awayBag.bag[claw] = 1;
    guestInput.changed.Post(claw.base);
    Frames();
    REQUIRE(homeBag.bag[claw] == 0);
    REQUIRE(awayBag.bag[claw] == 1);

    const auto cause = Pick();
    vm->Query(31, cause, 12, {});
    vm->Start(31, 301);
    // CodeTasklet::ExecuteCall (105204) -> ProcessCall (104853) re-queues the stack through 104848
    // using the tasklet pointer (untracked by 104943) before calling Game.GetPlayer / Spell.Cast / RemoveItem.
    vm->Start(0x7001, 301);

    const auto player = vm->Native(301, 12).Plan({{"Game", "GetPlayer"}});
    REQUIRE(player.remote);
    CHECK(player.cause.line.player == ben);
    CHECK(player.cause.line.character == second);
    CHECK(vm->SamePlayer(301, copy, 0x14));

    const auto cast = vm->Native(301, 12).Plan({{"Spell", "Cast"}, 0xEEF58, 0, 0, {}, 0x14});
    CHECK(cast.targetPlayer);
    CHECK(cast.cause.line.player == ben);

    const auto takeClaw = vm->Native(301, 12).Plan({{"ObjectReference", "RemoveItem"}, 0x14, 0x39647});
    REQUIRE(takeClaw.debit);
    CHECK(takeClaw.cause.line.player == ben);
    vm->Queue(41, DelayedScript{301, takeClaw.cause, takeClaw.debit});
    const auto job = vm->Run(41, 301);
    REQUIRE(job);
    vm->Removed(job->cause, claw.base, 1);
    vm->End(301);
    Frames();
    CHECK(awayBag.bag[claw] == 0);
    CHECK(homeBag.bag[claw] == 0);
}

TEST_CASE_METHOD(ScriptGames, "A host save cannot capture the old balance after Skyrim finishes charging",
                 "[scripts][save][req:party/party-payment:R4]")
{
    REQUIRE(host.SavingRecords());
    vm->Removed({world}, kGold, 3);
    CHECK(vm->SavePending());
    CHECK_FALSE(host.SavingRecords());
    CHECK_FALSE(host.SavePoint());
    Frames();
    CHECK_FALSE(vm->SavePending());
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

TEST_CASE_METHOD(ScriptGames, "A guest cannot use a trade line to search an ordinary innkeeper",
                 "[scripts][req:features/followers:E6][req:features/dialogue:R5]")
{
    const auto cause = Pick();
    vm->Query(10, cause, 42, {});
    Frames();
    vm->Start(10, 30);
    const auto plan = vm->Native(30, 42).Plan({{"Actor", "OpenInventory"}, innkeeper});
    if (plan.open)
        vm->Open(plan.cause, plan.task, innkeeper);
    Frames();
    CHECK(away.menus.empty());
    CHECK(home.menus.empty());
    CHECK(plan.suppress);
}

TEST_CASE_METHOD(ScriptGames, "A host taking supplies gets the value of accepted selections only",
                 "[scripts][gift-menu][req:features/dialogue:R5][req:party/each-players-own:R8][req:features/items:R1]")
{
    constexpr WaitingStack stack{81, 403, 12};
    const ScriptCause line{world, {{}, {}, ana, first}};
    constexpr HolderMenu menu{innkeeper, 22, true};
    const StackKey roll{ItemId{0x64b3d}};
    holders.objects[innkeeper] = {menu.handle, {}, {{roll, 1}}};
    holders.values[roll] = 9;
    REQUIRE(vm->WaitForGift(stack, line, innkeeper, {}) == ScriptPost::Queued);
    Frames();
    REQUIRE(holders.gift);
    REQUIRE(holders.providers.size() == 1);
    CHECK_FALSE(holders.providers.front().copy);
    CHECK(holders.providers.front().form == menu.form);
    CHECK(holders.providers.front().handle == menu.handle);
    CHECK_FALSE(replicas.gift);
    CHECK(home.numberReturns.empty());
    const auto takeFromChest = [&] {
        constexpr HolderMenu chest{0x1a001, 71};
        const StackKey apple{ItemId{0x64b40}};
        holders.objects[chest.form] = {chest.handle, {}, {{apple, 1}}};
        replicas.objects[chest.form].handle = chest.handle;
        guestInput.loot = LootWorld::Guest;
        guestInput.OpenHolder({chest});
        Frames(10);
        REQUIRE(guestInput.CanTransfer(chest.handle));
        guestInput.holders.Post({chest, HolderMove{HolderActions::Take, {apple, 1}}});
        Frames(10);
        CHECK(awayBag.CountStack(apple) == 1);
        CHECK(host.HostItems()->CountStack(ben, apple) == 1);
        CHECK_FALSE(holders.objects.at(chest.form).items.contains(apple));
        guestInput.OpenHolder({});
        Frames();
        REQUIRE(holders.gift);
    };
    const auto when = GENERATE(0, 1, 2);
    if (when == 1)
        takeFromChest();
    // A native list can accept two presses while the host has only one item.
    for (int i = 0; i < 2; ++i)
        input.holders.Post({menu, HolderMove{HolderActions::Receive, {roll, 1}}});
    Frames();
    if (when == 2)
        takeFromChest();
    CHECK(home.numberReturns.empty());
    CHECK(homeBag.CountStack(roll) == 0);
    holders.gift = false;
    Frames(12);
    REQUIRE(home.numberReturns.size() == 1);
    CHECK(home.numberReturns.front().first == stack);
    CHECK(home.numberReturns.front().second == 9);
    CHECK_FALSE(vm->SavePending());
    CHECK_FALSE(holders.objects.at(innkeeper).items.contains(roll));
    CHECK(host.HostItems()->CountStack(ana, roll) == 1);
    CHECK(homeBag.CountStack(roll) == 1);
    CHECK(awayBag.CountStack(roll) == 0);
}

TEST_CASE_METHOD(ScriptGames, "A guest effect cannot open a second native gift menu on the speaker",
                 "[scripts][gift-menu][req:party/each-players-own:R9][req:features/dialogue:R5]")
{
    const auto calls = guest.ScriptInput();
    constexpr uint64_t effect = 0x2001200000014;
    const auto cause = calls->Event({effect, "OnEffectStart"}, {});
    REQUIRE(cause);
    REQUIRE(cause->personal);
    calls->Query(12, cause, effect, {});
    calls->Start(12, 13);
    const auto frame = calls->Native(13, effect);
    const auto provider = awayActors.actors.at(speaker.actor).key.form;
    CHECK(frame.Plan({{"Actor", "ShowGiftMenu"}, provider}).suppress);
    CHECK_FALSE(frame.Plan({{"Actor", "GetLevel"}, 0x14}).suppress);
}

TEST_CASE_METHOD(ScriptGames, "The guest who offers a healing potion decides the result of the host's gift line",
                 "[scripts][gift-menu][req:features/dialogue:R5][req:party/each-players-own:R8]")
{
    constexpr WaitingStack stack{77, 401, 12};
    vm->Query(10, Pick(), lever, {});
    vm->Start(10, stack.instance);
    const auto plan = vm->Native(stack.instance, lever).Plan({{"Actor", "ShowGiftMenu"}, innkeeper});
    REQUIRE(plan.remote);
    REQUIRE_FALSE(plan.suppress);
    CHECK_FALSE(plan.open); // This is a latent call. An ordinary menu cannot return its value.
    REQUIRE_FALSE(plan.answer);
    const StackKey potion{ItemId{0x3eadd}};
    constexpr uint32_t list = 0xb15f9;
    const auto provider = awayActors.actors.at(speaker.actor).key;
    holders.objects[innkeeper].handle = 22;
    replicas.objects[provider.form].handle = 88;
    holders.values[potion] = 17;
    holders.filters[list].insert(potion.base);
    awayBag.bag[potion] = 3;
    guest.Items().StackChanged(potion.base);
    Frames();
    REQUIRE(host.HostItems()->CountStack(ben, potion) == 3);
    const GiftOffer request{.filter = list, .giving = true, .useFavorPoints = true};
    REQUIRE(vm->WaitForGift(stack, plan.cause, innkeeper, request) == ScriptPost::Queued);
    CHECK(vm->WaitForGift({78, 402, 12}, plan.cause, innkeeper, request) == ScriptPost::Refused);
    Frames();
    CHECK(home.numberReturns.empty());
    CHECK(vm->SavePending());
    CHECK_FALSE(holders.gift);
    REQUIRE(replicas.gift);
    REQUIRE(replicas.offers.size() == 1);
    CHECK(replicas.offers.front().filter == list);
    CHECK(replicas.offers.front().useFavorPoints);
    REQUIRE(replicas.providers.size() == 1);
    CHECK(replicas.providers.front().copy == provider);
    const auto checkResult = [&](int count) {
        Frames(12);
        REQUIRE(home.numberReturns.size() == 1);
        CHECK(home.numberReturns.front().first == stack);
        CHECK(home.numberReturns.front().second == 17 * count);
        CHECK_FALSE(vm->SavePending());
        CHECK(holders.objects.at(innkeeper).items[potion] == count);
        CHECK(homeBag.bag[potion] == 0);
        CHECK(awayBag.bag[potion] == 3 - count);
    };
    const HolderMenu menu{provider.form, 88, true};
    SECTION("The UI selects and closes after the guest has drained this frame's input")
    {
        guestInput.Deliver(guest, true);
        guest.UpdateAt(now += 16);
        guestInput.holders.Post({menu, HolderMove{HolderActions::Give, {potion, 1}}});
        replicas.gift = false;
        guest.BetweenFrames();
        checkResult(1);
    }
    SECTION("A press while the cancelled movie awaits Hide cannot become an ordinary gift")
    {
        replicas.delayHide = true;
        vm->InterruptGifts();
        Frames();
        REQUIRE(home.numberReturns.size() == 1);
        REQUIRE(replicas.gift);
        guestInput.holders.Post({menu, HolderMove{HolderActions::Give, {potion, 1}}});
        replicas.gift = false;
        checkResult(0);
    }
    SECTION("The script offers another gift before the cancelled movie has finished closing")
    {
        replicas.delayHide = true;
        vm->InterruptGifts();
        Frames();
        REQUIRE(home.numberReturns.size() == 1);
        REQUIRE(replicas.gift);
        constexpr WaitingStack next{78, 402, 12};
        REQUIRE(vm->WaitForGift(next, plan.cause, innkeeper, request) == ScriptPost::Queued);
        Frames();
        REQUIRE(replicas.offers.size() == 1);
        REQUIRE(home.numberReturns.size() == 1);
        SECTION("A late press belongs to the closing movie")
        {
            guestInput.holders.Post({menu, HolderMove{HolderActions::Give, {potion, 1}}});
            replicas.gift = false;
            Frames();
            REQUIRE(replicas.offers.size() == 2);
            REQUIRE(replicas.gift);
            CHECK(awayBag.bag[potion] == 3);
            guestInput.holders.Post({menu, HolderMove{HolderActions::Give, {potion, 2}}});
            replicas.gift = false;
            Frames(12);
            REQUIRE(home.numberReturns.size() == 2);
            CHECK(home.numberReturns.back().first == next);
            CHECK(home.numberReturns.back().second == 34);
            CHECK(awayBag.bag[potion] == 1);
        }
        SECTION("The second invitation can itself be cancelled before it appears")
        {
            vm->InterruptGifts();
            Frames();
            replicas.gift = false;
            Frames();
            REQUIRE(home.numberReturns.size() == 2);
            CHECK(home.numberReturns.back().first == next);
            CHECK(home.numberReturns.back().second == 0);
            CHECK(replicas.offers.size() == 1);
        }
        CHECK_FALSE(vm->SavePending());
    }
    SECTION("A manual save cannot dismiss a later invitation to choose another gift")
    {
        vm->RequestGiftClose();
        vm->End(stack.instance);
        Frames();
        REQUIRE_FALSE(replicas.gift);
        REQUIRE(vm->WaitForGift({78, 402, 12}, plan.cause, innkeeper, request) == ScriptPost::Queued);
        CHECK_FALSE(host.SavingRecords());
        Frames();
        CHECK(replicas.gift);
        CHECK(home.numberReturns.empty());
    }
    SECTION("The close waits behind a delayed list. A refused remainder is worth nothing")
    {
        holders.chunk = 1;
        holders.duringWrite = [&] { holders.reading = true; };
        guest.Holders().Use({menu, HolderMove{HolderActions::Give, {potion, 3}}});
        replicas.gift = false;
        Frames();
        REQUIRE(host.HostItems()->CountStack(ben, potion) == 2);
        CHECK(home.numberReturns.empty());
        CHECK(vm->SavePending());
        holders.reading = false;
        holders.refuse = true;
        checkResult(1);
    }
    SECTION("Only matching items in the offered direction increase the return value")
    {
        guest.Holders().Use({menu, HolderMove{HolderActions::Give, {potion, 1}}});
        guest.Holders().Use({menu, HolderMove{HolderActions::Give, {goldStack, 1}}});
        guest.Holders().Use({menu, HolderMove{HolderActions::Receive, {potion, 1}}});
        guest.Holders().Use({menu, HolderMove{HolderActions::Give, {potion, 2}}});
        Frames();
        CHECK(home.numberReturns.empty());
        CHECK(awayBag.bag[goldStack] == 5);
        CHECK(holders.objects.at(innkeeper).items[goldStack] == 0);
        replicas.gift = false;
        checkResult(3);
    }
    SECTION("Background checks, a blocked manual save and routine publication leave the picker alone")
    {
        SavePublication access;
        const auto view = access.Begin(SaveMode::Host, static_cast<uint64_t>(world));
        REQUIRE_FALSE(host.SavingRecords());
        for (const auto request : {SaveRequest::Autosave, SaveRequest::Private, SaveRequest::QueueQuicksave})
        {
            CAPTURE(request);
            CHECK(CheckHostSave(access, view, &input, request).reason == SaveFailure::NotReady);
            REQUIRE_FALSE(host.SavingRecords());
            Frames();
            REQUIRE(replicas.gift);
        }
        vm->Granted({{.kind = Award::AdvanceSkill, .amount = 4.f, .name = "Speechcraft"}, ben, second});
        CHECK(CheckHostSave(access, view, &input, SaveRequest::Save).reason == SaveFailure::NotReady);
        REQUIRE_FALSE(host.SavingRecords());
        CHECK(vm->DrainGrants().size() == 1);
        Frames();
        REQUIRE(replicas.gift);
        CHECK(CheckHostSave(access, view, &input, SaveRequest::Save).reason == SaveFailure::NotReady);
        REQUIRE_FALSE(host.SavingRecords());
        Frames();
        CHECK_FALSE(replicas.gift);
        CHECK(host.SavingRecords());
        checkResult(0);
    }
    SECTION("A private world request interrupts an idle gift but a routine save publication leaves it alone")
    {
        CHECK_FALSE(host.SavingRecords());
        Frames();
        REQUIRE(replicas.gift);
        guest.Holders().Use({menu, HolderMove{HolderActions::Give, {potion, 1}}});
        Frames();
        REQUIRE(host.HostItems()->CountStack(ben, potion) == 2);
        CHECK_FALSE(host.SavePoint());
        Frames();
        CHECK_FALSE(replicas.gift);
        CHECK(host.SavePoint());
        checkResult(1);
    }
    SECTION("A speaker dying in the same body ends the wait with the value already accepted")
    {
        guest.Holders().Use({menu, HolderMove{HolderActions::Give, {potion, 1}}});
        Frames();
        REQUIRE(host.HostItems()->CountStack(ben, potion) == 2);
        auto& actor = homeActors.population->front().actor;
        REQUIRE(actor);
        actor->state.dead = true;
        Frames(10);
        CHECK_FALSE(replicas.gift);
        checkResult(1);
    }
    SECTION("Back cancels without advancing the quest")
    {
        replicas.gift = false;
        checkResult(0);
    }
    SECTION("Losing the picker wakes the live stack")
    {
        host.Leave(ben);
        checkResult(0);
    }
    SECTION("Ending the VM stack closes the guest menu and never returns into a reused stack")
    {
        vm->End(stack.instance);
        Frames();
        CHECK_FALSE(replicas.gift);
        CHECK_FALSE(vm->SavePending());
        CHECK(home.numberReturns.empty());
    }
}

TEST_CASE_METHOD(ScriptGames, "A guest takes a gift from the speaker and the host values the actual stack",
                 "[gift-menu][scripts][req:features/dialogue:R5][req:party/each-players-own:R8]")
{
    const auto provider = awayActors.actors.at(speaker.actor).key;
    StackKey item{ItemId{0x1cf2b}};
    item.name = "A keepsake";
    holders.objects[innkeeper] = {22, {}, {{item, 1}}};
    replicas.objects[provider.form] = {88}; // The actor report carries worn gear, not these supplies.
    holders.values[item] = 71;
    constexpr WaitingStack stack{77, 401, 12};
    const auto cause = Pick();
    CHECK(vm->WaitForGift(stack, cause, innkeeper, {.filter = 0xff001234}) == ScriptPost::Refused);
    CHECK(vm->WaitForGift(stack, cause, 0x14, {}) == ScriptPost::Refused);
    REQUIRE(vm->WaitForGift(stack, cause, innkeeper, {}) == ScriptPost::Queued);
    const auto checkResult = [&](int count) {
        Frames(10);
        CHECK_FALSE(replicas.gift);
        CHECK_FALSE(replicas.postedGift);
        REQUIRE(home.numberReturns.size() == 1);
        CHECK(home.numberReturns.front().first == stack);
        CHECK(home.numberReturns.front().second == 71 * count);
        CHECK(holders.objects.at(innkeeper).items[item] == 1 - count);
        CHECK(awayBag.bag[item] == count);
        CHECK(homeBag.bag[item] == 0);
    };
    SECTION("The native movie never appears")
    {
        replicas.delayGift = true;
        Frames();
        now += 2100;
        REQUIRE(replicas.offers.size() == 1);
        checkResult(0);
    }
    SECTION("Departure after Show and before the first visible frame leaves no movie queued")
    {
        replicas.delayGift = true;
        Frames(10);
        REQUIRE(replicas.postedGift);
        REQUIRE(guest.ReleaseWorld());
        CHECK_FALSE(replicas.postedGift);
    }
    SECTION("A refused stock read ends the gift without mentioning an invisible container")
    {
        holders.objects.erase(innkeeper);
        Frames(12);
        CHECK(replicas.notices.empty());
        CHECK(replicas.offers.empty());
        CHECK_FALSE(vm->SavePending());
        holders.objects[innkeeper] = {22, {}, {{item, 1}}};
        checkResult(0);
    }
    SECTION("A permanently mismatched stock list never opens or blames the picker")
    {
        replicas.refuse = true;
        Frames(18);
        CHECK(replicas.notices.empty());
        CHECK(replicas.offers.empty());
        CHECK_FALSE(vm->SavePending());
        checkResult(0);
    }
    SECTION("The host's earlier look at the speaker cannot answer the guest's stock request")
    {
        holders.objects.at(innkeeper).items.clear();
        host.Holders().Use({{innkeeper, 22, true}});
        Frames(2); // The offer reached the guest. The host's empty list is in flight.
        REQUIRE(holders.reads > 0);
        REQUIRE(replicas.reads > 0);
        holders.objects.at(innkeeper).items[item] = 1;
        holders.reading = true;
        Frames();
        REQUIRE(replicas.offers.empty());
        holders.reading = false;
        Frames();
        REQUIRE(replicas.gift);
        REQUIRE(replicas.objects.at(provider.form).items[item] == 1);
        guestInput.holders.Post({{provider.form, 88, true}, HolderMove{HolderActions::Receive, {item, 1}}});
        replicas.gift = false;
        checkResult(1);
    }
    SECTION("The picker's previous read of the same speaker cannot confirm the gift list")
    {
        guestInput.loot = LootWorld::Guest;
        guestInput.OpenHolder({{provider.form, 88, true}});
        Frames(1);
        guestInput.OpenHolder({});
        Frames(1); // The hidden read now follows the ordinary menu's close.
        REQUIRE(holders.reads > 0);
        holders.reading = true;
        Frames();
        REQUIRE(replicas.offers.empty());
        holders.reading = false;
        Frames();
        REQUIRE(replicas.gift);
        CHECK(replicas.objects.at(provider.form).items[item] == 1);
        replicas.gift = false;
        checkResult(0);
    }
    SECTION("A late input after the ticket is retired cannot take the item")
    {
        Frames();
        REQUIRE(replicas.gift);
        replicas.gift = false;
        checkResult(0);
        guest.Holders().Use({{provider.form, 88, true}, HolderMove{HolderActions::Receive, {item, 1}}});
        checkResult(0);
    }
    SECTION("A slow read of the NPC inventory can outlast the native movie timeout")
    {
        holders.reading = true;
        Frames();
        now += 2100;
        Frames();
        REQUIRE(home.numberReturns.empty());
        REQUIRE(replicas.offers.empty());
        holders.reading = false;
        Frames(12);
        REQUIRE(replicas.gift);
        REQUIRE(replicas.objects.at(provider.form).items[item] == 1);
        replicas.gift = false;
        checkResult(0);
    }
    SECTION("An ordinary inventory stays open as long as its owner needs before the gift")
    {
        guestInput.loot = LootWorld::Guest;
        guestInput.OpenHolder({{provider.form, 88, true}});
        Frames();
        now += 35000;
        Frames();
        REQUIRE(replicas.offers.empty());
        REQUIRE(home.numberReturns.empty());
        guestInput.OpenHolder({});
        Frames(12);
        REQUIRE(replicas.gift);
        REQUIRE(replicas.objects.at(provider.form).items[item] == 1);
        replicas.gift = false;
        checkResult(0);
    }
    SECTION("Only one of two requested supplies exists")
    {
        holders.reading = true;
        Frames();
        CHECK_FALSE(replicas.gift);
        holders.reading = false;
        Frames(10);
        REQUIRE(replicas.gift);
        REQUIRE(replicas.objects.at(provider.form).items[item] == 1);
        CHECK_FALSE(replicas.offers.front().giving);
        guest.Holders().Use({{provider.form, 88, true}, HolderMove{HolderActions::Receive, {item, 2}}});
        replicas.gift = false;
        checkResult(1);
    }
    SECTION("A save requested inside the write counts that transfer, then closes the menu")
    {
        Frames();
        holders.duringWrite = [&] { vm->InterruptGifts(); };
        guest.Holders().Use({{provider.form, 88, true}, HolderMove{HolderActions::Receive, {item, 1}}});
        checkResult(1);
    }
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
    {
        open.kind = {"Actor", "OpenInventory"};
        open.forceInventory = true; // The innkeeper is not a teammate.
    }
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

TEST_CASE_METHOD(ScriptGames, "A picker leaves between the dialogue choice and the native call",
                 "[scripts][gift-menu][rewards][req:features/dialogue:R5][req:party/each-players-own:R5]")
{
    const auto cause = Pick();
    vm->Query(10, cause, 42, {});
    vm->Start(10, 30);
    host.Leave(ben);
    Frames();
    const auto fragment = vm->Native(30, 42);
    for (auto call : {NativeCall{{"Actor", "ShowGiftMenu"}, innkeeper},
                      NativeCall{{"Actor", "ShowBarterMenu"}, innkeeper},
                      NativeCall{{"Actor", "OpenInventory"}, innkeeper},
                      NativeCall{{"Game", "ShowTrainingMenu"}, 0, innkeeper}})
    {
        CAPTURE(static_cast<unsigned>(call.kind.task));
        call.forceInventory = true;
        const auto plan = fragment.Plan(call);
        REQUIRE(plan.cause.departed);
        CHECK(plan.suppress);
        CHECK_FALSE(plan.open);
    }

    const StoryReward speech{.kind = Award::AdvanceSkill, .amount = 10, .name = "Speechcraft"};
    const auto practice =
        fragment.PlanAward({.self = 0x14, .script = "FavorDialogueScript", .function = "Persuade"}, speech);
    CHECK_FALSE(practice.runNative);
    CHECK_FALSE(practice.grant);
    const auto shared = fragment.PlanAward({.self = 0x14, .script = "TIF__00036A32", .function = "Fragment_0"}, speech);
    CHECK(shared.runNative);
    REQUIRE(shared.grant);
    CHECK(shared.grant->only == PlayerId{});
}

TEST_CASE_METHOD(ScriptGames, "After the picker leaves the world keeps moving items between its own actors",
                 "[departed-deed][script-items][req:party/who-the-player-is:R2]")
{
    vm->Query(1, Pick(), lever, {});
    vm->Start(1, 72);
    host.Leave(ben);
    Frames();
    const auto script = vm->Native(72, lever);
    REQUIRE(script.cause.departed);
    constexpr uint32_t chest = 0x1a001;
    const auto native = [&](const NativeCall& call) {
        const auto plan = script.Plan(call);
        CHECK_FALSE(plan.suppress);
        CHECK_FALSE(plan.items);
        CHECK_FALSE(plan.debit);
    };
    native({{"ObjectReference", "AddItem"}, chest, 26});
    NativeCall dress{{"Actor", "EquipItem"}, innkeeper, 0xcee80};
    dress.kind.task = NativeTask::Dress;
    native(dress);
    NativeCall move{{"ObjectReference", "RemoveItem"}, innkeeper, 26};
    move.destination = chest;
    native(move);
    move.destination = 0x14;
    CHECK(script.Plan(move).suppress);
}

TEST_CASE_METHOD(ScriptGames, "A saved guest reference still names the party for a story grant after departure",
                 "[departed-deed][script-items][req:party/the-partys:R5][req:party/party-payment:R4]")
{
    vm->Query(1, Pick(), lever, {});
    vm->Start(1, 72);
    const auto copy = homeActors.actors.at(second.actor).key.form;
    REQUIRE(vm->Native(72, lever).Plan({{"Game", "GetPlayer"}}).remote);
    host.Leave(ben);
    Frames();
    const auto script = vm->Native(72, lever);
    REQUIRE(script.cause.departed);
    CHECK(script.Plan({{"ObjectReference", "RemoveItem"}, copy, 15}).debit);
    CHECK(script.Plan({{"ObjectReference", "RemoveItem"}, copy, 26}).suppress);
    NativeCall give{{"ObjectReference", "AddItem"}, copy, 15};
    give.origin = RewardSource{.self = copy, .questFragment = true};
    QueueItem(31, give);
    RunItem(31, {kGold, 30, {}, 0x14});
    Frames();
    CHECK(homeBag.bag.at(goldStack) == 31);
    CHECK(thirdBag.bag.at(goldStack) == 35);
    const auto record = host.SavePoint();
    REQUIRE(record);
    CHECK(record->rewards == std::vector{Gift{kGold, 30}});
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

TEST_CASE_METHOD(ScriptGames, "A queued party fee outlives the buyer and a personal transfer ahead of it",
                 "[script-items][req:party/party-payment:R4][req:features/session:R4]")
{
    const auto cause = Pick();
    vm->Query(1, cause, 12, {});
    vm->Start(1, 72);
    holders.objects[innkeeper].handle = 22;
    QueueItem(31, {{"ObjectReference", "RemoveItem"}, 0x14, 15, innkeeper});
    holders.reading = true;
    RunItem(31, {kGold, 5, homeActors.actors.at(second.actor).key.form, innkeeper});
    vm->Removed(cause, kGold, 2);
    Frames();
    REQUIRE_FALSE(host.SavePoint());
    host.Leave(ben);
    holders.reading = false;
    Frames();
    CHECK(holders.writes == 0);
    CHECK(homeBag.bag[goldStack] == 0);
    CHECK(thirdBag.bag[goldStack] == 4);
    CHECK(host.SavePoint());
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
    REQUIRE(take.nextSeller == PlayerId{});
    vm->RememberSeller(11, *take.nextSeller);
    vm->Queue(5, DelayedScript{11, take.cause, take.debit, read.watch});
    Frames();
    const auto job = vm->Run(5, 11);
    REQUIRE(job);
    vm->Removed(job->cause, plant, 9, job->watch);
    Frames();
    CHECK(homeBag.bag[stack] == 2);
    CHECK(awayBag.bag[stack] == 1);
    CHECK(home.heard == std::vector<FakeScripts::Change>{{ben, plant, 6}, {ben, plant, -5}});

    NativeCall reward{{"ObjectReference", "AddItem"}, 0x14, 15};
    reward.origin = RewardSource{.self = 0x14, .questFragment = true};
    const auto paid = vm->Native(11, lever).Plan(reward);
    REQUIRE(paid.items);
    vm->Queue(6, DelayedScript{11, paid.cause, false, {}, false, paid.items});
    const auto gift = vm->Run(6, 11);
    REQUIRE(gift);
    vm->CompleteItem(*gift, {kGold, 7, {}, copy});
    Frames();
    CHECK(homeBag.bag.at(goldStack) == 8);
    CHECK(awayBag.bag.at(goldStack) == 12);
    CHECK(thirdBag.bag.at(goldStack) == 12);
}

// The sword box in RebelsCairn01. Only a copy's outfit exists on the host.
TEST_CASE_METHOD(ScriptGames, "A guest's delayed offering takes one real sword and returns it to that player once",
                 "[script-items][req:party/who-the-player-is:R2][req:general/once:R1]")
{
    constexpr uint32_t sword = 0x9fd50, chest = 0x1a001;
    const StackKey plain{ItemId{sword}};
    auto offered = plain;
    offered.name = "Offered";
    offered.health = 1.25f;
    offered.owner = ItemId{0x123};
    homeBag.bag[plain] = 2;
    awayBag.bag[offered] = 1;
    host.Items().StackChanged(plain.base);
    guest.Items().StackChanged(plain.base);
    holders.objects[chest].handle = 101;
    replicas.objects[chest].handle = 201;
    Frames();
    REQUIRE(host.HostItems()->CountStack(ben, offered) == 1);

    const auto copy = homeActors.actors.at(second.actor).key.form;
    vm->Query(1, vm->Event({lever, "OnActivate"}, {}), lever, std::array{copy});
    vm->Start(1, 71);
    const auto cause = vm->Stack(71);
    REQUIRE(cause);
    vm->Registered(lever, NativeKind{"Form", "RegisterForSingleUpdate"}.timer, *cause);
    vm->End(71);
    Frames(9);
    vm->Query(2, vm->Event({lever, "OnUpdate"}, {}), lever, {});
    vm->Start(2, 72);
    QueueItem(41, {{"ObjectReference", "RemoveItem"}, 0x14, sword, chest});
    QueueItem(42, {{"ObjectReference", "RemoveItem"}, copy, sword, chest});
    guest.Holders().Use({{chest, 201}});
    Frames(3);
    REQUIRE(holders.objects.at(chest).items.empty());
    holders.reading = true;
    RunItem(41, {plain.base, 1, copy, chest});
    RunItem(42, {plain.base, 1, copy, chest});
    CHECK_FALSE(host.SavePoint());
    Frames(7);
    CHECK_FALSE(host.SavePoint());
    CHECK(holders.writes == 0);
    CHECK(awayBag.bag[offered] == 1);
    holders.reading = false;
    Frames();
    CHECK(holders.objects.at(chest).items == Bag{{offered, 1}});
    CHECK(replicas.objects.at(chest).items == Bag{{offered, 1}});
    CHECK(holders.writes == 1);
    CHECK(awayBag.bag[offered] == 0);
    CHECK(homeBag.bag[plain] == 2);
    CHECK(host.HostItems()->CountStack(ben, offered) == 0);
    CHECK(host.SavePoint());

    QueueItem(43, {{"ObjectReference", "RemoveItem"}, chest, sword, 0x14});
    Frames(2);
    vm->End(72);
    RunItem(43, {plain.base, 1, chest, copy});
    Frames();
    CHECK(holders.objects.at(chest).items.empty());
    CHECK(replicas.objects.at(chest).items.empty());
    CHECK(holders.writes == 2);
    CHECK(awayBag.bag[offered] == 1);
    CHECK(awayBag.bag[plain] == 0);
    CHECK(homeBag.bag[plain] == 2);
    CHECK(host.HostItems()->CountStack(ben, offered) == 1);
}

TEST_CASE_METHOD(ScriptGames, "A script adds to the guest's bag and passes coins to the NPC without charging the party",
                 "[script-items][req:party/who-the-player-is:R2][req:party/each-players-own:R3]")
{
    const auto cause = Pick();
    vm->Query(1, cause, 12, {});
    vm->Start(1, 72);
    const auto copy = homeActors.actors.at(second.actor).key.form;
    auto& npc = holders.objects[innkeeper];
    npc.handle = 22;
    replicas.objects[innkeeper].handle = 33;
    // A discarded quest gift and a later private payment can reuse the functor address and stack.
    NativeCall gift{{"ObjectReference", "AddItem"}, copy, 15};
    gift.origin = RewardSource{.self = copy, .questFragment = true};
    QueueItem(31, gift);
    QueueItem(31, {{"ObjectReference", "AddItem"}, copy, 15});
    QueueItem(32, {{"ObjectReference", "RemoveItem"}, 0x14, 15, innkeeper});
    Frames();
    CHECK(awayBag.bag[goldStack] == 5);
    RunItem(31, {kGold, 4, {}, copy});
    RunItem(32, {kGold, 8, copy, innkeeper});
    holders.chunk = 3;
    holders.duringWrite = [&] { holders.reading = true; };
    Frames();
    CHECK(npc.items.at(goldStack) == 3);
    CHECK(awayBag.bag[goldStack] == 6);
    CHECK_FALSE(host.SavePoint());
    holders.duringWrite = {};
    holders.reading = false;
    Frames();
    CHECK(npc.items.at(goldStack) == 8);
    CHECK(awayBag.bag[goldStack] == 1);
    CHECK(holders.writes == 3);
    QueueItem(33, {{"ObjectReference", "RemoveItem"}, innkeeper, 15, copy});
    RunItem(33, {kGold, 20, innkeeper, copy});
    Frames(12);
    CHECK(npc.items.empty());
    CHECK(awayBag.bag[goldStack] == 9);
    CHECK(homeBag.bag[goldStack] == 1);
    CHECK(thirdBag.bag[goldStack] == 5);
    CHECK(holders.writes == 6);
    const auto saved = host.SavePoint();
    REQUIRE(saved);
    CHECK(saved->rewards.empty());
}

TEST_CASE_METHOD(ScriptGames, "A delayed deposit cannot charge the guest for a refused or replacement NPC",
                 "[script-items][req:general/once:R4]")
{
    vm->Query(1, Pick(), 12, {});
    vm->Start(1, 72);
    holders.objects[innkeeper].handle = 22;
    QueueItem(31, {{"ObjectReference", "RemoveItem"}, 0x14, 15, innkeeper});
    RunItem(31, {kGold, 5, homeActors.actors.at(second.actor).key.form, innkeeper});
    SECTION("native refusal")
    {
        holders.refuse = true;
    }
    SECTION("the actor is replaced during a reader wait")
    {
        holders.reading = true;
        Frames();
        homeActors.population = std::vector<NpcObservation>{{innkeeper, 123, Dressed({})}};
        holders.objects[innkeeper].handle = 123;
        Frames();
        holders.reading = false;
    }
    SECTION("the player leaves before a queued job can settle")
    {
        holders.reading = true;
        Frames();
        host.Leave(ben);
        holders.reading = false;
    }
    Frames();
    CHECK(holders.writes == 0);
    CHECK(homeBag.bag[goldStack] == 1);
    CHECK(awayBag.bag[goldStack] == 5);
    CHECK(host.SavePoint());
}

TEST_CASE_METHOD(ScriptGames, "An item added and consumed in one script stays ordered behind a reader",
                 "[script-items][req:party/who-the-player-is:R2]")
{
    constexpr uint32_t sword = 0x9fd50, chest = 0x1a001;
    const StackKey item{ItemId{sword}};
    const auto cause = Pick();
    vm->Query(1, cause, 12, {});
    vm->Start(1, 72);
    holders.objects[chest].handle = 23;
    holders.reading = true;
    QueueItem(1, {{"ObjectReference", "RemoveItem"}, 0x14, 15, chest});
    QueueItem(2, {{"ObjectReference", "AddItem"}, 0x14, sword});
    const auto copy = homeActors.actors.at(second.actor).key.form;
    RunItem(1, {kGold, 1, copy, chest});
    RunItem(2, {item.base, 3, {}, copy});
    vm->Removed(cause, item.base, 2);
    Frames();
    CHECK(awayBag.bag[item] == 0);
    const NativeCall read{{"ObjectReference", "GetItemCount"}, 0x14, sword};
    CHECK(vm->Native(72, 12).Plan(read).answer == 0);
    const bool revive = GENERATE(false, true);
    if (revive)
    {
        host.SetPlayer(ben, {second, false});
        Frames();
        const auto returned = NextLife(second);
        REQUIRE(returned);
        host.SetPlayer(ben, {*returned});
        awayActors.player = Dressed(*returned);
        Frames();
        REQUIRE(host.HostItems()->Player(ben).body == *returned);
    }
    holders.reading = false;
    Frames();
    CHECK(awayBag.bag[item] == 1);
    CHECK(host.HostItems()->CountStack(ben, item) == 1);
    if (!revive)
        CHECK(vm->Native(72, 12).Plan(read).answer == 1);
    CHECK(holders.objects.at(chest).items.at(goldStack) == 1);
}

TEST_CASE_METHOD(ScriptGames, "A script can hand one stack between two players without touching a copy's outfit",
                 "[script-items][req:party/each-players-own:R3]")
{
    const auto copy = homeActors.actors.at(second.actor).key.form;
    // This time PlayerRef really is the host. The copy is an explicit script variable.
    vm->Query(1, ScriptCause{world, {{}, {}, ana, first}}, lever, {});
    vm->Start(1, 72);
    QueueItem(61, {{"ObjectReference", "RemoveItem"}, copy, 15, 0x14});
    RunItem(61, {kGold, 4, copy, 0x14});
    Frames();
    CHECK(awayBag.bag[goldStack] == 1);
    CHECK(homeBag.bag[goldStack] == 5);
    QueueItem(62, {{"ObjectReference", "RemoveItem"}, 0x14, 15, copy});
    RunItem(62, {kGold, 3, 0x14, copy});
    Frames();
    CHECK(awayBag.bag[goldStack] == 4);
    CHECK(homeBag.bag[goldStack] == 2);
    CHECK(thirdBag.bag[goldStack] == 5);
    CHECK(holders.writes == 0);
    CHECK(host.HostItems()->CountStack(ana, goldStack) == 2);
    CHECK(host.HostItems()->CountStack(ben, goldStack) == 4);
    const auto records = host.SavePoint();
    REQUIRE(records);
    CHECK(records->rewards.empty());
}

TEST_CASE_METHOD(ScriptGames, "A peer cannot forge the host's delayed AddItem", "[script-items][req:general/once:R1]")
{
    Wire::Buffer bytes;
    Wire::Buffer::Writer writer(&bytes);
    Wire::Write(writer, world);
    MessageFrom<RequestScriptAction>({ScriptOp::Add, ben, second, {}, kGold, 100}).Serialize(writer);
    host.Bind(ben).Receive(bytes.ToString(writer.Size()));
    Frames();
    CHECK(awayBag.bag[goldStack] == 5);
    CHECK(host.HostItems()->CountStack(ben, goldStack) == 5);
}

TEST_CASE_METHOD(ScriptGames, "An oversized script withdrawal cannot take a later restock",
                 "[script-items][req:general/once:R1]")
{
    vm->Query(1, Pick(), 12, {});
    vm->Start(1, 72);
    auto& npc = holders.objects[innkeeper];
    npc.handle = 22;
    npc.items[goldStack] = 3;
    holders.chunk = 2;
    holders.duringWrite = [&] { holders.reading = true; };
    QueueItem(91, {{"ObjectReference", "RemoveItem"}, innkeeper, 15, 0x14});
    RunItem(91, {kGold, 20, innkeeper, homeActors.actors.at(second.actor).key.form});
    Frames();
    REQUIRE(npc.items.at(goldStack) == 1);
    npc.items[goldStack] += 7;
    holders.duringWrite = {};
    holders.reading = false;
    Frames(12);
    CHECK(npc.items.at(goldStack) == 7);
    CHECK(awayBag.bag.at(goldStack) == 8);
    CHECK(holders.writes == 2);
    CHECK(host.SavePoint());
}

TEST_CASE_METHOD(ScriptGames, "A story gift reaches both the living and the dead with one entry in the saved history",
                 "[script-items][party-items][purse][req:party/the-partys:R2]"
                 "[req:party/the-partys:R4][req:party/the-partys:R5]")
{
    const bool guestPicks = GENERATE(true, false);
    const auto cause = guestPicks ? Pick() : ScriptCause{world};
    vm->Query(1, cause, lever, {});
    vm->Start(1, 72);
    const auto recipient = guestPicks ? homeActors.actors.at(second.actor).key.form : 0x14;
    NativeCall give{{"ObjectReference", "AddItem"}, 0x14, 15};
    give.origin = RewardSource{.self = 0x14, .questFragment = true};
    QueueItem(31, give);
    RunItem(31, {kGold, 400, {}, recipient});
    REQUIRE_FALSE(host.SavePoint());
    Frames();
    CHECK(homeBag.bag.at(goldStack) == 401);
    CHECK(awayBag.bag.at(goldStack) == 405);
    CHECK(thirdBag.bag.at(goldStack) == 405);
    CHECK(homeBag.marked.empty());
    CHECK(awayBag.marked.empty());
    CHECK(thirdBag.marked.empty());
    const auto record = host.SavePoint();
    REQUIRE(record);
    CHECK(record->rewards == std::vector{Gift{kGold, 400}});
    REQUIRE(record->characters.size() == 3);
    for (const auto& progress : record->characters)
        CHECK(progress.receivedThrough == 1);
}

TEST_CASE_METHOD(ScriptGames, "A story payment survives the picker leaving at any point in AddItem",
                 "[departed-deed][script-items][req:party/the-partys:R2][req:party/the-partys:R5]")
{
    enum class Leave : uint8_t
    {
        BeforeCall,
        BeforeJob,
        BeforeOrder
    };
    const auto when = GENERATE(Leave::BeforeCall, Leave::BeforeJob, Leave::BeforeOrder);
    const auto leave = [&](Leave stage) {
        if (when == stage)
        {
            host.Leave(ben);
            Frames();
        }
    };
    vm->Query(1, Pick(), lever, {});
    vm->Start(1, 72);
    const auto copy = homeActors.actors.at(second.actor).key.form;
    NativeCall give{{"ObjectReference", "AddItem"}, 0x14, 15};
    give.origin = RewardSource{.self = 0x14, .questFragment = true};
    leave(Leave::BeforeCall);
    QueueItem(31, give);
    leave(Leave::BeforeJob);
    // A retired destination can no longer be resolved by Skyrim.
    const auto destination = when == Leave::BeforeCall ? 0x14U : when == Leave::BeforeJob ? 0U : copy;
    RunItem(31, {kGold, 400, {}, destination});
    leave(Leave::BeforeOrder);
    Frames();
    CHECK(homeBag.bag.at(goldStack) == 401);
    CHECK(thirdBag.bag.at(goldStack) == 405);
    const auto record = host.SavePoint();
    REQUIRE(record);
    CHECK(record->rewards == std::vector{Gift{kGold, 400}});
}

TEST_CASE_METHOD(ScriptGames, "Selling goods reserves one payment on that stack and never the next quest reward",
                 "[script-items][req:party/each-players-own:R4][req:party/the-partys:R5]")
{
    const auto cause = Pick();
    vm->Query(1, cause, lever, {});
    vm->Start(1, 72);
    const auto recipient = homeActors.actors.at(second.actor).key.form;
    const auto removal = vm->Native(72, lever).Plan({{"ObjectReference", "RemoveItem"}, 0x14, 26});
    REQUIRE(removal.nextSeller == ben);
    vm->RememberSeller(72, *removal.nextSeller);
    NativeCall give{{"ObjectReference", "AddItem"}, 0x14, 15};
    give.origin = RewardSource{.self = 0x14, .questFragment = true};
    QueueItem(31, give);
    RunItem(31, {kGold, 6, {}, recipient});
    Frames();
    CHECK(homeBag.bag.at(goldStack) == 1);
    CHECK(awayBag.bag.at(goldStack) == 11);
    CHECK(thirdBag.bag.at(goldStack) == 5);
    QueueItem(32, give);
    RunItem(32, {kGold, 8, {}, recipient});
    Frames();
    CHECK(homeBag.bag.at(goldStack) == 9);
    CHECK(awayBag.bag.at(goldStack) == 19);
    CHECK(thirdBag.bag.at(goldStack) == 13);
    const auto record = host.SavePoint();
    REQUIRE(record);
    CHECK(record->rewards == std::vector{Gift{kGold, 8}});
}

TEST_CASE_METHOD(ScriptGames, "A quest counting a placed chest never asks the host to open or roll it",
                 "[script-items][req:features/items:E1]")
{
    constexpr uint32_t chest = 0x1a001;
    holders.objects[chest].handle = 22;
    holders.untouched = chest;
    const auto cause = Pick();
    vm->Query(1, cause, 12, {});
    vm->Start(1, 72);
    const auto count = vm->Native(72, 12).Plan({{"ObjectReference", "GetItemCount"}, chest, 15});
    CHECK_FALSE(count.items);
    CHECK_FALSE(count.debit);
    CHECK_FALSE(count.answer);
    CHECK_FALSE(count.suppress);
    const auto observed = guest.ScriptInput()->Native(0, 12).Plan({{"ObjectReference", "GetItemCount"}, chest, 15});
    CHECK(observed.suppress);
    CHECK_FALSE(observed.items);
    Frames();
    CHECK(holders.untouched == chest);
    CHECK(holders.writes == 0);
}

TEST_CASE_METHOD(ScriptGames, "A guest's script takes part of the host's first roll before anyone opens the chest",
                 "[script-items][loot][req:features/items:E1][req:general/once:R1]")
{
    constexpr uint32_t chest = 0x1a001;
    constexpr uint32_t sword = 0x12eb7;
    auto blade = StackKey{ItemId{sword}};
    blade.health = 1.25f;
    holders.objects[chest].handle = 22;
    holders.untouched = chest;
    holders.rolls[chest] = {{blade, 2}};
    replicas.objects[chest].handle = 33;
    const auto cause = Pick();
    vm->Query(1, cause, 12, {});
    vm->Start(1, 72);
    QueueItem(42, {{"ObjectReference", "RemoveItem"}, chest, sword, 0x14});
    holders.reading = true;
    RunItem(42, {blade.base, 1, chest, homeActors.actors.at(second.actor).key.form});
    Frames();
    CHECK(holders.untouched == chest);
    CHECK(awayBag.CountStack(blade) == 0);
    holders.reading = false;
    Frames();
    CHECK(holders.untouched == 0);
    CHECK(holders.rolls.at(chest).at(blade) == 1);
    CHECK(holders.writes == 1);
    CHECK(host.HostItems()->CountStack(ben, blade) == 1);
    CHECK(awayBag.CountStack(blade) == 1);
    CHECK(replicas.objects.at(chest).items.empty());
    guest.Holders().Use({{chest, 33}});
    Frames();
    CHECK(replicas.objects.at(chest).items == Bag{{blade, 1}});
    CHECK(awayBag.CountStack(blade) == 1);
    CHECK(holders.writes == 1);
}

TEST_CASE_METHOD(ScriptGames, "A placed storage chest can start untouched, return late or never become readable",
                 "[script-items][req:party/who-the-player-is:R2][req:features/items:E5][req:features/tools:R2]")
{
    constexpr uint32_t chest = 0x1a001;
    const auto cause = Pick();
    vm->Query(1, cause, 12, {});
    vm->Start(1, 72);
    QueueItem(42, {{"ObjectReference", "RemoveItem"}, 0x14, 15, chest});
    RunItem(42, {kGold, 2, homeActors.actors.at(second.actor).key.form, chest});
    SECTION("the placed chest is first resolved after the script resumes")
    {
        Frames();
        CHECK_FALSE(host.SavePoint());
        holders.objects[chest].handle = 22;
        holders.untouched = chest;
        Frames();
        CHECK(holders.writes == 1);
        CHECK(holders.objects.at(chest).items.at(goldStack) == 2);
        CHECK(awayBag.bag.at(goldStack) == 3);
        CHECK(holders.exhausted.empty());
    }
    SECTION("a different player can take from an unrelated placed chest meanwhile")
    {
        constexpr HolderMenu other{0x1a003, 25};
        holders.objects[other.form].handle = other.handle;
        holders.objects.at(other.form).items[goldStack] = 4;
        Frames();
        host.Holders().Use({other});
        Frames();
        host.Holders().Use({other, HolderMove{HolderActions::Take, {goldStack, 2}}});
        Frames();
        CHECK(homeBag.bag.at(goldStack) == 3);
        CHECK(holders.objects.at(other.form).items.at(goldStack) == 2);
        CHECK_FALSE(host.SavePoint());
        holders.objects[chest].handle = 22;
        Frames();
        CHECK(holders.objects.at(chest).items.at(goldStack) == 2);
        CHECK(awayBag.bag.at(goldStack) == 3);
    }
    SECTION("a gift list closes and releases the transfer on the next frame")
    {
        holders.objects[chest].handle = 22;
        holders.gift = true;
        Frames();
        CHECK_FALSE(holders.gift);
        CHECK(holders.writes == 1);
        CHECK(awayBag.bag.at(goldStack) == 3);
    }
    SECTION("the list stays borrowed or the placed form never resolves")
    {
        holders.reading = GENERATE(true, false);
        Frames();
        CHECK_FALSE(host.SavePoint());
        static_cast<void>(guest.Tools().DrainChat());
        static_cast<void>(host.Tools().DrainChat());
        now += 31000;
        Frames();
        CHECK(holders.exhausted.size() == 1);
        const auto lines = guest.Tools().DrainChat();
        REQUIRE(lines.size() == 1);
        CHECK(lines.front().system);
        CHECK(lines.front().text.find("Gold") != std::string::npos);
        CHECK(host.Tools().DrainChat().empty());
        holders.reading = false;
        holders.objects[chest].handle = 22;
        Frames();
        CHECK(holders.writes == 0);
        CHECK(awayBag.bag.at(goldStack) == 5);
    }
    CHECK(host.SavePoint());
}

TEST_CASE_METHOD(ScriptGames, "A guest's sword reward runs once and equipping it on receipt earns no second sword",
                 "[party-items][script-items][req:party/the-partys:R4][req:party/which-player:R5]")
{
    const StackKey sword{ItemId{0x12eb7}};
    auto worn = sword;
    worn.worn = true;
    vm->Query(1, Pick(), lever, {});
    vm->Start(1, 72);
    const auto copy = homeActors.actors.at(second.actor).key.form;
    NativeCall give{{"ObjectReference", "AddItem"}, copy, 0x12eb7};
    give.origin = RewardSource{.self = copy, .questFragment = true};
    QueueItem(31, give);
    const bool equip = GENERATE(true, false);
    awayBag.reenter = [&] {
        if (equip && awayBag.bag[sword] == 1)
        {
            awayBag.bag[sword] = 0;
            awayBag.bag[worn] = 1;
            guest.Items().StackChanged(sword.base);
        }
    };
    RunItem(31, {sword.base, 1, {}, copy});
    Frames(24);
    CHECK(homeBag.bag.at(sword) == 1);
    CHECK(awayBag.bag.at(equip ? worn : sword) == 1);
    CHECK(thirdBag.bag.at(sword) == 1);
    CHECK(host.HostItems()->CountItem(ben, sword.base) == 1);
    CHECK(host.HostItems()->CountStack(ben, equip ? worn : sword) == 1);
    CHECK(homeBag.marked.empty());
    CHECK(awayBag.marked.empty());
    const auto record = host.SavePoint();
    REQUIRE(record);
    CHECK(record->rewards == std::vector{Gift{sword.base, 1}});
}

TEST_CASE_METHOD(ScriptGames, "A bystander's return of a dropped sword is a transfer to the finder alone",
                 "[party-items][script-items][req:party/the-partys:R4][req:features/items:E6]")
{
    const std::array aliases{AliasFact{0x1234, 2, 3, 8, false}};
    const StackKey sword{ItemId{0x12eb7}};
    REQUIRE(ClassifyGrant({.item = sword, .aliases = aliases, .operation = GrantOperation::Transfer,
                           .source = GrantSource::Holder, .cause = GrantCause::Story}) == Grant::ReturnedDrop);
    vm->Query(1, Pick(), lever, {});
    vm->Start(1, 72);
    auto& npc = holders.objects[innkeeper];
    npc.handle = 22;
    npc.items[sword] = 1;
    QueueItem(31, {{"ObjectReference", "RemoveItem"}, innkeeper, 0x12eb7, 0x14});
    RunItem(31, {sword.base, 1, innkeeper, homeActors.actors.at(second.actor).key.form});
    Frames();
    CHECK(npc.items.empty());
    CHECK(awayBag.bag.at(sword) == 1);
    CHECK(homeBag.bag[sword] == 0);
    CHECK(thirdBag.bag[sword] == 0);
    CHECK(awayBag.marked.empty());
    const auto save = host.SavePoint();
    REQUIRE(save);
    CHECK(save->rewards.empty());
}

TEST_CASE_METHOD(ScriptGames, "A filtered alias hears a guest's Nirnroot changes after its balance is visible",
                 "[party-items][item-events][req:party/who-the-player-is:R1][req:features/items:E5]")
{
    const StackKey root{ItemId{0x59b86}}, sword{ItemId{0x12eb7}};
    home.watched = root.base;
    awayBag.bag[root] = 3;
    awayBag.bag[sword] = 1;
    guest.Items().StackChanged(root.base);
    guest.Items().StackChanged(sword.base);
    Frames();
    const auto count = [&] { return vm->View()->balances->bags.at(ben).at(root.base); };
    REQUIRE(home.heard == std::vector<FakeScripts::Change>{{ben, root.base, 3}});
    CHECK(count() == 3);
    homeBag.bag[root] = 1;
    host.Items().StackChanged(root.base);
    Frames();
    CHECK(home.heard.size() == 1); // Skyrim already heard its local player.
    const bool fromChest = GENERATE(true, false);
    if (fromChest)
    {
        constexpr uint32_t chest = 0x1a001;
        holders.objects[chest].handle = 101;
        holders.objects[chest].items[root] = 2;
        replicas.objects[chest].handle = 201;
        guest.Holders().Use({{chest, 201}});
        Frames();
        guest.Holders().Use({{chest, 201}, HolderMove{HolderActions::Take, {root, 2}}});
    }
    else
    {
        awayBag.bag[root] -= 2;
        guest.Items().StackChanged(root.base);
    }
    Frames(12);
    REQUIRE(home.heard.size() == 2);
    CHECK(home.heard.back() == FakeScripts::Change{ben, root.base, fromChest ? 2 : -2});
    CHECK(count() == (fromChest ? 5 : 1));
    CHECK(away.heard.empty());
}

TEST_CASE_METHOD(ScriptGames, "A script consuming the party's last bound sword removes it from both players",
                 "[party-items][script-items][req:party/the-partys:R4]")
{
    StackKey sword{ItemId{0x12eb7}};
    sword.alias = AliasId(0x39645, 4);
    homeBag.objects[plate] = awayBag.objects[plate] = thirdBag.objects[plate] = true;
    homeBag.stacks[plate] = awayBag.stacks[plate] = thirdBag.stacks[plate] = {sword, 1};
    REQUIRE(guest.Items().PickUp(plate));
    Frames(12);
    REQUIRE(host.HostItems()->CountStack(ana, sword) == 1);
    REQUIRE(host.HostItems()->CountStack(ben, sword) == 1);
    const bool picked = GENERATE(true, false);
    const int twins = GENERATE(0, 1);
    // The host can already own a plain twin when the quest takes the guest's only sword.
    if (twins)
    {
        homeBag.bag[StackKey{sword.base}] = twins;
        host.Items().StackChanged(sword.base);
        Frames();
    }
    if (picked)
    {
        const auto cause = Pick();
        vm->Query(1, cause, lever, {});
        vm->Start(1, 72);
        const auto plan = vm->Native(72, lever).Plan({{"ObjectReference", "RemoveItem"}, 0x14, 0x12eb7});
        REQUIRE(plan.debit);
        vm->Removed(plan.cause, sword.base, 1, {});
    }
    else
    {
        // Skyrim ran the host's own unredirected RemoveItem.
        homeBag.bag.erase(sword);
        host.Items().StackChanged(sword.base);
    }
    Frames(16);
    CHECK(host.HostItems()->CountItem(ben, sword.base) == 0);
    CHECK(host.HostItems()->CountItem(ana, sword.base) == twins);
    CHECK(awayBag.bag[sword] == 0);
    CHECK(homeBag.bag[sword] == 0);
    CHECK(awayBag.bag[StackKey{sword.base}] == 0);
    CHECK(homeBag.bag[StackKey{sword.base}] == twins);
}

TEST_CASE_METHOD(ScriptGames, "A story dresses both players and their copies in removable Fine Clothes",
                 "[party-items][script-items][req:party/the-partys:R4][req:features/items:E12]")
{
    const StackKey clothes{ItemId{0xcee80}};
    auto worn = clothes;
    worn.worn = true;
    const bool onGuest = GENERATE(false, true);
    const auto self = onGuest ? homeActors.actors.at(second.actor).key.form : 0x14u;
    homeActors.player = Dressed(first);
    // Connect the fake bag's actual equip to the equipment sampled by each game's copy port.
    homeBag.dressed = [&](ItemId item) { homeActors.player->inventory = {{item, 1, true}}; };
    awayBag.dressed = [&](ItemId item) { awayActors.player->inventory = {{item, 1, true}}; };
    vm->Query(1, ScriptCause{world}, lever, {});
    vm->Start(1, 72);
    NativeCall call{{"Actor", "EquipItem"}, self, 0xcee80};
    call.kind.task = NativeTask::Dress;
    call.origin = RewardSource{.self = self, .questFragment = true};
    const auto plan = vm->Native(72, lever).Plan(call);
    REQUIRE(plan.items);
    REQUIRE(plan.items->operation == ScriptOp::Dress);
    CHECK(plan.items->player == (onGuest ? ben : ana));
    awayBag.reader = true;
    vm->Dress(plan);
    Frames(12);
    REQUIRE(homeBag.bag.at(worn) == 1);
    CHECK_FALSE(awayBag.bag.contains(worn));
    awayBag.reader = false;
    guest.Items().ReadersFinished();
    Frames(30);
    const std::vector<Garment> outfit{{clothes.base, 1, true}};
    CHECK(homeActors.actors.at(second.actor).inventory == outfit);
    CHECK(awayActors.actors.at(first.actor).inventory == outfit);
    for (const auto player : {ana, ben})
    {
        CHECK(host.HostItems()->CountItem(player, clothes.base) == 1);
        CHECK(host.HostItems()->CountStack(player, worn) == 1);
    }
    CHECK(awayBag.bag.at(worn) == 1);
    CHECK(awayBag.bag[clothes] == 0);
    // A second EquipItem finds the clothes already worn. It must not add another copy.
    const auto homeWrites = homeBag.adjustments;
    const auto awayWrites = awayBag.adjustments;
    vm->Dress(plan);
    Frames(15);
    CHECK(homeBag.adjustments == homeWrites);
    CHECK(awayBag.adjustments == awayWrites);
    CHECK(awayBag.bag.at(worn) == 1);
    CHECK(host.HostItems()->CountItem(ben, clothes.base) == 1);
}

TEST_CASE_METHOD(ScriptGames, "A guest deed's forced restraint targets the stand-in and gives nobody an outfit",
                 "[script-items][req:party/who-the-player-is:R2][req:features/items:E16]")
{
    const auto copy = homeActors.actors.at(second.actor).key;
    const auto event = vm->Event({lever, "OnActivate"}, {});
    REQUIRE(event);
    vm->Query(10, event, lever, std::array{copy.form});
    vm->Start(10, 72);
    NativeCall call{{"Actor", "EquipItem"}, 0x14, 0xcee80};
    call.kind.task = NativeTask::Dress;
    call.origin = RewardSource{.self = call.self, .questFragment = true};
    call.preventRemoval = true;
    const auto plan = vm->Native(72, lever).Plan(call);
    REQUIRE_FALSE(plan.suppress);
    REQUIRE_FALSE(plan.items);
    REQUIRE(plan.remote);
    // Dispatch substitutes this actor into PlayerRef before invoking Skyrim's original 54661.
    const auto view = vm->View();
    const auto* member = ScriptCallbacks::Character(*view, plan.cause);
    REQUIRE(member);
    CHECK(member->copy == copy);
    CHECK(member->player == ben);
    Frames(15);
    for (const auto player : {ana, ben, cy})
        CHECK(host.HostItems()->CountItem(player, ItemId{call.form}) == 0);
    CHECK_FALSE(homeBag.bag.contains(StackKey{ItemId{call.form}}));
    CHECK_FALSE(awayBag.bag.contains(StackKey{ItemId{call.form}}));
}

TEST_CASE("A guest's transformation starts a local quest and keeps its stages and alias off the journal",
          "[scripts][system-quests][req:party/each-players-own:R9]")
{
    constexpr uint32_t transformation = 0x020071d0;
    ScriptGames games({}, {{transformation, {"DLC1PlayerVampireQuest", false, true}}});
    const auto guest = games.guest.ScriptInput();
    const auto journal = games.guest.JournalInput();
    constexpr uint64_t playerEffect = 0x2001200000014;
    const auto cause = guest->Event({playerEffect, "OnEffectStart"}, {});
    REQUIRE(cause);
    guest->Query(12, cause, playerEffect, {});
    guest->Start(12, 13);
    NativeCall start{{"Quest", "Start"}, transformation};
    start.bodyQuest = guest->BodyQuest(transformation);
    const auto call = guest->Native(13, playerEffect).Plan(start);
    CHECK_FALSE(call.suppress);
    CHECK(call.cause.personal);
    guest->End(13);
    games.Frames();
    CHECK_FALSE(journal->Shared(transformation));
    CHECK_FALSE(journal->Shared(0x2ba16));
    CHECK(journal->Shared(0x5c625));
    CHECK(games.host.JournalInput()->Shared(transformation));
    const auto update = guest->Event({0xffff020071d0, "OnUpdate"}, {});
    REQUIRE(update);
    CHECK(update->line.character == second);
    CHECK(update->personal);
    const auto local = games.vm->Event({0x2001200000014, "OnEffectStart"}, {});
    REQUIRE(local);
    CHECK(local->line.character == first);
    const auto change = guest->Event({0x0003020071d0, "OnRaceSwitchComplete"}, {});
    REQUIRE(change);
    CHECK(change->personal);
    CHECK_FALSE(guest->Event({0x00030005c625, "OnRaceSwitchComplete"}, {}));
}

TEST_CASE("A call from a player effect cannot turn an objective-free world controller into a private quest",
          "[scripts][system-quests][req:party/each-players-own:R9]")
{
    constexpr uint32_t controller = 0x04000111, privateQuest = 0x04000112;
    constexpr uint64_t effect = 0x2001200000014;
    ScriptGames games({}, {{controller, {"WeatherController"}}, {privateQuest, {"NewNeed", true}}});
    const auto vm = games.guest.ScriptInput();
    const auto cause = vm->Event({effect, "OnEffectStart"}, {});
    REQUIRE(cause);
    vm->Query(12, cause, effect, {});
    vm->Start(12, 13);
    const auto invocation = vm->Native(13, effect, controller);
    REQUIRE(invocation.cause.personal);
    CHECK_FALSE(invocation.bodyQuest);
    CHECK(invocation.Plan({{"Quest", "Start"}, controller}).suppress);
    vm->End(13);
    games.Frames();
    CHECK(games.guest.JournalInput()->Shared(controller));
    CHECK_FALSE(vm->Event({0xffff04000111, "OnUpdate"}, {}));
    CHECK_FALSE(games.guest.JournalInput()->Shared(privateQuest));
    CHECK(vm->Event({0xffff04000112, "OnUpdate"}, {}));
    CHECK(vm->PersonalStatus().learned == std::vector{privateQuest});
    CHECK(games.vm->PersonalStatus().learned.empty());
}

TEST_CASE_METHOD(ScriptGames, "Only a live guest's body quest can request a stage it references in the shared story",
                 "[scripts][system-quests][req:party/each-players-own:R9]")
{
    const auto calls = guest.ScriptInput();
    const auto cause = calls->Event({0x2001200000014, "OnEffectStart"}, {});
    REQUIRE(cause);
    const auto source = GENERATE(kVampireQuest, kWerewolfQuest);
    const auto target = GENERATE(0x5c625u, 0x05003322u);
    const StageRequest request{source, target, 25};
    home.stages.insert({target, 25});
    calls->RequestStage(*cause, source, target, 25);
    Frames();
    CHECK(home.advanced.empty()); // No such property on the source script.
    home.links.insert({source, target});
    auto stale = *cause;
    stale.line.character = first;
    calls->RequestStage(stale, source, target, 25);
    calls->RequestStage(*cause, source, target, 200); // Not a stage on this target.
    calls->RequestStage(*cause, target, source, 25);
    calls->RequestStage(*cause, source, target, 65561); // Cannot wrap to 25.
    Frames();
    CHECK(home.advanced.empty());
    calls->RequestStage(*cause, source, target, 25);
    calls->RequestStage(*cause, source, target, 25);
    Frames();
    CHECK(home.advanced == std::vector{request});
    CHECK(away.advanced.empty());
    CHECK(guest.JournalInput()->Shared(target));
}

TEST_CASE("A deed reaches a mod's personal helper only on a guest that owns that quest",
          "[scripts][system-quests][req:party/each-players-own:R9]")
{
    const BodyMethod method{0x04000072, "FormShift", "BeginShift",
                            {{ArgumentKind::Player}, {ArgumentKind::Integer, 3}, {ArgumentKind::Boolean, 1}}};
    const FakeScripts::Installed records{{method.quest, {"FormShiftQuest", true}}};
    const bool installed = GENERATE(false, true);
    ScriptGames games(records, installed ? records : FakeScripts::Installed{});
    auto invocation = games.vm->Native(1, lever, method.quest);
    REQUIRE(invocation.bodyQuest);
    REQUIRE_FALSE(invocation.CheckActor(games.homeActors.actors.at(second.actor).key.form));
    CHECK_FALSE(games.vm->InvokeBody(invocation.cause, method));
    games.Frames();
    CHECK(games.home.actions.empty());
    if (installed)
        CHECK(games.away.actions == std::vector{method});
    else
    {
        CHECK(games.away.actions.empty());
        CHECK_FALSE(games.guest.ScriptInput()->BodyQuest(method.quest));
        CHECK(games.guest.ScriptInput()->PersonalStatus().Count(BodyDrop::Owner) == 1);
    }
}

TEST_CASE_METHOD(ScriptGames, "A personal method queued with a respawn starts on the new player life",
                 "[scripts][system-quests][req:party/each-players-own:R9]")
{
    const ActorLife next{second.actor, LifeId{2}};
    const BodyMethod feed{kVampireQuest, "PlayerVampireQuestScript", "VampireFeed", {}};
    const auto receiver = guest.ScriptInput();
    constexpr uint64_t quest = 0xffff00000000ULL | kVampireQuest;
    REQUIRE(receiver->BodyQuest(quest));
    // DispatchMethodCall creates the VM query immediately. Its stack can start on a later frame.
    away.onInvoke = [&](const BodyMethod& method) { receiver->Query(1, {}, quest, {}, method.name); };
    Session wire(world, ana, ana);
    REQUIRE(wire.Admit(ana));
    REQUIRE(wire.Admit(ben));
    HostOutput out(wire);
    out.SendTo(ben, MessageFrom<NotifyPlayerLife>(next));
    out.SendTo(ben, MessageFrom<NotifyBodyCall>({second, feed}));
    out.SendTo(ben, MessageFrom<NotifyBodyCall>({next, feed}));
    for (auto& packet : wire.Outgoing())
        guest.Bind(ana).Receive(std::move(packet.bytes));
    awayActors.player = Dressed(next);
    guest.UpdateAt(now + 16);
    guest.BetweenFrames();
    REQUIRE(away.actions == std::vector{feed});
    receiver->Start(1, 2);
    const auto call = receiver->Native(2, quest);
    CHECK(call.cause.personal);
    CHECK(call.cause.line.character == next);
    receiver->End(2);
}

TEST_CASE_METHOD(ScriptGames, "An unsupported guest call affects neither body and a refused delivery is counted once",
                 "[scripts][system-quests][req:party/each-players-own:R9]")
{
    const BodyMethod method{kVampireQuest, "BodyQuestScript", "Enter", {}};
    const auto cause = vm->Event({lever, "OnActivate"}, {});
    REQUIRE(cause);
    vm->Query(1, cause, lever, std::array{homeActors.actors.at(second.actor).key.form});
    vm->Start(1, 2);
    const auto deed = vm->Native(2, lever, kVampireQuest);
    REQUIRE(deed.cause.line.character == second);
    for (int i = 0; i < 3; ++i)
        CHECK_FALSE(vm->InvokeBody(deed.cause, method, BodyDrop::Result));
    Frames();
    CHECK(home.actions.empty());
    CHECK(away.actions.empty());
    CHECK(vm->PersonalStatus().Count(BodyDrop::Result) == 3);
    CHECK(home.warnings == std::vector{BodyDrop::Result});
    away.acceptMethod = false;
    CHECK_FALSE(vm->InvokeBody(deed.cause, method));
    vm->End(2);
    Frames();
    const auto receiver = guest.ScriptInput();
    CHECK(receiver->PersonalStatus().Count(BodyDrop::Rejected) == 1);
    CHECK(away.warnings == std::vector{BodyDrop::Rejected});
    away.acceptMethod = true;
    Frames();
    CHECK(away.actions.empty());
    CHECK_FALSE(vm->InvokeBody(deed.cause, method));
    Frames();
    CHECK(away.actions == std::vector{method});
}

TEST_CASE_METHOD(ScriptGames, "The stage request limit counts excess unique writes and resets after presentation",
                 "[scripts][system-quests][req:party/each-players-own:R9]")
{
    const auto calls = guest.ScriptInput();
    const auto cause = calls->Event({0x2001200000014, "OnEffectStart"}, {});
    REQUIRE(cause);
    constexpr uint32_t target = 0x5010023;
    home.links.insert({kVampireQuest, target});
    for (uint32_t stage = 1; stage <= 17; ++stage)
    {
        home.stages.insert({target, stage});
        calls->RequestStage(*cause, kVampireQuest, target, stage);
    }
    calls->RequestStage(*cause, kVampireQuest, target, 1);
    Frames();
    CHECK(home.advanced.size() == 16);
    CHECK(vm->PersonalStatus().Count(BodyDrop::StageLimit) == 1);
    CHECK(home.warnings == std::vector{BodyDrop::StageLimit});
    calls->RequestStage(*cause, kVampireQuest, target, 17);
    Frames();
    CHECK(home.advanced.size() == 17);
    CHECK(vm->PersonalStatus().Count(BodyDrop::StageLimit) == 1);
}

TEST_CASE_METHOD(ScriptGames, "A guest placement waits for the exact host actor and returns the ready local copy",
                 "[scripts][summon][req:general/same-on-every-game:R4][req:features/actors:E8]")
{
    constexpr WaitingStack stack{42, 101};
    constexpr ScriptPlacement what{.base = 0x1e7d5, .actor = true};
    constexpr ObjectAddress made{0xff010045, 777};
    home.onPlace = [&](const ActorKey&, const ScriptPlacement&) {
        homeActors.population->push_back({made.form, made.handle, std::nullopt});
        return CreatedReference{made, true};
    };
    Place(stack, what);
    Frames();
    REQUIRE(home.placements.size() == 1);
    CHECK(home.placements.front() == std::pair{homeActors.actors.at(second.actor).key, what});
    Frames(20); // Created, no reportable model yet.
    CHECK(away.placed.empty());
    CHECK(away.placements.empty());
    auto& npc = homeActors.population->back();
    npc.actor = Dressed({});
    npc.actor->looks.base = what.base;
    SECTION("Discovery precedes construction of the guest model")
    {
        awayActors.refuse = BuildStep::Create;
        Frames(12);
        CHECK(away.placed.empty());
        awayActors.refuse.reset();
        Frames(20);
        const auto id = NpcSubject(made.form);
        REQUIRE(awayActors.actors.contains(id));
        const auto& copy = awayActors.actors.at(id).key;
        CHECK(awayActors.actors.at(id).looks.base == what.base);
        CHECK(std::ranges::count_if(awayActors.actors, [&](const auto& row) {
            return row.second.looks.base == what.base;
        }) == 1);
        REQUIRE(copy.form != made.form);
        REQUIRE(away.placed.size() == 1);
        CHECK(away.placed.front().first == stack);
        CHECK(away.placed.front().second.actor == copy);
        now += 6000;
        Frames();
        CHECK(home.discarded.empty());
        CHECK(away.placed.front().second.object == ObjectAddress{});
        CHECK(awayActors.created.at(id) == CopyKind::Created);
        CHECK(home.placements.size() == 1);
    }
    SECTION("The accepted copy retires if its Keep loses the race with host expiry")
    {
        home.onDiscard = [&](const CreatedReference& aCreated) {
            REQUIRE(aCreated.address == made);
            homeActors.population->pop_back();
        };
        for (int frame = 0; frame < 20 && away.placed.empty(); ++frame)
            Frames(1);
        REQUIRE(away.placed.size() == 1);
        REQUIRE(away.placed.front().second.actor);
        REQUIRE(home.discarded.empty());
        // ReturnPlacement queued Keep on the guest. Hold it until the host deadline.
        now += 5100;
        if (GENERATE(false, true))
        {
            // The other order delivers Keep in the very frame that discovers expiry.
            host.UpdateAt(now);
            host.BetweenFrames();
            homeActors.Render();
        }
        Frames(24);
        CHECK(home.discarded.size() == 1);
        CHECK(away.placed.size() == 1);
        CHECK_FALSE(awayActors.actors.contains(NpcSubject(made.form)));
    }
    SECTION("An answer without a usable guest model retires only its original spawn")
    {
        awayActors.refuse = BuildStep::Create;
        Frames(16);
        REQUIRE(away.placed.empty());
        now += 5100;
        Frames();
        CHECK(away.placed == std::vector{std::pair{stack, LocalPlacement{}}});
        REQUIRE(home.discarded.size() == 1);
        CHECK(home.discarded.front().address == made);
        CHECK(home.discarded.front().actor);
    }
    SECTION("An expired VM stack cannot accept a reference even if the model is ready")
    {
        away.resumePlacement = false;
        Frames(30);
        REQUIRE(away.placed.empty());
        REQUIRE(home.discarded.size() == 1);
        CHECK(home.discarded.front().address == made);
    }
    SECTION("A different handle recycles the host form before announcement")
    {
        ++npc.handle;
        Frames(18);
        REQUIRE(awayActors.actors.contains(NpcSubject(made.form)));
        now += 5100;
        Frames();
        CHECK(away.placed == std::vector{std::pair{stack, LocalPlacement{}}});
    }
}

TEST_CASE_METHOD(ScriptGames, "A guest leaving during PlaceAtMe resumes its original stack with None exactly once",
                 "[scripts][summon][req:general/once:R4]")
{
    constexpr WaitingStack stack{44, 103};
    Place(stack, {.base = 0x3b});
    SECTION("Before the worker post is sent")
    {
        CHECK(guest.ScriptInput()->Stack(stack.instance).has_value());
    }
    SECTION("After sending but before receiving a host result")
    {
        guest.UpdateAt(++now);
        guest.BetweenFrames();
        guest.UpdateAt(++now);
    }
    SECTION("The VM has already been replaced")
    {
        guest.AbandonWorld();
        REQUIRE(guest.ReleaseWorld());
        CHECK(guest.ScriptInput()->WaitForPlacement(stack, {}) == ScriptPost::Replaced);
        CHECK(away.placed.empty());
        return;
    }
    REQUIRE(guest.ReleaseWorld());
    CHECK(guest.ScriptInput()->WaitForPlacement(stack, {}) == ScriptPost::Refused);
    REQUIRE(guest.ReleaseWorld());
    CHECK(away.placed == std::vector{std::pair{stack, LocalPlacement{}}});
    CHECK(home.placements.empty());
}

TEST_CASE_METHOD(ScriptGames, "PlaceAtMe returns a born object only to the stack that asked for it",
                 "[scripts][summon][req:general/same-on-every-game:E4][req:general/once:R1]")
{
    constexpr WaitingStack stack{44, 103};
    constexpr ScriptPlacement marker{.base = 0x3b, .disabled = true};
    home.onPlace = [&](const ActorKey&, const ScriptPlacement& aWhat) {
        auto& made = homeWorld.Put(0xff010023, ObjectKind::Other);
        made.base = aWhat.base;
        made.state.flags.disabled = aWhat.disabled;
        host.Objects().Inputs()->Created(made.address);
        return CreatedReference{made.address};
    };
    Place(stack, marker);
    SECTION("An actual copy with its own local form")
    {
        Frames(18);
        REQUIRE(home.placements.size() == 1);
        CHECK(home.placements.front().second == marker);
        REQUIRE(awayWorld.births.size() == 1);
        const auto& twin = awayWorld.At(awayWorld.births.front());
        REQUIRE(twin.address.form != 0xff010023);
        CHECK(twin.state.flags.disabled);
        REQUIRE(away.placed.size() == 1);
        CHECK(away.placed.front().first == stack);
        CHECK_FALSE(away.placed.front().second.actor);
        CHECK(away.placed.front().second.object == twin.address);
        CHECK_FALSE(guest.ScriptInput()->DisablePlaced(stack, twin.address.form));
    }
    SECTION("A stack retired before its worker post was collected")
    {
        guest.ScriptInput()->End(stack.instance);
        Frames();
        CHECK(home.placements.empty());
        CHECK(away.placed.empty());
    }
    SECTION("A native refusal is an immediate None")
    {
        home.onPlace = {};
        Frames();
        CHECK(away.placed == std::vector{std::pair{stack, LocalPlacement{}}});
    }
}

TEST_CASE_METHOD(ScriptGames, "Only a live guest can place at its body and a repeated ticket creates nothing",
                 "[scripts][summon][req:general/once:R1][req:general/same-on-every-game:R4]")
{
    const auto send = [&](const ScriptPlace& aRequest) {
        Wire::Buffer bytes;
        Wire::Buffer::Writer writer(&bytes);
        Wire::Write(writer, world);
        MessageFrom<RequestScriptPlace>(aRequest).Serialize(writer);
        host.Bind(ben).Receive(bytes.ToString(writer.Size()));
    };
    constexpr ScriptPlacement marker{.base = 0x3b};
    send({first, 1, marker});
    send({third, 2, marker});
    send({second, 3, {.base = 0xff000123}});
    send({second, 4, {.base = 0x3b, .persistent = true}});
    Frames();
    CHECK(home.placements.empty());
    send({second, 5, marker});
    send({second, 5, marker});
    Frames();
    send({second, 5, marker});
    Frames();
    CHECK(home.placements == std::vector{std::pair{homeActors.actors.at(second.actor).key, marker}});
    CHECK(away.placed.empty()); // No local stack was waiting for these packets.
}

TEST_CASE_METHOD(ScriptGames, "An old placement result cannot resume a new stack using the same number",
                 "[scripts][summon][req:general/once:R4]")
{
    constexpr WaitingStack previous{42, 101}, next{42, 102};
    constexpr ObjectAddress made{0xff010045, 777};
    home.onPlace = [&](const ActorKey&, const ScriptPlacement&) { return CreatedReference{made, true}; };
    Place(previous, {.base = 0x1e7d5, .actor = true});
    Frames();
    REQUIRE(home.placements.size() == 1);
    guest.ScriptInput()->End(previous.instance);
    home.onPlace = {};
    Place(next, {.base = 0x3b});
    Frames();
    CHECK(away.placed == std::vector{std::pair{next, LocalPlacement{}}});
    homeActors.population->push_back({made.form, made.handle, Dressed({})});
    Frames(24);
    REQUIRE(awayActors.actors.contains(NpcSubject(made.form)));
    CHECK(home.placements.size() == 2);
    CHECK(away.placed == std::vector{std::pair{next, LocalPlacement{}}});
}

TEST_CASE_METHOD(ScriptGames, "The vampire's script gets one host-created marker and disables that exact replica",
                 "[vampirism][system-quests][req:party/each-players-own:R9]")
{
    constexpr uint32_t remote = 0xff001244;
    constexpr WaitingStack call{8, 100, 20};
    const auto base = GENERATE(0x3bu, 0x5008855u);
    CreateMarker(remote);
    const auto input = guest.ScriptInput();
    Place(call, {.base = base});
    CHECK(input->WaitForPlacement(call, {second, 0, {.base = base}}) == ScriptPost::Refused);
    Frames(16);
    REQUIRE(home.placements.size() == 1);
    REQUIRE(awayWorld.births.size() == 1);
    const auto local = awayWorld.births.front();
    CHECK(remote != local);
    CHECK(homeWorld.At(remote).base == base);
    CHECK(awayWorld.At(local).base == base);
    CHECK(awayWorld.At(local).state.pose == homeWorld.actorPlaces.at(second.actor));
    REQUIRE(away.placed.size() == 1);
    CHECK(away.placed.front().first == call);
    CHECK(away.placed.front().second.object == awayWorld.At(local).address);
    CHECK_FALSE(input->DisablePlaced({8, 101, 20}, local));
    CHECK_FALSE(input->DisablePlaced({8, 100, 21}, local));
    CHECK_FALSE(input->DisablePlaced(call, remote));
    REQUIRE(input->DisablePlaced(call, local));
    input->End(call.instance);
    Frames();
    CHECK(homeWorld.At(remote).state.flags.disabled);
    CHECK(awayWorld.At(local).state.flags.disabled);
    CHECK(away.placed.size() == 1);
    CHECK_FALSE(input->DisablePlaced(call, local));
}

TEST_CASE_METHOD(ScriptGames, "An unavailable marker releases the guest script once without a phantom object",
                 "[vampirism][system-quests][req:party/each-players-own:R9]")
{
    constexpr WaitingStack call{8, 100, 20};
    Place(call, {.base = 0x12234});
    Frames(10);
    CHECK(away.placed == std::vector{std::pair{call, LocalPlacement{}}});
    CHECK(homeWorld.births.empty());
    CHECK(awayWorld.births.empty());
}

TEST_CASE_METHOD(ScriptGames, "A late placement cannot resume a guest stack after the marker deadline",
                 "[vampirism][system-quests][req:party/each-players-own:R9]")
{
    constexpr uint32_t remote = 0xff001244;
    constexpr WaitingStack call{12, 200, 30};
    CreateMarker(remote);
    Place(call, {.base = 0x3b});
    for (int i = 0; i < 10 && home.placements.empty(); ++i)
        Frames(1);
    REQUIRE(home.placements.size() == 1);
    REQUIRE(away.placed.empty());
    now += 5001;
    guest.UpdateAt(now);
    guest.BetweenFrames();
    CHECK(away.placed == std::vector{std::pair{call, LocalPlacement{}}});
    Frames(12);
    CHECK(homeWorld.At(remote).state.flags.disabled);
    CHECK(homeWorld.At(remote).state.flags.deleted);
    REQUIRE(home.discarded.size() == 1);
    CHECK(away.placed.size() == 1);
}

TEST_CASE_METHOD(ScriptGames, "A guest cannot use a completed ticket to disable a replacement at the same form",
                 "[vampirism][system-quests][req:general/once:R4]")
{
    constexpr uint32_t remote = 0xff001244;
    constexpr WaitingStack call{12, 200, 30};
    CreateMarker(remote);
    Place(call, {.base = 0x3b});
    Frames(16);
    REQUIRE(away.placed.size() == 1);
    const auto address = away.placed.front().second.object;
    REQUIRE(address.handle);
    auto& fresh = homeWorld.At(remote);
    ++fresh.address.handle;
    host.Objects().Inputs()->Created(fresh.address);
    REQUIRE(guest.ScriptInput()->DisablePlaced(call, address.form));
    Frames(12);
    CHECK_FALSE(homeWorld.At(remote).state.flags.disabled);
}

TEST_CASE_METHOD(ScriptGames, "Ungrien's persuade reads and increments only the picker across VM waits",
                 "[scripts][player-stats][req:party/each-players-own:R2]")
{
    constexpr WaitingStack stack{77, 401, 12};
    vm->Query(5, Pick(), lever, {});
    vm->Start(5, stack.instance);
    home.stats["Bribes"] = 0;
    away.stats = {{"Persuasions", 4}, {"Bribes", 3}, {"Intimidations", 1}};
    const auto invoke = [&](const char* method, const char* name, int32_t amount = 0) {
        const NativeKind kind{"Game", method};
        const auto plan = vm->Native(stack.instance, lever).Plan({kind});
        REQUIRE(plan.remote);
        REQUIRE_FALSE(plan.suppress);
        REQUIRE(vm->WaitForStat(stack, plan.cause, {kind.stat, name, amount}) == ScriptPost::Queued);
        Frames();
    };
    away.delayStat = true;
    invoke("IncrementStat", "Persuasions", 1);
    REQUIRE(away.delayed);
    CHECK(home.numberReturns.empty());
    away.delayed->done = true;
    away.delayStat = false;
    Frames();
    REQUIRE(home.numberReturns.size() == 1);
    CHECK_FALSE(home.numberReturns.front().second);
    invoke("QueryStat", "Bribes");
    invoke("QueryStat", "Intimidations");
    REQUIRE(home.numberReturns.size() == 3);
    CHECK(home.numberReturns[1].first == stack);
    CHECK(home.numberReturns[1].second == 3);
    CHECK(home.numberReturns[2].second == 1);
    invoke("AddAchievement", "", 28);
    REQUIRE(away.statCalls.size() == 4);
    CHECK(away.statCalls.back().kind == StatKind::Achievement);
    CHECK(away.statCalls.back().amount == 28);
    CHECK(away.stats.at("Persuasions") == 5);
    CHECK(home.statCalls.empty());
    CHECK(away.numberReturns.empty());
    CHECK(host.StoryRewardCount() == 0);
}

TEST_CASE_METHOD(ScriptGames, "Only the guest asked can release a stat read, once and on its original stack",
                 "[scripts][player-stats][req:party/each-players-own:R2][req:general/once:R4]")
{
    constexpr WaitingStack stack{77, 401, 12};
    const auto cause = Pick();
    away.delayStat = true;
    REQUIRE(vm->WaitForStat(stack, cause, {StatKind::Query, "Bribes"}) == ScriptPost::Queued);
    Frames();
    REQUIRE(away.statCalls.size() == 1);
    const auto ticket = away.statCalls.front().ticket;
    const auto answer = [&](PlayerId sender, ActorLife body, int32_t value) {
        Session source(world, sender, ana);
        source.Send(MessageFrom<RequestStatResult>({ticket, body, value}));
        for (auto& packet : source.Outgoing())
            host.Bind(sender).Receive(std::move(packet.bytes));
    };
    answer(cy, second, 53);
    answer(ben, first, 42);
    Frames();
    CHECK(home.numberReturns.empty());
    int32_t expected{};
    SECTION("Only the first valid result reaches the waiting script")
    {
        answer(ben, second, 3);
        answer(ben, second, 4);
        expected = 3;
    }
    SECTION("Leaving before the answer defaults it, including future reads on that deed")
    {
        host.Leave(ben);
        Frames();
        const auto later = ScriptInvocation{vm->View(), cause}.Plan({{"Game", "QueryStat"}});
        CHECK(later.suppress);
        CHECK(home.statCalls.empty());
    }
    SECTION("An unresponsive VM does not hold the stack or a save forever")
    {
        now += 5100;
    }
    SECTION("Stack destruction discards both the wait and its eventual reply")
    {
        vm->End(stack.instance);
        answer(ben, second, 3);
        Frames();
        CHECK(home.numberReturns.empty());
        return;
    }
    Frames();
    REQUIRE(away.delayed);
    away.delayed->done = true;
    Frames();
    REQUIRE(home.numberReturns.size() == 1);
    CHECK(home.numberReturns.front().first == stack);
    CHECK(home.numberReturns.front().second == expected);
}

TEST_CASE_METHOD(ScriptGames, "A stat wait closes on VM refusal, world exit or replacement",
                 "[scripts][player-stats][req:party/each-players-own:R2]")
{
    constexpr WaitingStack stack{78, 402, 12};
    const auto cause = Pick();
    REQUIRE(vm->WaitForStat(stack, cause, {StatKind::Query, "Bribes"}) == ScriptPost::Queued);
    SECTION("A local refusal answers immediately")
    {
        away.refuseStat = true;
        Frames();
        REQUIRE(away.statCalls.size() == 1);
    }
    SECTION("A live host leaving returns zero even before submission")
    {
        REQUIRE(host.ReleaseWorld());
        REQUIRE(host.ReleaseWorld());
    }
    SECTION("A replaced VM never receives the old return")
    {
        host.AbandonWorld();
        REQUIRE(host.ReleaseWorld());
        CHECK(home.numberReturns.empty());
        return;
    }
    REQUIRE(home.numberReturns.size() == 1);
    CHECK(home.numberReturns.front().first == stack);
    CHECK(home.numberReturns.front().second == 0);
}
