#include <Messages/BodyMessages.h>
#include <Messages/FightMessages.h>
#include <Messages/PairMessages.h>
#include <algorithm>
#include <fake/PairGames.h>
#include <optional>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(PairGames, "Clip death follows the queued task through either callback order with zero local credit",
                 "[combat][kill-move][pair-hold][req:features/kill-moves:E6]")
{
    const auto active = Begin(guest, Swing());
    const bool endFirst = GENERATE(false, true);
    const auto origin = GENERATE(Origin::ClipKill, Origin::EndKill);
    if (endFirst)
        guest.Input()->Ended(active);
    const auto job = guest.Queue(active, origin);
    CHECK(job.allowed);
    CHECK_FALSE(job.credit);
    CHECK(job.task.killer == second);
    if (!endFirst)
        guest.Input()->Ended(active);
    Frame(6);
    CHECK_FALSE(guest.native.At(second).instance);
    CHECK_FALSE(guest.native.At(guard).killFlag);
    CHECK_FALSE(Dead(guard));
    CHECK(home.Input()->Protected(guard));
    CHECK(guest.native.awards.empty());
    const auto done = guest.Execute(job);
    guest.Input()->Delivered(done);
    OtherClipsEnd(guest, active.pair);
    Frame(8);
    CHECK(Dead(guard));
    CHECK_FALSE(home.Input()->Protected(guard));
    REQUIRE(guest.native.awards.size() == 1);
    const auto& death = guest.native.awards.front();
    CHECK(death.reward == ben);
    CHECK(death.blow.attacker == second);
    CHECK(death.blow.victim == guard);
    CHECK(death.blow.pair == active.pair);
    CHECK(guest.native.deaths.empty());
    for (const auto* game : {&home, &guest, &observer})
    {
        const auto& events = game->native.events.at(guard.actor);
        CHECK(events.dying == 1);
        CHECK(events.terminal == 1);
    }
    REQUIRE(home.native.credits.size() == 1);
    CHECK(home.native.credits.front() == second);
    CHECK(home.native.deaths.size() == 1);
    CHECK(observer.native.deaths.size() == 1);
    CHECK(home.native.awards.empty());
    CHECK(observer.native.awards.empty());
    guest.Input()->Delivered(done);
    Frame(4);
    CHECK(guest.native.awards.size() == 1);
    const auto totals = guest.game.Kills().Totals();
    CHECK(totals.queued == 1);
    CHECK(totals.delivered == 1);
    CHECK(totals.cancelled == 0);
    CHECK(totals.awards == 1);
    CHECK(host.Kills().Totals().queued == 0);
}

TEST_CASE_METHOD(PairGames, "The host's own kill move on its NPC names the host player as killer, counted once",
                 "[combat][kill-move][pair-hold][req:features/kill-moves:E6]")
{
    // journey-dungeon-trip 20261220-043016: no killer after the host's kill move on its wolf. KillImpl 37896 writes a
    // null killer over +0x108 (rewrite-pairs.md): no akKiller, no killer in the story event, no murder.
    const auto active = Begin(home, Swing(first, guard));
    const auto job = home.Queue(active);
    REQUIRE(job.allowed);
    CHECK_FALSE(job.task.victimCopy);
    CHECK(job.credit == first);
    home.Input()->Ended(active);
    home.Execute(job);
    OtherClipsEnd(home, active.pair);
    Frame(8);
    CHECK(Dead(guard));
    // Its native kill runs the statistics callback (37011 needs the player as killer): no award counts it again.
    Frame(4);
    CHECK(home.native.awards.empty());
    for (auto* game : {&guest, &observer})
    {
        REQUIRE(game->native.credits.size() == 1);
        CHECK(game->native.credits.front() == first);
    }
}

TEST_CASE_METHOD(PairGames, "A kill move of the host's NPC on the host's player names the NPC as killer",
                 "[combat][kill-move][pair-hold][req:features/kill-moves:E6]")
{
    // The host's game owns the victim too: its KillImpl (37896) is the real death and writes the killer to +0x108.
    const auto active = Begin(home, Swing(guard, first));
    const auto job = home.Queue(active);
    REQUIRE(job.allowed);
    CHECK(job.credit == guard);
}

TEST_CASE_METHOD(PairGames, "A host ActorKill before or after pair death never issues ordinary kill credit",
                 "[combat][kill-move][req:features/kill-moves:E6][req:general/once:R1]")
{
    const auto active = Begin(guest, Swing());
    Session received(world, ben, ana);
    watch = &received;
    const bool early = GENERATE(false, true);
    if (early)
    {
        home.combat.input->Killed({second, guard});
        Frame(2);
    }
    const auto job = guest.Queue(active);
    REQUIRE(job.allowed);
    guest.Execute(job);
    guest.Input()->Ended(active);
    Frame(8);
    REQUIRE(Dead(guard));
    if (!early)
        home.combat.input->Killed({second, guard});
    Frame(6);
    size_t paired{};
    for (const auto& delivery : received.Drain())
        if (delivery.notice)
        {
            CHECK_FALSE(MessageAs<NotifyKillCredit>(*delivery.notice));
            if (MessageAs<NotifyPairDeath>(*delivery.notice))
                ++paired;
        }
    CHECK(paired == 1);
    CHECK(guest.native.awards.size() == 1);
    CHECK(guest.combat.awards.empty());
}

