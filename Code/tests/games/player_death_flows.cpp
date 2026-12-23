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
    CHECK(away.death.reloadHeld);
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
    guest.Life().Cycle(1);
    Frames(2);
    REQUIRE(away.death.watching);
    CHECK(away.death.watching->body == third);
    guest.Life().Cycle(-1);
    Frames(2);
    REQUIRE(away.death.watching);
    CHECK(away.death.watching->body == first);
    CHECK(guest.Tools().Submit("Still here").action == ChatAction::Ignore);
    Frames(4);
    REQUIRE(host.Tools().DrainChat() == std::vector<ChatLine>{{ben, "Ben", "Still here"}});
    away.copies.player->state.health.current = 100;
    Frames(9);
    CHECK(away.death.observation.stage == LifeStage::Dead);
    CHECK(away.death.revives == 0);
    CHECK(guest.Life().Screen().visible);
    CHECK_FALSE(host.PlayingCharacter(ben)->alive);
    CHECK(home.death.deaths == 1);
    CHECK(host.HostItems()->CountStack(ben, goldStack) == 47);
    REQUIRE(guest.ReleaseWorld());
    CHECK_FALSE(away.death.summons.contains(second.actor));
    CHECK_FALSE(away.death.reloadHeld);
    CHECK_FALSE(away.death.watching);
    CHECK(away.death.enabled == 0xff);
}

namespace
{
constexpr uint32_t unrelentingForce = 0x13f3a, disintegrate = 0x0401ff2b;

// The shout's push has no script. Only DLC2VoiceDisintegrateFFAimed listens for OnDying for one second.
struct AshEffect
{
    uint64_t until{};
    uint32_t stage{};
    bool pile{};

    void Apply(const SpellLanding& aHit, uint64_t aNow)
    {
        if (aHit.effect == disintegrate)
            until = aNow + 1000;
    }
    void Dying(DeathControls& aControls, bool aPlayer, uint64_t aNow)
    {
        if (aNow >= until)
            return;
        if (!aControls.BlockStage(aPlayer, aPlayer, CriticalStage::kDisintegrateStart))
            stage = CriticalStage::kDisintegrateStart;
        pile = CriticalStage::TakesAshPile(aPlayer);
    }
    void End(DeathControls& aControls, bool aPlayer)
    {
        if (!aControls.BlockStage(aPlayer, aPlayer, CriticalStage::kDisintegrateEnd))
            stage = CriticalStage::kDisintegrateEnd;
    }
};
} // namespace

