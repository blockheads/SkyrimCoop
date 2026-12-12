#include <Messages/ArrivalMessages.h>
#include <Messages/FightMessages.h>
#include <death/rules/CriticalStage.h>
#include <death/rules/Recovery.h>
#include <fake/DeathGames.h>
#include <fake/SaveGames.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(DeathGames, "A fatal hit leaves the player's sword, body and one credited line on every game",
                 "[death][friendly-fire][items][req:features/death:R1][req:features/death:R2][req:party/between-players:R3]")
{
    REQUIRE(away.death.reloadHeld);
    away.copies.player->looks.name = "Ben";
    Frames(9);
    away.death.summons[second.actor] = {12, 18};
    home.death.summons[second.actor] = {73, 74};
    home.death.summons[first.actor] = {9};
    guest.Life().Controls()->Killed(first);
    away.death.Die({}, LifeStage::Dying);
    Frames(10);
    REQUIRE_FALSE(host.PlayingCharacter(ben)->alive);
    CHECK(away.death.enabled == 0xe0);
    CHECK(away.death.summons.at(second.actor) == std::vector<uint32_t>{12, 18});
    CHECK(home.death.summons.at(second.actor) == std::vector<uint32_t>{73, 74});
    CHECK(home.death.summons.contains(first.actor));
    CHECK_FALSE(away.death.watching);
    CHECK(guest.Life().Screen().visible);
    for (const auto* native : {&home, &witness})
    {
        const auto& copy = native->copies.actors.at(second.actor);
        CHECK(copy.state.dead);
        CHECK(copy.hands == away.copies.player->hands);
        CHECK(native->death.deaths == 1);
    }
    for (auto* game : {&host, &guest, &witness.game})
        CHECK(game->Tools().DrainChat() == std::vector<ChatLine>{{{}, {}, "Ben was killed by Ria.", true, true}});
    away.death.observation.stage = LifeStage::Dead;
    Frames(3);
    REQUIRE(away.death.watching);
    CHECK(away.death.watching->body == first);
    CHECK(guest.Tools().Submit("Still here").action == ChatAction::Ignore);
    Frames(4);
    REQUIRE(host.Tools().DrainChat() == std::vector<ChatLine>{{ben, "Ben", "Still here"}});
    away.copies.player->state.health.current = 100;
    Frames(9);
    CHECK_FALSE(host.PlayingCharacter(ben)->alive);
    CHECK(home.death.deaths == 1);
    CHECK(host.HostItems()->CountStack(ben, goldStack) == 47);
    REQUIRE(guest.ReleaseWorld());
    CHECK_FALSE(away.death.summons.contains(second.actor));
    CHECK_FALSE(away.death.reloadHeld);
    CHECK_FALSE(away.death.watching);
    CHECK(away.death.enabled == 0xff);
}

TEST_CASE_METHOD(DeathGames, "A disintegrated guest keeps a body and comes back visible even after a delayed script",
                 "[death][friendly-fire][magic][req:party/between-players:R2]")
{
    using namespace CriticalStage;
    const bool late = GENERATE(false, true);
    const auto controls = guest.Life().Controls();
    const auto original = home.copies.actors.at(second.actor).key;
    away.death.Die(first);
    REQUIRE(controls->BlockStage(true, true, kDisintegrateStart));
    CHECK_FALSE(TakesAshPile(true));
    CHECK_FALSE(host.Life().Controls()->BlockStage(false, false, kDisintegrateEnd));
    CHECK(TakesAshPile(false));
    REQUIRE(host.Life().Controls()->BlockStage(true, false, kDisintegrateEnd));
    const auto end = [&] {
        // DLC2AttachAshPileOnDeath25 sets opacity immediately before the final stage.
        away.copies.player->state.alpha = 0;
        REQUIRE(controls->BlockStage(true, true, kDisintegrateEnd));
    };
    if (!late)
        end();
    Frames(10);
    REQUIRE_FALSE(host.PlayingCharacter(ben)->alive);
    CHECK(away.death.hidden == !late);
    CHECK_FALSE(home.death.hidden);
    CHECK(home.copies.actors.at(second.actor).key == original);
    now += 11000;
    Frames(24);
    REQUIRE(host.PlayingCharacter(ben)->alive);
    if (late)
        end();
    Frames(10);
    CHECK_FALSE(away.death.hidden);
    CHECK(away.copies.player->state.alpha == 1.f);
    CHECK_FALSE(away.copies.player->state.dead);
    for (const auto* viewer : {&home, &witness})
    {
        const auto& returned = viewer->copies.actors.at(second.actor);
        CHECK(returned.key.body == host.PlayingCharacter(ben)->body);
        CHECK(returned.key.body != second);
        CHECK_FALSE(returned.state.dead);
        CHECK(returned.state.alpha == 1.f);
    }
}