TEST_CASE_METHOD(PairGames, "A blow nested inside the granted call reaches the host after the pair started",
                 "[kill-move][pair-hold][reentry][req:features/kill-moves:E6]")
{
    ActionId pair{};
    guest.native.nested = [&] {
        const auto active = guest.Active();
        pair = active.pair;
        const auto input = guest.Input();
        const auto& instance = active.instance;
        CHECK(input->OwnsGraph(instance.actors.attacker));
        CHECK(input->OwnsGraph(instance.actors.victim));
        auto changed = instance.actors.victim;
        ++changed.graph;
        CHECK_FALSE(input->OwnsGraph(changed));
        CHECK(input->Suppress({instance, instance.actors.victim, false, true}));
        auto other = active;
        other.instance.id = InstanceId{77};
        CHECK_FALSE(guest.Queue(other).allowed);
        const auto queued = guest.Queue(active);
        REQUIRE(queued.allowed);
        guest.Execute(queued);
        guest.Input()->Ended(active);
        guest.game.UpdateAt(0);
        guest.game.BetweenFrames();
    };
    REQUIRE(guest.Pick(Swing()));
    Frame(4);
    OtherClipsEnd(guest, pair);
    Frame(6);
    CHECK(Dead(guard));
    CHECK(guest.native.awards.size() == 1);
    REQUIRE(host.Movement().Current(guard.actor));
    CHECK(host.Movement().Current(guard.actor)->writer == ben);
    CHECK_FALSE(home.Input()->Protected(guard));
}

TEST_CASE_METHOD(PairGames, "Only the synchronized victim's new wall contact is suppressed",
                 "[kill-move][contact][req:features/kill-moves:E9]")
{
    const auto active = Begin(guest, Swing());
    Contact wall{active.instance, active.instance.actors.victim, false, true};
    CHECK(guest.Input()->Suppress(wall));
    wall.before = true;
    CHECK_FALSE(guest.Input()->Suppress(wall));
    wall.before = false;
    wall.listener = active.instance.actors.attacker;
    CHECK_FALSE(guest.Input()->Suppress(wall));
    wall.listener = active.instance.actors.victim;
    ++wall.listener.registration;
    CHECK_FALSE(guest.Input()->Suppress(wall));
    const auto unrelated = guest.Queue(active, Origin::Contact);
    guest.Input()->Delivered({world, unrelated.task.task, guard, true, false, {hall}, 999});
    Frame(4);
    CHECK_FALSE(Dead(guard));
    CHECK(guest.native.awards.empty());
    const auto proper = guest.Queue(active);
    guest.Execute(proper);
    Frame(5);
    CHECK(Dead(guard));
    CHECK(guest.native.awards.size() == 1);
}

TEST_CASE_METHOD(PairGames, "A counted or cancelled job is not evidence for a later death",
                 "[kill-move][pair-hold][req:features/kill-moves:E7]")
{
    const auto active = Begin(guest, Swing());
    const auto kills = guest.Input();
    const auto job = guest.Queue(active);
    kills->Ended(active);
    SECTION("Scripted hold only increments the count")
    {
        guest.Execute(job, true);
    }
    SECTION("The native queue cancels the exact job")
    {
        kills->Cancelled({world, job.task.task});
    }
    Frame(7);
    REQUIRE_FALSE(home.Input()->Protected(guard));
    REQUIRE_FALSE(Dead(guard));
    kills->Delivered({world, job.task.task, guard, true, false, {hall}, 999});
    const auto replacement = Begin(guest, Swing(second, guard, 2));
    CHECK(replacement.instance.id != active.instance.id);
    kills->Delivered({world, job.task.task, guard, true, false, {hall}, 1000});
    Frame(4);
    CHECK_FALSE(Dead(guard));
    CHECK(guest.native.awards.empty());
    CHECK(home.Input()->Protected(guard));
}