TEST_CASE_METHOD(DeathGames, "A disintegrated guest keeps a body and comes back visible even after a delayed script",
                 "[death][friendly-fire][magic][req:party/between-players:R2]")
{
    using namespace CriticalStage;
    const bool late = GENERATE(false, true);
    const auto controls = guest.Life().Controls();
    const auto original = home.copies.actors.at(second.actor).key;
    away.death.Camera(true, controls->Ash());
    REQUIRE(away.death.thirdHidden);
    AshEffect ash;
    away.magic.onApply = [&](const SpellLanding& hit) {
        ash.Apply(hit, now);
        if (hit.magnitude >= away.copies.player->state.health.current)
        {
            away.death.Die(hit.caster);
            ash.Dying(*controls, true, now);
        }
    };
    const SpellLanding shout{first, second, unrelentingForce, disintegrate, 1, 180};
    home.magic.input->Post(shout);
    Frames(8);
    REQUIRE(away.magic.applied == std::vector{shout});
    CHECK(ash.stage == kNone);
    CHECK_FALSE(ash.pile);
    CHECK_FALSE(host.Life().Controls()->BlockStage(false, false, kDisintegrateEnd));
    CHECK(TakesAshPile(false));
    REQUIRE(host.Life().Controls()->BlockStage(true, false, kDisintegrateEnd));
    const auto end = [&] {
        // DLC2AttachAshPileOnDeath25 sets opacity immediately before the final stage.
        away.copies.player->state.alpha = 0;
        ash.End(*controls, true);
        CHECK(ash.stage == kNone);
    };
    if (!late)
        end();
    Frames(10);
    REQUIRE_FALSE(host.PlayingCharacter(ben)->alive);
    CHECK(away.death.watching);
    CHECK(away.death.reloadHeld);
    CHECK(away.death.hidden == !late);
    away.death.Camera(false, controls->Ash());
    CHECK(away.death.thirdHidden == !late);
    away.death.Camera(true, controls->Ash());
    CHECK_FALSE(home.death.hidden);
    CHECK(home.copies.actors.at(second.actor).key == original);
    now += 11000;
    Frames(24);
    REQUIRE(host.PlayingCharacter(ben)->alive);
    if (late)
        end();
    Frames(10);
    CHECK_FALSE(away.death.hidden);
    CHECK_FALSE(controls->Ash());
    CHECK(away.death.thirdHidden);
    CHECK_FALSE(away.death.firstHidden);
    away.death.Camera(false, controls->Ash());
    CHECK_FALSE(away.death.thirdHidden);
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

TEST_CASE_METHOD(DeathGames, "An NPC only turns to ash while the disintegrating part of the shout is active",
                 "[death][magic][req:party/between-players:R2]")
{
    using namespace CriticalStage;
    constexpr uint32_t push = 0x7f82f;
    const bool script = GENERATE(false, true);
    const bool expired = GENERATE(false, true);
    auto npc = Dressed(guard);
    host.Actors().Report(npc);
    Frames(12);
    AshEffect ash;
    home.magic.onApply = [&](const SpellLanding& hit) { ash.Apply(hit, now); };
    const SpellLanding shout{second, guard, unrelentingForce, script ? disintegrate : push, 0, 10};
    away.magic.input->Post(shout);
    Frames(10);
    REQUIRE(home.magic.applied == std::vector{shout});
    if (expired)
        now += 1100;
    const auto controls = host.Life().Controls();
    ash.Dying(*controls, false, now);
    if (ash.stage == kDisintegrateStart)
        ash.End(*controls, false);
    npc.state.dead = true;
    npc.state.health.current = 0;
    host.Actors().Report(npc);
    Frames(12);
    CHECK(away.copies.actors.at(guard.actor).state.dead);
    CHECK(ash.pile == (script && !expired));
    CHECK(ash.stage == (script && !expired ? kDisintegrateEnd : kNone));
    CHECK_FALSE(controls->Ash());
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
                 "[death][cutscene][req:features/spectating:R1][req:features/spectating:R2]"
                 "[req:party/each-players-own:R8]")
{
    auto distant = inn;
    distant.place.x += 450;
    away.death.positions[first.actor] = distant;
    away.death.positions[third.actor] = inn;
    away.death.Die();
    Frames(8);
    REQUIRE(guest.Life().Screen().watching == cy);
    guest.Life().Cycle(1);
    Frames();
    REQUIRE(guest.Life().Screen().watching == ana);
    REQUIRE(away.death.watching);
    CHECK(away.death.watching->body == first);
    CHECK(home.death.watches == 0);
    CHECK(witness.death.watches == 0);
    away.death.inHead = true;
    Frames();
    CHECK_FALSE(away.death.inHead);
    const auto before = away.death.watching;
    away.death.observation.storyCamera = true;
    Frames();
    CHECK_FALSE(away.death.watching);
    guest.Life().Cycle(-1);
    away.copies.Reload(first.actor);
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

TEST_CASE_METHOD(DeathGames, "A guest killed by the host survives the end of its own next kill move",
                 "[death][req:features/respawn:R2]")
{
    // The fake forgets the killer itself. In the plugin ActorCopies::RecordRevival does, which no fast test runs.
    away.death.Die(first);
    Frames(6);
    now += 11000;
    Frames(24);
    REQUIRE(away.death.revives == 1);
    REQUIRE(host.PlayingCharacter(ben)->alive);
    away.death.EndKillMove();
    Frames(6);
    CHECK(away.death.observation.stage == LifeStage::Alive);
    CHECK(host.PlayingCharacter(ben)->alive);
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

TEST_CASE_METHOD(DeathGames, "An NPC dies beyond the door while one guest is still loading",
                 "[death][travel][death-after-travel][req:general/arriving-later:R5]")
{
    constexpr uint32_t form = 0x13486;
    constexpr ActorLife sentry{SubjectId{form}, LifeId{73}};
    away.travel.loading = true;
    away.copies.unavailable.insert(form);
    home.travel.queue = QueuedMove{cave, 0, true};
    Frames(12);
    REQUIRE(home.travel.Here() == cave);
    REQUIRE(witness.travel.Here() == cave);
    REQUIRE(away.travel.Here() == inn);

    auto actor = Dressed(sentry);
    host.Actors().Report(actor);
    host.Movement().Change({MotionChange::Start, {sentry, {}, now, cave.place}});
    Frames(12);
    REQUIRE(witness.movement.positions.at(sentry.actor).cell == cave.place.cell);
    REQUIRE_FALSE(witness.copies.actors.at(sentry.actor).state.dead);
    REQUIRE(away.copies.missing.contains(form));
    actor.state.dead = true;
    actor.state.health.current = 0;
    host.Actors().Report(actor);
    Frames(12);
    CHECK(witness.copies.actors.at(sentry.actor).state.dead);
    CHECK(witness.death.deaths == 1);
    REQUIRE_FALSE(away.copies.actors.contains(sentry.actor));

    away.travel.loading = false;
    away.copies.unavailable.erase(form);
    for (int frame = 0; frame < 24 && !away.copies.visible.contains(sentry.actor); ++frame)
        Frames();
    REQUIRE(away.travel.Here() == cave);
    REQUIRE(away.copies.visible.contains(sentry.actor));
    const auto& arrived = away.copies.actors.at(sentry.actor);
    CHECK(arrived.key.body == sentry);
    CHECK(arrived.state.dead);
    Frames(8);
    CHECK(away.copies.actors.at(sentry.actor).state.health.current == 0);
    CHECK(away.death.quiet == 1);
    CHECK(away.death.deaths == 0);
    CHECK(witness.death.deaths == 1);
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
    Resume(rewindWorld, fallen);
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
    Resume(nextWorld, fallen);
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
    Resume(rewindWorld, before);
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

TEST_CASE_METHOD(DeathGames, "A fighting guest holds a fallen host until the guest's combat ends",
                 "[death][combat][req:features/respawn:R1][req:features/spectating:R4]")
{
    home.death.Die();
    Send(ben, MessageFrom<RequestFight>({second, 1}));
    Frames(6);
    now += 15000;
    Frames(4);
    REQUIRE(host.Life().Screen().stage == RecoveryStage::Fighting);
    CHECK(home.death.revives == 0);
    Send(ben, MessageFrom<RequestFight>({second}));
    Frames(4);
    REQUIRE(host.Life().Screen().seconds == 10);
    now += 10100;
    Frames(22);
    CHECK(home.death.revives == 1);
    CHECK(home.death.stood == away.travel.Here());
    CHECK_FALSE(home.death.watching);
}

TEST_CASE_METHOD(DeathGames, "A guest stands on the survivor's side of a wall without moving the survivor",
                 "[death][travel][req:features/respawn:R2][req:features/travel:R3]")
{
    auto wall = inn;
    wall.place.x = 750;
    home.travel.Stand(wall);
    host.Trips().Gather();
    Frames(20);
    REQUIRE(witness.travel.Here() == wall);
    away.travel.Stand(jail);
    away.copies.player->state.magicka = {5000, 0, 5000};
    Frames(24);
    const auto moves = home.travel.nativeMoves;
    away.death.Die();
    Frames(10);
    REQUIRE(away.death.watching);
    now += 10200;
    Frames(28);
    REQUIRE(away.death.revives == 1);
    CHECK(away.death.stood == wall);
    CHECK(home.travel.Here() == wall);
    CHECK(home.travel.nativeMoves == moves);
    CHECK_FALSE(away.death.watching);
    CHECK(away.copies.player->state.magicka.current == 5000);
    CHECK(home.copies.actors.at(second.actor).state.magicka.current == 5000);
}

TEST_CASE_METHOD(DeathGames, "Gather replaces an already queued return and stands the guest at the new spot",
                 "[death][travel][req:features/respawn:R2][req:features/spectating:R3]")
{
    away.death.Die();
    Frames(6);
    away.travel.Stand(jail);
    away.travel.loading = true;
    now += 11000;
    Frames(6);
    REQUIRE(away.travel.queue);
    REQUIRE(away.travel.queue->target == inn);
    auto spot = inn;
    spot.place.x = 800;
    spot.place.y = 900;
    home.travel.Stand(spot);
    host.Trips().Gather();
    Frames(9);
    CHECK(away.death.revives == 0);
    CHECK(away.travel.cancelled == 1);
    away.travel.loading = false;
    Frames(30);
    CHECK(away.death.revives == 1);
    CHECK(away.death.stood == spot);
    CHECK(away.travel.Here() == spot);
}

TEST_CASE_METHOD(DeathGames, "A story keeps movement disabled through return and the player's own view is free again",
                 "[death][cutscene][req:features/spectating:R1][req:features/spectating:R2]")
{
    away.death.Die();
    Frames(8);
    REQUIRE(away.death.watching);
    away.death.inHead = true;
    Frames(2);
    CHECK_FALSE(away.death.inHead);
    const auto controls = guest.Life().Controls();
    const auto movement = away.death.MovementControl();
    away.death.observation.storyCamera = true;
    away.death.Toggle(controls->Filter(movement, false), false);
    Frames(3);
    CHECK_FALSE(away.death.watching);
    now += 10100;
    Frames(24);
    REQUIRE(away.death.revives == 1);
    CHECK((away.death.enabled & movement) == 0);
    away.death.observation.storyCamera = false;
    away.death.Toggle(controls->Filter(movement, true), true);
    away.death.inHead = true;
    Frames(3);
    CHECK(away.death.enabled == 0xff);
    CHECK(away.death.inHead);
}

TEST_CASE_METHOD(DeathGames, "A listed ragdoll returns at the step but queued removal keeps a revived traveler upright",
                 "[death][physics][travel][req:features/respawn:E1][req:features/respawn:R2]")
{
    away.death.Die();
    Frames(6);
    REQUIRE(away.death.ragdoll);
    // 63562 still has this body in its list if removed between graph update and physics.
    away.death.ragdoll = false;
    away.death.Step(true);
    REQUIRE(away.death.ragdoll);
    now += 10500;
    Frames(26);
    REQUIRE(away.death.revives == 1);
    CHECK(away.death.removals == 1);
    CHECK_FALSE(away.death.ragdoll);
    home.travel.queue = QueuedMove{cave, 0, true};
    Frames(20);
    REQUIRE(away.travel.Here() == cave);
    CHECK_FALSE(away.death.ragdoll);
    CHECK_FALSE(away.copies.player->state.dead);
    CHECK_FALSE(home.copies.actors.at(second.actor).state.dead);
}

TEST_CASE_METHOD(SaveGames, "A wiped party waits for the host to rewind both the guest and a changed world",
                 "[death][join][load][req:features/respawn:R3][req:features/session:R3][req:features/tools:R2]"
                 "[req:general/same-on-every-game:R1]")
{
    brought.account = 202;
    auto& sheet = brought.sheet.emplace();
    sheet = CharacterSheet{"Lydia", 7, "player base"};
    for (uint8_t id = 6; id <= 23; ++id)
        sheet.values[id] = 50;
    sheet.permanent = {{24, 100}, {25, 110}, {26, 120}, {32, 300}};
    sheet.values.insert(sheet.permanent.begin(), sheet.permanent.end());
    sheet.values[133] = 2;
    Arrive();
    CHECK(host.Tools().DrainChat() == std::vector<ChatLine>{{{}, {}, "Lydia joined the party.", true}});
    CHECK(guest.Tools().DrainChat().empty());
    guest.Movement().Change({MotionChange::Start, {second, {}, 900, {hall, 75}}});
    auto current = Dressed(second);
    current.looks.name = sheet.name;
    current.state.level = sheet.level;
    guest.Actors().Report(current);
    Frame(12);
    const auto checkpoint = SaveNow();
    const auto count = writer.saves;
    const auto loads = reader.loads;
    Tap(guest);
    Frame(5);
    REQUIRE_FALSE(guest.Items().Status()->objects.at(cup).present);
    host.SetPlayer(ben, {second, false});
    Frame(4);
    const auto death = host.Tools().DrainChat();
    CHECK(death == std::vector<ChatLine>{{{}, {}, "Lydia has perished.", true, true}});
    CHECK(guest.Tools().DrainChat() == death);
    CHECK_FALSE(host.Life().Screen().visible);
    CHECK(guest.Life().Screen().visible);
    CHECK(guest.Life().Screen().stage == RecoveryStage::Counting);
    host.SetPlayer(ana, {first, false});
    Frame(5);
    now += 60000;
    Frame(5);
    CHECK(host.Life().Screen().stage == RecoveryStage::Wiped);
    CHECK(guest.Life().Screen().stage == RecoveryStage::Wiped);
    CHECK(writer.loads == 0);
    CHECK(writer.ordinaryLoads == 0);
    CHECK(reader.loads == loads);
    REQUIRE(host.HasSeat(ben));
    Resume(rewindWorld, checkpoint);
    Frame(32);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(writer.loads == 0);
    CHECK(writer.ordinaryLoads == 1);
    CHECK(reader.loads == loads + 1);
    CHECK(writer.saves == count);
    CHECK(guest.World() == rewindWorld);
    CHECK(host.PlayingCharacter(ana)->alive);
    CHECK(host.PlayingCharacter(ben)->alive);
    CHECK_FALSE(host.Life().Screen().visible);
    CHECK_FALSE(guest.Life().Screen().visible);
    REQUIRE(reader.sheet);
    CHECK(reader.sheet->name == "Lydia");
    CHECK(reader.sheet->level == 7);
    REQUIRE(away.player);
    CHECK(away.player->x == 75);
    CHECK(host.Items().Status()->objects.at(cup).present);
    CHECK(guest.Items().Status()->objects.at(cup).present);
    CHECK_FALSE(awayBag.bag.contains(plainMug));
    static_cast<void>(host.Tools().DrainChat());
    host.Leave(ben);
    Frame(4);
    CHECK(host.Tools().DrainChat() == std::vector<ChatLine>{{{}, {}, "Lydia left the party.", true}});
}

TEST_CASE_METHOD(DeathGames, "The same drawn sword stays private through death, rebuild and return",
                 "[death][items][values][req:features/death:R2][req:features/respawn:R2]")
{
    auto& owner = *away.copies.player;
    StackKey sword{owner.hands.right};
    sword.worn = true;
    owner.inventory = {{sword.base, 1, true}};
    owner.state.drawn = true;
    owner.state.magicka = {5000, 0, 5000};
    away.items.bag[sword] = 1;
    guest.Items().Applied({sword, 1});
    Frames(14);
    const auto before = home.copies.actors.at(second.actor).key;
    const auto check = [&] {
        CHECK(away.items.bag.at(sword) == 1);
        CHECK(host.HostItems()->CountStack(ben, sword) == 1);
        CHECK(owner.hands.right == sword.base);
        for (const auto* other : {&home, &witness})
        {
            const auto& copy = other->copies.actors.at(second.actor);
            CHECK(copy.hands.right == sword.base);
            CHECK(copy.inventory == owner.inventory);
            CHECK(copy.state.magicka.current == 5000);
            CHECK(other->items.loose.empty());
            CHECK_FALSE(other->items.bag.contains(sword));
        }
        CHECK(away.items.loose.empty());
    };
    away.death.Die();
    Frames(14);
    REQUIRE(home.copies.actors.at(second.actor).state.dead);
    check();
    now += 10500;
    Frames(32);
    REQUIRE(away.death.revives == 1);
    REQUIRE(home.copies.actors.at(second.actor).key.registration != before.registration);
    CHECK(away.copies.player->state.health.current > 0);
    CHECK_FALSE(home.copies.actors.at(second.actor).state.dead);
    CHECK_FALSE(witness.copies.actors.at(second.actor).state.dead);
    check();
}

TEST_CASE_METHOD(DeathGames, "A readied spell and shout outlast death and the return on every game",
                 "[death][magic][req:features/respawn:R2]")
{
    constexpr uint32_t flames = 0x12fcd, firebolt = 0x12fd0, force = 0x13e07;
    auto& owner = *away.copies.player;
    owner.hands = {};
    owner.hands.leftSpell = flames;
    owner.hands.rightSpell = firebolt;
    owner.hands.voice = force;
    const auto readied = owner.hands;
    Frames(14);
    const auto check = [&] {
        CHECK(owner.hands == readied);
        for (const auto* other : {&home, &witness})
            CHECK(other->copies.actors.at(second.actor).hands == readied);
    };
    check();
    away.death.Die();
    Frames(14);
    REQUIRE(home.copies.actors.at(second.actor).state.dead);
    check();
    now += 10500;
    Frames(32);
    REQUIRE(away.death.revives == 1);
    check();
}

TEST_CASE_METHOD(DeathGames, "Losing the last fighting NPC starts a fresh ten seconds for the fallen guest",
                 "[death][combat][req:features/respawn:R1][req:features/respawn:R2]")
{
    host.Actors().Report(Dressed(guard));
    Frames(12);
    away.death.Die();
    Frames(6);
    now += 8500;
    home.combat.local[guard.actor] = {guard, 1, 5, first, {first}};
    Frames(8);
    REQUIRE(guest.Life().Screen().stage == RecoveryStage::Fighting);
    now += 11000;
    Frames(4);
    REQUIRE(away.death.revives == 0);
    host.Actors().RetireNpc(guard);
    Frames(4);
    CHECK(guest.Life().Screen().seconds == 10);
    now += 9000;
    Frames(4);
    CHECK(away.death.revives == 0);
    now += 1000;
    Frames(24);
    REQUIRE(away.death.revives == 1);
    CHECK(away.death.stood == home.travel.Here());
}

TEST_CASE_METHOD(DeathGames, "A fallen guest and both dead copies follow a door during combat without reviving",
                 "[travel][death][req:features/travel:R1][req:features/spectating:R3]")
{
    host.Actors().Report(Dressed(guard));
    Frames(12);
    home.combat.local[guard.actor] = {guard, 1, 5, first, {first}};
    away.death.Die();
    Frames(12);
    REQUIRE(guest.Life().Screen().stage == RecoveryStage::Fighting);
    REQUIRE(home.copies.actors.at(second.actor).state.dead);
    REQUIRE(witness.copies.actors.at(second.actor).state.dead);
    witness.movement.waitingForRagdoll = true;
    home.travel.queue = QueuedMove{cave, 0, true};
    Frames(20);
    CHECK(home.travel.Here() == cave);
    CHECK(witness.travel.Here() == cave);
    REQUIRE(away.travel.Here());
    CHECK(away.travel.Here()->place.cell == cave.place.cell);
    CHECK(away.travel.nativeMoves == 1);
    CHECK(home.movement.positions.at(second.actor).cell == cave.place.cell);
    CHECK(witness.movement.positions.at(second.actor).cell == inn.place.cell);

    witness.movement.waitingForRagdoll = false;
    Frames(12);
    for (const auto* peer : {&home, &witness})
    {
        CHECK(peer->copies.actors.at(second.actor).state.dead);
        const auto& at = peer->movement.positions.at(second.actor);
        CHECK(at.cell == cave.place.cell);
        CHECK(at.x == cave.place.x);
        CHECK(at.y == cave.place.y);
        CHECK(peer->death.deaths == 1);
    }
    CHECK(away.death.observation.stage == LifeStage::Dead);
    CHECK(away.death.reloadHeld);
    CHECK(away.death.revives == 0);
    CHECK_FALSE(host.PlayingCharacter(ben)->alive);

    host.Actors().RetireNpc(guard);
    Frames(4);
    now += 10100;
    Frames(24);
    REQUIRE(away.death.revives == 1);
    CHECK(away.death.stood == cave);
    CHECK(away.death.stood == home.travel.Here());
    CHECK_FALSE(home.copies.actors.at(second.actor).state.dead);
    CHECK_FALSE(witness.copies.actors.at(second.actor).state.dead);
}

TEST_CASE_METHOD(DeathGames, "A guest that fell in the survivor's room stands on the survivor's spot, not on its body",
                 "[death][travel][physics][req:features/respawn:R2]")
{
    auto spot = inn;
    spot.place.x = 600;
    home.travel.Stand(spot);
    host.Trips().Gather();
    Frames(20);
    REQUIRE(away.travel.Here() == spot);
    auto fell = inn;
    fell.place.x = -400;
    away.travel.Stand(fell);
    Frames(10);
    away.death.Die();
    Frames(10);
    REQUIRE(away.death.watching);
    now += 10200;
    Frames(30);
    REQUIRE(away.death.revives == 1);
    CHECK(away.death.stood == spot);
    CHECK(away.travel.Here() == spot);
    CHECK_FALSE(away.copies.player->state.dead);
}

TEST_CASE_METHOD(DeathGames, "A landing that crosses the host's cancel for a fight stands once on every game",
                 "[death][travel][req:features/respawn:R1][req:features/respawn:R2]")
{
    away.death.Die();
    Frames(6);
    away.travel.Stand(jail);
    away.travel.loading = true;
    now += 10500;
    Frames(5);
    REQUIRE(away.travel.queue);
    // The host cancels the return for a fight while the guest's load ends: the cancel and the landing cross.
    Send(cy, MessageFrom<RequestFight>({third, 1}));
    auto held = HostFrame();
    away.travel.loading = false;
    away.Frame(now);
    REQUIRE(away.death.revives == 1);
    const auto moves = away.travel.nativeMoves;
    Deliver(std::move(held));
    Frames(20);
    CHECK(away.death.revives == 1);
    CHECK(away.death.stood == inn);
    CHECK_FALSE(guest.Life().Screen().visible);
    CHECK_FALSE(home.copies.actors.at(second.actor).state.dead);
    CHECK_FALSE(witness.copies.actors.at(second.actor).state.dead);
    Send(cy, MessageFrom<RequestFight>({third}));
    now += 12000;
    Frames(20);
    CHECK(away.travel.nativeMoves == moves);
    CHECK_FALSE(away.travel.queue);
    CHECK(away.death.revives == 1);
}

TEST_CASE_METHOD(DeathGames, "A fight between a return's landing and the host's answer keeps the player up",
                 "[death][travel][req:features/respawn:R1][req:features/respawn:R2]")
{
    away.death.Die();
    Frames(6);
    away.travel.Stand(jail);
    now += 10500;
    for (int i = 0; i < 40 && !away.death.revives; ++i)
        Frames(1);
    REQUIRE(away.death.revives == 1);
    const auto moves = away.travel.nativeMoves;
    // The landing's Arrived reaches the host together with the fight.
    Send(cy, MessageFrom<RequestFight>({third, 1}));
    Frames(20);
    CHECK(away.death.revives == 1);
    CHECK(away.death.stood == inn);
    CHECK_FALSE(guest.Life().Screen().visible);
    CHECK_FALSE(home.copies.actors.at(second.actor).state.dead);
    Send(cy, MessageFrom<RequestFight>({third}));
    now += 12000;
    Frames(20);
    CHECK(away.travel.nativeMoves == moves);
    CHECK(away.death.revives == 1);
}

TEST_CASE_METHOD(DeathGames, "A cancel that reaches a loading guest first leaves it dead where it lay",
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
    REQUIRE(away.travel.cancelled == 1);
    away.travel.loading = false;
    Frames(20);
    CHECK(away.death.revives == 0);
    CHECK(away.travel.Here() == jail);
    CHECK(away.death.watching);
    CHECK(home.copies.actors.at(second.actor).state.dead);
}

TEST_CASE_METHOD(DeathGames, "A landing that crosses the host's wipe ends the wipe and the host comes back at the guest",
                 "[death][travel][req:features/respawn:R1][req:features/respawn:R2][req:features/respawn:R3]")
{
    auto spot = inn;
    spot.place.x = 600;
    home.travel.Stand(spot);
    host.Trips().Gather();
    Frames(20);
    REQUIRE(away.travel.Here() == spot);
    witness.death.Die();
    away.death.Die();
    Frames(6);
    away.travel.Stand(jail);
    witness.travel.Stand(cave);
    away.travel.loading = witness.travel.loading = true;
    now += 10500;
    Frames(5);
    REQUIRE(away.travel.queue);
    REQUIRE(witness.travel.queue);
    SECTION("the host dies before the landing")
    {
        // The host sees the wipe and drops the return; its word waits on the wire while the guest lands.
        home.death.Die();
        std::vector<Packet> held;
        for (int i = 0; i < 6; ++i)
            for (auto& packet : HostFrame())
                held.push_back(std::move(packet));
        REQUIRE(host.Life().Screen().stage == RecoveryStage::Wiped);
        away.travel.loading = false;
        away.Frame(now);
        REQUIRE(away.death.revives == 1);
        Deliver(std::move(held));
    }
    SECTION("the host dies between the landing and its answer")
    {
        away.travel.loading = false;
        auto held = HostFrame();
        away.Frame(now);
        REQUIRE(away.death.revives == 1);
        Deliver(std::move(held));
        home.death.Die();
    }
    witness.travel.loading = false;
    Frames(20);
    CHECK(away.death.revives == 1);
    CHECK(away.death.stood == spot);
    CHECK_FALSE(guest.Life().Screen().visible);
    CHECK_FALSE(home.copies.actors.at(second.actor).state.dead);
    CHECK_FALSE(witness.copies.actors.at(second.actor).state.dead);
    CHECK(host.Life().Screen().stage == RecoveryStage::Counting);
    CHECK(home.death.watching);
    CHECK(home.death.revives == 0);
    now += 10500;
    Frames(30);
    CHECK(home.death.revives == 1);
    CHECK(home.death.stood == away.travel.Here());
    CHECK(witness.death.revives == 1);
    CHECK(host.World() == world);
}