TEST_CASE_METHOD(DeathGames, "Leaving while dead ends only that caster's remaining commands",
                 "[death][summon][req:features/magic:R2]")
{
    home.death.summons[second.actor] = {12, 18};
    home.death.summons[third.actor] = {31};
    away.death.Die();
    Frames(8);
    REQUIRE_FALSE(host.PlayingCharacter(ben)->alive);
    REQUIRE(home.death.summons.contains(second.actor));
    host.Leave(ben);
    Frames(4);
    CHECK_FALSE(home.death.summons.contains(second.actor));
    CHECK(home.death.summons.at(third.actor) == std::vector<uint32_t>{31});
    REQUIRE(host.ReleaseWorld());
    CHECK_FALSE(home.death.summons.contains(third.actor));
}

TEST_CASE_METHOD(DeathGames, "Watch the nearest living player, switch, yield to a story and resume on a rebuilt copy",
                 "[death][cutscene][req:features/spectating:R1][req:features/spectating:R2]")
{
    auto far = inn;
    far.place.x += 450;
    away.death.positions[first.actor] = far;
    away.death.positions[third.actor] = inn;
    away.death.Die();
    Frames(8);
    REQUIRE(guest.Life().Screen().watching == cy);
    guest.Life().Cycle(1);
    Frames();
    REQUIRE(guest.Life().Screen().watching == ana);
    away.death.inHead = true;
    Frames();
    CHECK_FALSE(away.death.inHead);
    const auto before = away.death.watching;
    away.death.observation.storyCamera = true;
    Frames();
    CHECK_FALSE(away.death.watching);
    guest.Life().Cycle(-1);
    const auto previous = away.copies.actors.at(first.actor).key;
    away.copies.Rebuild(first.actor);
    away.copies.changes.push_back({previous, away.copies.actors.at(first.actor).key});
    away.death.observation.storyCamera = false;
    Frames(5);
    REQUIRE(away.death.watching);
    CHECK(away.death.watching != before);
    CHECK(away.death.watching->body == first);
    home.death.Die();
    Frames(7);
    CHECK(guest.Life().Screen().watching == cy);
    home.death.summons[third.actor] = {1, 2, 3};
    host.Leave(cy);
    Frames(4);
    CHECK_FALSE(away.death.watching);
    CHECK(guest.Life().Screen().stage == RecoveryStage::Wiped);
    CHECK_FALSE(home.death.summons.contains(third.actor));
}