TEST_CASE_METHOD(PairGames, "A victim owner's confirmation waits for the starter's blow without a player reward",
                 "[combat][kill-move][pair-hold][friendly-fire][req:features/kill-moves:R3][req:party/between-players:R3]")
{
    const auto active = Begin(guest, Swing(second, third));
    REQUIRE(observer.native.At(third).controls == 0);
    auto early = Dressed(third);
    early.state.dead = true;
    observer.native.At(third).dead = true;
    observer.game.Actors().Report(early);
    Frame(4);
    REQUIRE_FALSE(Dead(third));
    CHECK(host.HostItems()->Player(cy).alive);
    CHECK_FALSE(host.Movement().Current(third.actor));
    SECTION("The starter delivers its task")
    {
        const auto job = guest.Queue(active);
        CHECK_FALSE(job.credit);
        guest.Execute(job);
        guest.Input()->Ended(active);
        OtherClipsEnd(guest, active.pair);
        Frame(8);
        REQUIRE(host.Movement().Current(third.actor));
        CHECK(host.Movement().Current(third.actor)->writer == ben);
        CHECK(observer.native.deaths.empty());
        REQUIRE(home.native.credits.size() == 1);
        CHECK_FALSE(home.native.credits.front());
    }
    SECTION("Cancellation reconciles the confirmation without a blow or a fall")
    {
        const auto job = guest.Queue(active);
        guest.Input()->Cancelled({world, job.task.task});
        guest.Input()->Ended(active);
        Frame(8);
        CHECK_FALSE(host.Movement().Current(third.actor));
    }
    SECTION("The starter leaves before delivering any task")
    {
        host.Leave(ben);
        Frame(6);
        CHECK_FALSE(host.Movement().Current(third.actor));
    }
    CHECK(Dead(third));
    CHECK_FALSE(host.HostItems()->Player(cy).alive);
    CHECK(observer.native.At(third).controls == 31);
    CHECK(observer.native.At(third).camera == 2);
    CHECK(observer.native.awards.empty());
    CHECK(guest.native.awards.empty());
    CHECK(home.native.awards.empty());
}

TEST_CASE_METHOD(PairGames, "After a victim's life changes, an old task cannot kill the replacement",
                 "[combat][kill-move][lifetime][req:general/once:R1]")
{
    const auto active = Begin(guest, Swing(second, third));
    const auto job = guest.Queue(active);
    const ActorLife replacement{third.actor, LifeId{47}};
    host.SetPlayer(cy, {replacement});
    Frame(4);
    observer.game.Actors().Report(Dressed(replacement));
    guest.Input()->Delivered({world, job.task.task, third, true, false, {hall}, 1090});
    Frame(5);
    CHECK_FALSE(Dead(replacement));
    CHECK(host.HostItems()->Player(cy).alive);
    CHECK_FALSE(home.Input()->Protected(third));
    CHECK_FALSE(host.Movement().Current(third.actor));
    CHECK(guest.native.awards.empty());
}

TEST_CASE_METHOD(PairGames, "The starter supplies the victim's fall until rest, drag or disconnect",
                 "[combat][kill-move][physics][req:features/kill-moves:R3][req:features/physics:R1]")
{
    const auto active = Begin(guest, Swing());
    const auto task = guest.Queue(active);
    guest.Execute(task);
    guest.Input()->Ended(active);
    Frame(8);
    REQUIRE(Dead(guard));
    const auto* initial = guest.game.Movement().Current(guard.actor);
    REQUIRE(initial);
    REQUIRE(initial->writer == ben);
    const auto firstPlace = initial->latest.place;
    auto sample = initial->latest;
    sample.tick += 10;
    sample.place.x = 312;
    guest.game.Movement().Report({sample, {}});
    Frame(5);
    REQUIRE(host.Movement().Current(guard.actor));
    CHECK(host.Movement().Current(guard.actor)->latest == sample);
    // The host keeps the latest sample for a handoff, while each local solver continues its fall.
    CHECK(home.playback.positions.at(guard.actor) == firstPlace);
    CHECK(observer.playback.positions.at(guard.actor) == firstPlace);
    float expected = 312;
    std::optional<BodySample> oldFall;
    SECTION("The final rest is reliable even if the last sample is lost")
    {
        auto rest = sample;
        rest.tick += 30;
        rest.place.x = 404;
        expected = 404;
        guest.game.Movement().Change({MotionChange::Rest, rest});
    }
    SECTION("A drag wins before rest")
    {
        // The kill task can run before the ragdoll exists. Once it does, only the bone stream can grant a drag.
        for (auto* side : {&home, &guest, &observer})
            side->bones.Add(fallen, sample.place.x, BodyPhase::Dead).sample.root = sample.place;
        Frame(4);
        REQUIRE(host.Physics().Current(fallen));
        const auto falling = *host.Physics().Current(fallen);
        REQUIRE(falling.writer == ben);
        REQUIRE_FALSE(falling.resting);
        oldFall = falling.latest;

        auto& hand = observer.bones.At(fallen);
        hand.held = true;
        Frame(4);
        const auto* drag = observer.game.Movement().Current(guard.actor);
        REQUIRE(drag);
        REQUIRE(drag->writer == cy);
        REQUIRE(drag->driver == third);
        REQUIRE(drag->latest.action != sample.action);
        REQUIRE(drag->latest.action != falling.latest.action);
        const auto* bones = host.Physics().Current(fallen);
        REQUIRE(bones);
        REQUIRE(bones->dragger == third);
        CHECK(bones->latest.action == drag->latest.action);
        CHECK(bones->latest.parts == falling.latest.parts);

        expected = 511;
        observer.bones.Move(fallen, expected);
        hand.sample.parts.back().position.z = 17;
        Frame(5);
        REQUIRE(host.Physics().Current(fallen));
        CHECK(host.Physics().Current(fallen)->latest.parts == hand.sample.parts);
        CHECK_FALSE(host.Physics().Current(fallen)->resting);
        hand.held = false;
        Frame(40); // The released bones must be quiet for one second before the reliable rest.
    }
    SECTION("The starter leaves during the fall")
    {
        host.Leave(ben);
    }
    Frame(6);
    sample.tick += 200;
    sample.place.x = 890;
    guest.game.Movement().Change({MotionChange::Rest, sample});
    if (oldFall)
    {
        oldFall->tick = now;
        oldFall->root = sample.place;
        oldFall->parts.front().position.x = sample.place.x;
        Session sender(world, ben, ana);
        sender.Send(MessageFrom<RequestBodyEdit>({BodyChange::Rest, second, *oldFall}));
        for (auto& packet : sender.Outgoing())
            host.Bind(ben).Receive(std::move(packet.bytes));
    }
    Frame(4);
    for (auto* game : {&host, &observer.game})
    {
        const auto* rest = game->Movement().Current(guard.actor);
        REQUIRE(rest);
        CHECK(rest->resting);
        CHECK(rest->writer == ana);
        CHECK(rest->latest.action != sample.action);
        CHECK(rest->latest.place.x == expected);
    }
    for (auto* viewer : {&home, &observer})
    {
        if (!oldFall)
        {
            CHECK(viewer->playback.positions.at(guard.actor).x == expected);
            continue;
        }
        const auto* rest = viewer->game.Physics().Current(fallen);
        REQUIRE(rest);
        CHECK(rest->resting);
        CHECK(rest->writer == ana);
        CHECK(rest->dragger == ActorLife{});
        CHECK(rest->latest.root.x == expected);
        REQUIRE(rest->latest.parts.size() == 2);
        CHECK(rest->latest.parts.front().position.x == expected);
        CHECK(rest->latest.parts.back().position.z == 17);
        CHECK(viewer->bones.At(fallen).sample.root.x == expected);
        CHECK(viewer->bones.At(fallen).sample.parts == rest->latest.parts);
    }
}

TEST_CASE_METHOD(PairGames, "Two independent pairs finish in opposite order without sharing credit or controls",
                 "[kill-move][combat][pair-hold][req:party/each-players-own:R5]")
{
    const ActorLife bandit{SubjectId{7123}, LifeId{4}};
    home.playback.local[bandit.actor] = {world, bandit, 455, 17, 2, 3};
    host.Actors().Report(Dressed(bandit));
    Frame(8);
    for (auto* game : {&home, &guest, &observer})
        game->Register(bandit);

    REQUIRE(guest.Pick(Swing()));
    REQUIRE(home.Pick(Swing(bandit, third)));
    Frame(8);
    REQUIRE(home.native.calls.size() == 2);
    REQUIRE(guest.native.calls.size() == 2);
    REQUIRE(observer.native.At(third).controls == 0);
    const auto active = [](PairGame& game, ActorLife attacker) {
        const auto& instance = game.native.At(attacker).instance;
        REQUIRE(instance);
        const auto it = std::ranges::find_if(
            game.native.calls, [attacker](const auto& action) { return action.actors.attacker.body == attacker; });
        REQUIRE(it != game.native.calls.end());
        return PairEnded{it->pair, *instance};
    };
    const auto player = active(guest, second);
    const auto npc = active(home, bandit);
    const auto delayed = guest.Queue(player);
    guest.Input()->Ended(player);
    Frame(4);
    CHECK_FALSE(Dead(guard));
    CHECK_FALSE(Dead(third));
    REQUIRE(observer.native.At(third).controls == 0);
    const auto immediate = home.Queue(npc);
    home.Execute(immediate);
    home.Input()->Ended(npc);
    OtherClipsEnd(home, npc.pair);
    Frame(6);
    REQUIRE(Dead(third));
    CHECK_FALSE(Dead(guard));
    CHECK(guest.native.awards.empty());
    CHECK(observer.native.At(third).controls == 31);
    guest.Execute(delayed);
    OtherClipsEnd(guest, player.pair);
    Frame(5);
    REQUIRE(Dead(guard));
    REQUIRE(guest.native.awards.size() == 1);
    CHECK(guest.native.awards.front().blow.pair == player.pair);
    CHECK(home.native.awards.empty());
    CHECK(observer.native.awards.empty());
}