TEST_CASE_METHOD(DeathGames, "Only played time after the last living fight counts and revival keeps permanent traits",
                 "[death][physics][req:features/respawn:R1][req:features/respawn:R2][req:features/spectating:R4]")
{
    const auto caster = home.copies.actors.at(second.actor).key;
    away.death.summons[second.actor] = {12, 18};
    home.death.summons[second.actor] = {73, 74};
    away.death.abilities = {7, 11};
    away.death.timed = {4};
    away.death.Die();
    REQUIRE(guest.Life().Controls()->BlockStage(true, true, CriticalStage::kDisintegrateEnd));
    Frames(4);
    REQUIRE(away.death.hidden);
    now += 8100;
    Send(cy, MessageFrom<RequestFight>({third, 1}));
    Frames(4);
    REQUIRE(guest.Life().Screen().stage == RecoveryStage::Fighting);
    now += 15000;
    Frames(3);
    CHECK(away.death.revives == 0);
    Send(cy, MessageFrom<RequestFight>({third}));
    Frames(3);
    REQUIRE(guest.Life().Screen().seconds == 10);
    now += 5000;
    Frames(2);
    CHECK(guest.Life().Screen().seconds == 5);
    home.death.observation.paused = true;
    Frames();
    now += 60000;
    Frames(3);
    home.death.observation.paused = false;
    Frames(3);
    CHECK(guest.Life().Screen().seconds == 5);
    CHECK(away.death.revives == 0);
    const auto controls = guest.Life().Controls();
    CHECK(controls->Filter(1, false) == 1);
    CHECK(controls->Filter(2, true) == 0);
    away.death.refuseRemoval = true;
    now += 5100;
    Frames(10);
    CHECK(away.death.revives == 1);
    away.death.refuseRemoval = false;
    Frames(20);
    REQUIRE(host.PlayingCharacter(ben)->alive);
    CHECK(host.PlayingCharacter(ben)->body != second);
    CHECK(guest.Actors().Status()->local == host.PlayingCharacter(ben)->body);
    CHECK(away.death.revives == 1);
    CHECK(away.death.removals == 1);
    CHECK_FALSE(away.death.ragdoll);
    CHECK_FALSE(away.death.hidden);
    CHECK_FALSE(guest.Life().Screen().visible);
    CHECK(away.death.enabled == 0xfe);
    CHECK(away.death.abilities == std::vector<uint32_t>{7, 11});
    CHECK(away.death.timed.empty());
    CHECK(away.death.summons.at(second.actor) == std::vector<uint32_t>{12, 18});
    CHECK(home.death.summons.at(second.actor) == std::vector<uint32_t>{73, 74});
    const auto returned = home.copies.actors.at(second.actor).key;
    CHECK(returned.body == host.PlayingCharacter(ben)->body);
    CHECK(returned.form == caster.form);
    CHECK(returned.registration != caster.registration);
    CHECK_FALSE(home.copies.deleted.contains(second.actor));
    CHECK(away.death.stood == inn);
    CHECK(home.copies.actors.at(second.actor).hands == away.copies.player->hands);
    CHECK_FALSE(home.copies.actors.at(second.actor).state.dead);
}

TEST_CASE_METHOD(DeathGames, "A spell ending while its caster is dead is never restored on return",
                 "[death][summon][req:features/magic:R2][req:features/respawn:R2]")
{
    const auto caster = home.copies.actors.at(second.actor).key;
    away.death.summons[second.actor] = {12};
    home.death.summons[second.actor] = {73};
    away.death.Die();
    Frames(6);
    REQUIRE_FALSE(host.PlayingCharacter(ben)->alive);
    REQUIRE(home.death.summons.contains(second.actor));
    // Skyrim expires the last effect before the host orders a return.
    home.death.summons.erase(second.actor);
    away.death.summons.erase(second.actor);
    now += 11000;
    Frames(24);
    REQUIRE(away.death.revives == 1);
    CHECK_FALSE(away.death.summons.contains(second.actor));
    CHECK_FALSE(home.death.summons.contains(second.actor));
    CHECK(home.copies.deleted.contains(second.actor));
    CHECK(home.copies.actors.at(second.actor).key.registration != caster.registration);
}