TEST_CASE_METHOD(PairGames, "An unloaded victim delays only the local statistic until the same life returns",
                 "[kill-move][combat][req:party/each-players-own:R5]")
{
    const auto active = Begin(guest, Swing());
    const auto task = guest.Queue(active);
    guest.Execute(task);
    guest.Input()->Ended(active);
    const auto body = guest.native.actors.extract(guard.actor);
    Frame(8);
    REQUIRE(Dead(guard));
    REQUIRE(host.Movement().Current(guard.actor));
    CHECK(host.Movement().Current(guard.actor)->writer == ben);
    CHECK_FALSE(guest.game.Kills().Settled());
    CHECK(guest.native.awards.empty());

    auto& seen = guest.native.actors.emplace(guard.actor, body.mapped()).first->second;
    seen.key.body.life = LifeId{901};
    Frame(3);
    CHECK(guest.native.awards.empty());
    CHECK(guest.native.deaths.empty());
    seen.key.body = guard;
    Frame(5);
    REQUIRE(guest.native.awards.size() == 1);
    CHECK(guest.native.awards.front().blow.pair == active.pair);
    CHECK(guest.game.Kills().Settled());
    Frame(3);
    CHECK(guest.native.awards.size() == 1);
    CHECK(home.native.awards.empty());
    CHECK(observer.native.awards.empty());
}

TEST_CASE_METHOD(PairGames, "Movement reads the starter's falling copy and gives rest back to the host",
                 "[combat][kill-move][physics][req:features/kill-moves:R3]")
{
    const auto pair = Begin(guest, Swing());
    const auto delivery = guest.Execute(guest.Queue(pair));
    guest.Input()->Ended(pair);
    Frame(7);
    REQUIRE(Dead(guard));
    REQUIRE(host.Movement().Current(guard.actor));
    CHECK(host.Movement().Current(guard.actor)->writer == ben);
    auto& body = guest.playback.positions.at(guard.actor);
    body = delivery.place;
    body.x = 311;
    Frame(3);
    CHECK(host.Movement().Current(guard.actor)->latest.place == body);
    CHECK_FALSE(host.Movement().Current(guard.actor)->resting);
    Frame(20); // shorter than one second at the top of a bounce
    REQUIRE_FALSE(host.Movement().Current(guard.actor)->resting);
    body.x = 399;
    Frame(20);
    REQUIRE_FALSE(host.Movement().Current(guard.actor)->resting);
    Frame(20);
    const auto* rest = host.Movement().Current(guard.actor);
    REQUIRE(rest);
    CHECK(rest->resting);
    CHECK(rest->writer == ana);
    CHECK(rest->latest.place == body);
    CHECK(home.playback.positions.at(guard.actor) == body);
    CHECK(observer.playback.positions.at(guard.actor) == body);
}

TEST_CASE_METHOD(PairGames, "The attacker's copies slide to the mark with their owner while the pair plays",
                 "[combat][kill-move][req:features/kill-moves:R3][req:general/close-enough:R3]")
{
    // 20261218-092107: the host's copy stood 35 units off until PairEnd, then moved there in one frame.
    const auto active = Begin(guest, Swing());
    auto& own = guest.playback.positions.at(second.actor);
    const auto before = own.x;
    for (int i = 0; i < 5; ++i)
    {
        own.x += 7;
        guest.playback.player = own;
        Frame();
    }
    Frame(6);
    REQUIRE(guest.Active().instance == active.instance);
    CHECK(own.x == before + 35);
    CHECK(home.playback.positions.at(second.actor).x == own.x);
    CHECK(observer.playback.positions.at(second.actor).x == own.x);
}

TEST_CASE_METHOD(PairGames, "Only the watching games slide an attacker's copy, and a player victim keeps its mark",
                 "[combat][kill-move][friendly-fire][req:features/kill-moves:R3][req:features/kill-moves:E4]")
{
    host.Movement().Change({MotionChange::Start, {first, {}, now, {hall, 60}}});
    Frame(6);
    const auto active = Begin(guest, Swing(second, first));
    const auto seen = guest.playback.positions.at(first.actor);
    const auto watched = observer.playback.positions.at(first.actor);
    auto late = host.Movement().Current(first.actor)->latest;
    late.place.x = 600;
    late.tick = now;
    host.Movement().Change({MotionChange::Rest, late});
    auto& own = guest.playback.positions.at(second.actor);
    own.x += 35;
    guest.playback.player = own;
    const auto placed = own;
    for (int i = 0; i < 8; ++i)
    {
        Frame();
        // The game that began the pair drives neither half.
        CHECK_FALSE(guest.playback.targets.contains(first.actor));
        CHECK_FALSE(guest.playback.targets.contains(second.actor));
        CHECK_FALSE(home.playback.targets.contains(first.actor));
        CHECK_FALSE(observer.playback.targets.contains(first.actor));
    }
    REQUIRE(guest.Active().instance == active.instance);
    CHECK(own == placed);
    CHECK(guest.playback.positions.at(first.actor) == seen);
    CHECK(observer.playback.positions.at(first.actor) == watched);
    CHECK(home.playback.sliding == std::set{second.actor});
    CHECK(observer.playback.sliding == std::set{second.actor});
    CHECK(home.playback.positions.at(second.actor).x == placed.x);
}

TEST_CASE_METHOD(PairGames, "One placement on entry and one at rest leave a falling player and copy to Havok",
                 "[kill-move][physics][req:features/kill-moves:R3]")
{
    const auto active = Begin(guest, Swing(second, third));
    observer.playback.waitingForRagdoll = true;
    const auto blow = guest.Execute(guest.Queue(active));
    guest.Input()->Ended(active);
    Frame(8);
    REQUIRE(observer.playback.falls.empty());
    REQUIRE(home.playback.falls.size() == 1);
    observer.playback.waitingForRagdoll = false;
    Frame(3);
    REQUIRE(observer.playback.falls.size() == 1);
    CHECK(observer.playback.player == blow.place);
    CHECK(guest.playback.falls.empty());

    auto& original = observer.playback.positions.at(third.actor);
    auto& copy = home.playback.positions.at(third.actor);
    original.x = 255;
    observer.playback.player = original;
    copy.x = 267;
    const auto* current = guest.game.Movement().Current(third.actor);
    REQUIRE(current);
    auto sample = current->latest;
    sample.tick += 50;
    sample.place.x = 313;
    guest.game.Movement().Report({sample, {}});
    Frame(7);
    REQUIRE(host.Movement().Current(third.actor)->latest == sample);
    CHECK(original.x == 255);
    CHECK(copy.x == 267);
    CHECK(observer.playback.falls.size() == 1);
    CHECK(home.playback.falls.size() == 1);

    sample.tick += 1200;
    sample.place.x = 329;
    guest.game.Movement().Change({MotionChange::Rest, sample});
    Frame(5);
    CHECK(original == sample.place);
    CHECK(copy == sample.place);
    original.x += 5;
    observer.playback.player = original;
    copy.x -= 5;
    Frame(12);
    CHECK(original.x == 334);
    CHECK(copy.x == 324);
    CHECK(observer.playback.falls.size() == 2);
    CHECK(home.playback.falls.size() == 2);
}

TEST_CASE_METHOD(PairGames, "Weapon pairs drop the guard at the killing task on either starter and release every half",
                 "[combat][kill-move][pair-hold][req:features/kill-moves:E6][req:party/each-players-own:R5]")
{
    // The measured human clips end in the blow update. The wolf task runs before the clip ends.
    const std::string name = GENERATE("KillMoveI", "KillMoveD", "KillMoveShortA", "KillMove1HMBackStab",
                                      "KillMove1HMGrappleStab", "KillMove2HM3Slash", "KillMove2HWChopKick",
                                      "KillMoveH2HBodySlam", "KillMove1HMWolfA");
    auto& starter = GENERATE(true, false) ? guest : home;
    const bool wolf = name == "KillMove1HMWolfA";
    auto attack = Swing(starter.body);
    attack.selection.lead = "pa_" + name;
    attack.selection.partner = name;
    const auto active = Begin(starter, attack);
    for (auto* game : {&home, &guest, &observer})
    {
        REQUIRE(game->native.calls.size() == 1);
        const auto& call = game->native.calls.front();
        CHECK(call.lead == attack.selection.lead);
        CHECK(call.partner == name);
        CHECK(call.actors.attacker.body == starter.body);
        REQUIRE(game->native.At(guard).instance);
        CHECK(game->native.At(guard).instance == game->native.At(starter.body).instance);
    }
    const auto replay = observer.Queue(observer.Active());
    CHECK_FALSE(observer.Input()->Permitted(replay.task));
    observer.Execute(replay);
    CHECK_FALSE(observer.native.At(guard).dead);

    // The host's guard dies on the host as its own NPC, with its killer; the guest's copy of it never credits.
    const bool own = &starter == &home;
    const auto job = starter.Queue(active);
    REQUIRE(starter.Input()->Permitted(job.task));
    if (own)
        CHECK(job.credit == starter.body);
    else
        CHECK_FALSE(job.credit);
    if (!wolf)
        starter.Input()->Ended(active);
    starter.Execute(job);
    REQUIRE(starter.native.At(guard).dead);
    OtherClipsEnd(starter, active.pair);
    Frame(4);
    REQUIRE(Dead(guard));
    for (auto* game : {&home, &guest, &observer})
    {
        CHECK(game->native.At(guard).dead);
        if (game != &starter)
        {
            REQUIRE(game->native.credits.size() == 1);
            CHECK(game->native.credits.front() == starter.body);
            CHECK(game->native.awards.empty());
        }
    }
    if (wolf)
        starter.Input()->Ended(active);
    Frame(6);
    // A native kill by the host's player counted the statistic itself: only the guest starter gets the award.
    if (own)
        CHECK(starter.native.awards.empty());
    else
    {
        REQUIRE(starter.native.awards.size() == 1);
        CHECK(starter.native.awards.front().reward == starter.player);
    }
    for (auto* game : {&home, &guest, &observer})
    {
        CHECK_FALSE(game->Input()->Protected(guard));
        for (const auto actor : {starter.body, guard})
        {
            CHECK_FALSE(game->native.At(actor).killFlag);
            CHECK_FALSE(game->native.At(actor).instance);
        }
    }
}