TEST_CASE_METHOD(DeathGames, "The reload order reaching a dead guest is not a departure",
                 "[death][summon][load][req:features/magic:R2]")
{
    away.death.summons[second.actor] = {12, 18};
    away.death.Die();
    Frames(6);
    REQUIRE_FALSE(host.PlayingCharacter(ben)->alive);
    REQUIRE(away.death.reloadHeld);

    // The guest adopts a new session before the host's save has even arrived.
    Session sender(world, ana, ana);
    REQUIRE(sender.Admit(ana));
    REQUIRE(sender.Admit(ben));
    HostOutput(sender).SendTo(ben, MessageFrom<NotifyReload>({rewindWorld, second}));
    for (auto& packet : sender.Outgoing())
        guest.Bind(ana).Receive(std::move(packet.bytes));
    guest.UpdateAt(++now);
    REQUIRE(guest.World() == rewindWorld);
    CHECK_FALSE(guest.AcceptingInput());
    CHECK_FALSE(away.death.reloadHeld);
    CHECK(away.death.summons.at(second.actor) == std::vector<uint32_t>{12, 18});
}

TEST_CASE_METHOD(DeathGames, "A guest leaving during return frees the waiting caster and its commands",
                 "[death][summon][req:features/magic:R2]")
{
    home.death.summons[second.actor] = {23};
    away.death.Die();
    Frames(5);
    REQUIRE_FALSE(host.PlayingCharacter(ben)->alive);
    away.death.refuseRemoval = true; // No fresh actor report yet.
    now += 11000;
    Frames(12);
    REQUIRE(host.PlayingCharacter(ben)->alive);
    REQUIRE(away.death.revives == 1);
    REQUIRE(home.copies.actors.at(second.actor).key.body == second);
    host.Leave(ben);
    Frames(4);
    CHECK_FALSE(home.death.summons.contains(second.actor));
    CHECK_FALSE(home.copies.actors.contains(second.actor));
}

TEST_CASE_METHOD(DeathGames, "A dead host follows a guest's door and returns only after the new cell settles",
                 "[death][travel][req:features/spectating:R3][req:features/respawn:R2]")
{
    home.death.Die();
    Frames(6);
    away.travel.queue = QueuedMove{cave, 0, true};
    home.travel.loading = true;
    Frames(8);
    now += 11000;
    Frames(4);
    CHECK(home.death.revives == 0);
    home.travel.loading = false;
    Frames(20);
    REQUIRE(home.death.revives == 1);
    CHECK(home.death.stood == cave);
    CHECK_FALSE(home.death.watching);
}

TEST_CASE_METHOD(DeathGames, "A wipe never promotes a queued return or reloads the last save",
                 "[death][travel][req:features/respawn:R3]")
{
    away.death.Die();
    Frames(5);
    away.travel.Stand(jail);
    away.travel.loading = true;
    now += 11000;
    Frames(5);
    REQUIRE(away.travel.queue);
    home.death.Die();
    witness.death.Die();
    Frames(5);
    away.travel.loading = false;
    now += 200000;
    Frames(20);
    CHECK(away.death.revives == 0);
    CHECK(home.death.revives == 0);
    CHECK(host.World() == world);
    CHECK(host.Life().Screen().stage == RecoveryStage::Wiped);
    CHECK(guest.Life().Screen().stage == RecoveryStage::Wiped);
}