TEST_CASE_METHOD(PairGames, "A host clip ending early still takes the guest's confirmed blow",
                 "[combat][kill-move][pair-hold][req:features/kill-moves:E6]")
{
    const auto active = Begin(guest, Swing());
    home.Input()->Ended(home.Active());
    Frame(3);
    REQUIRE_FALSE(home.native.At(guard).instance);
    REQUIRE(home.Input()->Protected(guard));
    REQUIRE_FALSE(Dead(guard));
    guest.Execute(guest.Queue(active));
    Frame(4);
    REQUIRE(Dead(guard));
    REQUIRE(home.native.credits.size() == 1);
    CHECK(home.native.credits.front() == second);
    CHECK(guest.native.At(guard).clipDeath);
    guest.Input()->Ended(active);
    Frame(6);
    CHECK_FALSE(guest.native.At(guard).clipDeath);
}

TEST_CASE_METHOD(PairGames, "A death outside the clip cannot supply its queued kill",
                 "[combat][kill-move][pair-hold][req:features/kill-moves:E7]")
{
    const auto active = Begin(guest, Swing());
    const auto job = guest.Queue(active);
    guest.native.At(guard).dead = true;
    guest.Execute(job);
    Frame(10);
    CHECK(guest.native.At(guard).dead);
    CHECK_FALSE(Dead(guard));
    CHECK(home.native.deaths.empty());
    CHECK(guest.native.awards.empty());
    CHECK(guest.game.Kills().Totals().delivered == 0);
}

TEST_CASE_METHOD(PairGames, "The fallen player's own game knows the confirmed killer without awarding the kill",
                 "[combat][kill-move][friendly-fire][req:party/between-players:R3]")
{
    const auto active = Begin(guest, Swing(second, third));
    const auto job = guest.Queue(active);
    CHECK_FALSE(job.credit);
    guest.Execute(job);
    guest.Input()->Ended(active);
    OtherClipsEnd(guest, active.pair);
    Frame(8);
    REQUIRE(Dead(third));
    REQUIRE(observer.native.credits.size() == 1);
    CHECK(observer.native.credits.front() == second);
    REQUIRE(home.native.credits.size() == 1);
    CHECK_FALSE(home.native.credits.front());
    for (const auto* game : {&home, &guest, &observer})
        CHECK(game->native.awards.empty());
}

TEST_CASE_METHOD(PairGames, "A fallen player's own clip reaches its blow after the starter's, then dies",
                 "[combat][kill-move][friendly-fire][req:features/kill-moves:E6][req:party/between-players:R3]")
{
    const auto active = Begin(guest, Swing(second, third));
    auto& own = observer.native;
    REQUIRE(own.At(third).instance);
    REQUIRE(own.At(third).killFlag);
    const auto job = guest.Queue(active);
    guest.Input()->Ended(active);
    guest.Execute(job);
    Frame(8);
    REQUIRE(Dead(third));
    // The starter's clip ran ahead and its pair is retired: the fallen player's clip has not reached KillActor yet.
    CHECK(own.deaths.empty());
    CHECK(own.stopped.empty());
    CHECK(own.At(third).instance);
    CHECK(own.At(second).instance);
    observer.VictimClipEnds(active.pair);
    Frame(4);
    REQUIRE(own.deaths.size() == 1);
    CHECK(own.credits.front() == second);
    CHECK(own.cutByDeath == 0);
    CHECK(own.stopped.empty());
    CHECK(own.At(third).dead);
    CHECK_FALSE(own.At(second).instance);
    CHECK_FALSE(own.At(second).killFlag);
    CHECK_FALSE(observer.Input()->Protected(third));
}

TEST_CASE_METHOD(PairGames, "A wolf dies at its own clip's blow in every game, not when that clip leaves the kill move",
                 "[combat][kill-move][req:features/kill-moves:E6]")
{
    const auto active = Begin(guest, Swing(second, guard));
    for (auto* game : {&home, &observer})
        REQUIRE(game->native.At(guard).instance);
    const auto job = guest.Queue(active);
    guest.Input()->Ended(active);
    guest.Execute(job);
    Frame(8);
    REQUIRE(Dead(guard));
    for (auto* game : {&home, &observer})
    {
        CHECK(game->native.deaths.empty());
        // The clip still runs after KillActor: its kill flag stays until KillMoveEnd.
        game->native.Strike(guard);
    }
    Frame(4);
    for (auto* game : {&home, &observer})
    {
        CAPTURE(game == &home);
        auto& own = game->native;
        REQUIRE(own.deaths.size() == 1);
        CHECK(own.cutByDeath == 0);
        CHECK(own.At(guard).dead);
        CHECK_FALSE(own.At(guard).instance);
        CHECK_FALSE(own.At(second).instance);
        CHECK_FALSE(own.At(second).killFlag);
    }
}