TEST_CASE_METHOD(SaveGames, "A save with a fallen guest starts its countdown on reload unless the party wiped",
                 "[death][load][req:features/respawn:R1][req:features/respawn:R3]")
{
    Arrive();
    host.SetPlayer(ben, {second, false});
    Frame(5);
    REQUIRE_FALSE(host.PlayingCharacter(ben)->alive);
    const auto fallen = SaveNow();
    host.SetPlayer(ben, {NextLife(second).value()});
    Frame(4);
    REQUIRE(host.PlayingCharacter(ben)->alive);
    REQUIRE(host.Load(rewindWorld, fallen));
    Frame(30);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    REQUIRE_FALSE(host.PlayingCharacter(ben)->alive);
    REQUIRE(guest.Life().Screen().visible);
    CHECK(guest.Life().Screen().stage == RecoveryStage::Counting);
    CHECK(guest.Life().Screen().seconds == 10);
    now += 5000;
    Frame(4);
    CHECK(guest.Life().Screen().seconds == 5);

    host.SetPlayer(ana, {first, false});
    Frame(4);
    REQUIRE(guest.Life().Screen().stage == RecoveryStage::Wiped);
    REQUIRE(host.Load(nextWorld, fallen));
    Frame(30);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(host.PlayingCharacter(ben)->alive);
    CHECK_FALSE(guest.Life().Screen().visible);
}

TEST_CASE_METHOD(SaveGames, "A mid-wipe guest chats immediately and loads only the host's chosen world",
                 "[death][join][req:features/respawn:R3][req:features/respawn:R4]")
{
    REQUIRE(host.Grant({token, 3}));
    const auto before = SaveNow();
    host.SetPlayer(ana, {first, false});
    Frame(3);
    REQUIRE(host.Life().Screen().stage == RecoveryStage::Wiped);
    guest.WaitForEntry();
    REQUIRE(host.Enter(ben, brought));
    Frame(3);
    REQUIRE(guest.Life().Waiting());
    CHECK_FALSE(guest.AcceptingInput());
    CHECK_FALSE(host.PlayingCharacter(ben));
    CHECK(guest.Tools().Submit("Wait for me").action == ChatAction::Ignore);
    CHECK(host.Tools().Submit("Ready").action == ChatAction::Ignore);
    now += 210000;
    Frame(5);
    CHECK(host.HasSeat(ben));
    CHECK(writer.saves == 1);
    CHECK(reader.loads == 0);
    const auto chat = guest.Tools().DrainChat();
    REQUIRE(chat.size() == 2);
    CHECK(chat.front().text == "Ready");
    CHECK(chat.back().text == "Wait for me");
    REQUIRE(host.Load(rewindWorld, before));
    Frame(30);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(guest.World() == rewindWorld);
    CHECK_FALSE(guest.Life().Screen().visible);
    CHECK(host.PlayingCharacter(ana)->alive);
    CHECK(host.PlayingCharacter(ben)->alive);
    CHECK(awayBag.bag.at(StackKey{token}) == 3);
    CHECK(awayBag.bag.at(goldStack) == 41);
    CHECK(reader.loads == 1);
}

TEST_CASE_METHOD(DeathGames, "A fight supersedes a queued return and only a fresh landing can stand the player",
                 "[death][travel][req:features/respawn:R1]")
{
    away.death.Die();
    Frames(6);
    away.travel.Stand(jail);
    away.travel.loading = true;
    now += 10500;
    Frames(5);
    REQUIRE(away.travel.queue);
    Send(cy, MessageFrom<RequestFight>({third, 1}));
    Frames(5);
    CHECK(away.travel.cancelled == 1);
    CHECK_FALSE(away.travel.queue);
    away.travel.loading = false;
    Send(cy, MessageFrom<RequestFight>({third}));
    Frames(3);
    now += 9000;
    Frames(4);
    CHECK(away.death.revives == 0);
    now += 1000;
    Frames(16);
    CHECK(away.death.revives == 1);
    CHECK(away.death.stood == inn);
}

TEST_CASE_METHOD(DeathGames, "A fast-travel vote wins over a simultaneous return",
                 "[death][travel][req:features/spectating:R3]")
{
    away.death.Die();
    Frames(6);
    witness.travel.markers[14] = cave;
    witness.travel.queue = QueuedMove{{}, 14};
    Frames(); // The marker goes to the host on the next update.
    now += 10500;
    Frames(28);
    CHECK(away.travel.checks == 0);
    REQUIRE(away.death.revives == 1);
    CHECK(away.death.stood == cave);
}