TEST_CASE_METHOD(PairGames, "A non-attacking game kills a giant while its synchronized instance is still live",
                 "[combat][kill-move][giant-ragdoll][req:features/kill-moves:E6]")
{
    // A giant's victim clip raises KillMoveEnd + KillActor while its synchronized instance stays live;
    // ActionDeath (5DD59) reads GetPairedAnimation (cond 313 -> IsInInstance) and picks Ragdoll (D3D5A)
    // only while the instance is still live, otherwise DeathAnimation (C8690, refused by GiantProject).
    const bool guestAttacks = GENERATE(true, false);
    auto& starter = guestAttacks ? guest : home;
    auto& follower = guestAttacks ? home : guest;
    const auto active = Begin(starter, Swing(starter.body, guard));
    auto& own = follower.native;
    REQUIRE(own.At(guard).instance);

    SECTION("The starter's blow arrives before the other game's clip reaches KillActor")
    {
        const auto job = starter.Queue(active);
        starter.Execute(job);
        starter.Input()->Ended(active);
        Frame(8);
        REQUIRE(Dead(guard));
        REQUIRE(starter.native.deathBranch.at(guard.actor) == FakeKillMoves::DeathBranch::Ragdoll);
        CHECK(own.deaths.empty());
        // The giant's clip clears killFlag (KillMoveEnd) and strikes (KillActor) without ending the instance.
        own.EndKillMove(guard);
        own.Strike(guard);
        Frame(4);
        REQUIRE(own.deaths.size() == 1);
        CHECK(own.deathBranch.at(guard.actor) == FakeKillMoves::DeathBranch::Ragdoll);
        CHECK(own.cutByDeath == 0);
        CHECK(own.At(guard).dead);
        CHECK_FALSE(own.At(guard).instance);
        CHECK_FALSE(own.At(starter.body).instance);
        CHECK_FALSE(own.At(starter.body).killFlag);
        CHECK(follower.game.Kills().Settled());
    }
    SECTION("The other game's clip strikes before the starter's finishing blow arrives")
    {
        own.EndKillMove(guard);
        own.Strike(guard);
        const auto job = starter.Queue(active);
        starter.Input()->Ended(active);
        Frame(3);
        // Starter has entered Finishing while its queued kill is still in flight: keep the instance live.
        REQUIRE(own.At(guard).instance);
        CHECK(own.deaths.empty());
        starter.Execute(job);
        Frame(6);
        REQUIRE(Dead(guard));
        REQUIRE(own.deaths.size() == 1);
        CHECK(own.deathBranch.at(guard.actor) == FakeKillMoves::DeathBranch::Ragdoll);
        CHECK(own.cutByDeath == 0);
        CHECK(own.At(guard).dead);
        CHECK_FALSE(own.At(guard).instance);
        CHECK_FALSE(own.At(starter.body).instance);
        CHECK_FALSE(own.At(starter.body).killFlag);
        CHECK(follower.game.Kills().Settled());
    }
    SECTION("The other game's clip strikes, then the starter's queued kill is cancelled")
    {
        own.EndKillMove(guard);
        own.Strike(guard);
        const auto job = starter.Queue(active);
        starter.Input()->Ended(active);
        Frame(3);
        starter.Input()->Cancelled({world, job.task.task});
        Frame(8);
        CHECK_FALSE(Dead(guard));
        CHECK(own.deaths.empty());
        CHECK_FALSE(own.At(guard).instance);
        CHECK_FALSE(own.At(starter.body).instance);
        CHECK_FALSE(own.At(starter.body).killFlag);
        CHECK(follower.game.Kills().Settled());
    }
}

TEST_CASE_METHOD(PairGames, "A pair cut short without a blow ends on every game at once",
                 "[combat][kill-move][friendly-fire][req:features/kill-moves:R2]")
{
    const auto active = Begin(guest, Swing(second, third));
    for (auto* game : {&home, &observer})
        REQUIRE(game->native.At(third).instance);
    SECTION("The attacker is staggered or dies: its clip ends before the blow")
    {
        guest.Input()->Ended(active);
        Frame(8);
    }
    SECTION("The starter leaves")
    {
        host.Leave(ben);
        Frame(8);
    }
    for (auto* game : {&home, &observer})
    {
        CAPTURE(game == &home);
        auto& own = game->native;
        CHECK_FALSE(own.At(third).instance);
        CHECK_FALSE(own.At(third).killFlag);
        CHECK_FALSE(own.At(third).dead);
        CHECK(own.deaths.empty());
    }
    CHECK_FALSE(Dead(third));
    CHECK_FALSE(observer.Input()->Protected(third));
}
