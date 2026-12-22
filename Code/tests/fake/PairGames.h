#pragma once
#include <fake/BodyGames.h>
#include <fake/FakeCombat.h>
#include <fake/FakeKillMoves.h>
#include <fake/FixtureGame.h>
#include <fake/RideGames.h>

namespace Coop::Tests
{
inline Attack Swing(ActorLife aAttacker = second, ActorLife aVictim = guard, uint64_t aNumber = 1)
{
    return {aAttacker, aVictim, aNumber, {6, 155, 226, 89, "pa_KillMove", "VictimStart"}};
}

struct PairGame
{
    PlayerId player;
    ActorLife body;
    FakeInventory bag;
    FakeCopies actors;
    FakePlayback playback{actors};
    FakeSave files{bag, actors};
    FakeMounts mounts{playback};
    FakeKillMoves native{playback.positions};
    FakeCombat combat;
    FakeBodies bones;
    FixtureGame game;
    [[nodiscard]] bool Press(ActorLife aHorse)
    {
        return mounts.Activate(game, body, aHorse);
    }
    uint64_t nextTask{};
    PairGame(PlayerId aPlayer, ActorLife aBody)
        : player(aPlayer), body(aBody), game(world, aPlayer, ana, aBody,
                                             {.inventory = bag,
                                              .copies = &actors,
                                              .movement = &playback,
                                              .animation = &playback,
                                              .saves = &files,
                                              .mounts = &mounts,
                                              .kills = &native,
                                              .combat = &combat,
                                              .physics = &bones})
    {
        playback.local[body.actor] = {world, body, 20, 2, 3, 4};
    }
    void Register(ActorLife aBody)
    {
        const auto seen = playback.ObserveController(world, aBody);
        REQUIRE(seen);
        auto& actor = native.actors[aBody.actor];
        actor.key = seen->key;
        const auto view = game.Actors().Status();
        const auto& record = view->actors.at(aBody.actor).record;
        actor.player = record.player;
        native.eligibility[aBody.actor] = {actor.key, record.player, record.owner != player, false, true, false};
        playback.positions.try_emplace(aBody.actor, Location{hall, player == ben ? 210.f : 65.f});
        actor.hasClip = true;
        actor.controls = 31;
        actor.camera = 2;
        actor.random = 4;
    }
    [[nodiscard]] std::shared_ptr<PairCallbacks> Input()
    {
        return game.Kills().Callbacks();
    }
    [[nodiscard]] bool Pick(const Attack& aAttack, PairSource aSource = PairSource::Selection)
    {
        return native.input && native.Pick(*native.input, aAttack, aSource);
    }
    // The ordinary controls retry is a graph event, independent of the pair grant.
    void RecordPlainSwing(uint64_t aTick)
    {
        REQUIRE(native.swings.size() == 1);
        const auto key = playback.local.at(body.actor);
        auto point = Loop(key.graph, aTick - 100);
        point.next.stream.body = body;
        playback.Emit(key, point);
        playback.Emit(key, {point.next, {Event(71), StepAt(aTick)}});
    }
    PairEnded Active()
    {
        REQUIRE_FALSE(native.calls.empty());
        const auto& call = native.calls.back();
        const auto& actor = native.At(call.actors.attacker.body);
        REQUIRE(actor.instance);
        return {call.pair, *actor.instance};
    }
    // A person's victim clip sends PairEnd, KillMoveEnd and KillActor in one update (kill-moves.md): the instance ends.
    void VictimClipEnds(ActionId aPair)
    {
        for (const auto& call : native.calls)
        {
            auto& victim = native.At(call.actors.victim.body);
            if (call.pair != aPair || !victim.instance || !victim.killFlag)
                continue;
            const PairEnded ended{aPair, *victim.instance};
            native.EndKillMove(call.actors.victim.body);
            for (auto& [id, actor] : native.actors)
                if (actor.instance == ended.instance)
                    actor.instance.reset();
            Input()->Ended(ended);
        }
    }
    struct Job
    {
        QueuedKill task;
        std::optional<ActorLife> credit;
        bool allowed{};
    };
    Job Queue(const PairEnded& aPair, Origin aOrigin = Origin::ClipKill)
    {
        const auto& keys = aPair.instance.actors;
        const auto& record = game.Actors().Status()->actors.at(keys.victim.body.actor).record;
        const QueuedKill task{TaskId{++nextTask},
                              aPair.pair,
                              aPair.instance,
                              keys.attacker.body,
                              keys.victim.body,
                              aOrigin,
                              record.player,
                              record.owner != player};
        native.queued[keys.victim.body.actor] = {keys.victim, native.processes[keys.victim.body.actor]};
        const auto permission = Input()->Queued(task);
        return {task, permission.credit, permission.allowed};
    }
    KillDelivery Execute(const Job& aJob, bool aHeld = false)
    {
        auto& actor = native.At(aJob.task.victim);
        const auto& target = aJob.task.instance.actors.victim;
        const auto it = native.queued.find(target.body.actor);
        const bool owned = it != native.queued.end() && it->second.target == target && native.OwnsTask(it->second);
        if (owned)
            native.queued.erase(it);
        const bool alive = !actor.dead;
        if (owned && actor.key == target && !aHeld && aJob.allowed && Input()->Permitted(aJob.task))
        {
            native.deathBranch[actor.key.body.actor] =
                actor.instance ? FakeKillMoves::DeathBranch::Ragdoll : FakeKillMoves::DeathBranch::DeathAnimation;
            actor.dead = true;
            if (alive)
                native.events[actor.key.body.actor].Begin();
        }
        auto place = actor.place;
        place.lying = true;
        KillDelivery done{world, aJob.task.task, actor.key.body, alive, !actor.dead, place, native.tick};
        Input()->Delivered(done);
        return done;
    }
};

struct PairGames
{
    PairGame home{ana, first}, guest{ben, second}, observer{cy, third};
    FixtureGame& host = home.game;
    uint64_t now{1200};
    Session* watch{};

    PairGames()
    {
        for (auto* current : {&home, &guest, &observer})
        {
            REQUIRE(host.Join(current->player, {current->body}));
            current->game.Actors().Report(Dressed(current->body));
        }
        for (const auto npc : {guard, bay})
        {
            home.playback.local[npc.actor] = {world, npc, 301, 13, 2, 3};
            host.Actors().Report(Dressed(npc));
        }
        host.Rides().Report({bay, {}, {hall, 10}, 800});
        Frame(12);
        for (auto* current : {&home, &guest, &observer})
            for (const auto actor : {first, second, third, guard, bay})
                current->Register(actor);
    }
    void Receive(PairGame& aGame)
    {
        for (auto& packet : aGame.game.Outgoing())
            host.Bind(aGame.player).Receive(std::move(packet.bytes));
    }
    void Frame(int aCount = 1)
    {
        for (int i = 0; i < aCount; ++i)
        {
            Receive(guest);
            Receive(observer);
            host.UpdateAt(now);
            for (auto& packet : host.Outgoing())
            {
                if (watch && packet.destination == watch->Local())
                    watch->Bind(ana).Receive(packet.bytes);
                for (const auto* target : {&guest, &observer})
                {
                    if (packet.destination != target->player)
                        continue;
                    target->game.Bind(ana).Receive(std::move(packet.bytes));
                    break;
                }
            }
            for (auto* current : {&guest, &observer})
                current->game.UpdateAt(now);
            for (auto* current : {&home, &guest, &observer})
                current->game.BetweenFrames();
            for (auto* current : {&home, &guest, &observer})
            {
                auto& native = current->native;
                for (auto& [id, events] : native.events)
                    if (events.pending && native.actors.contains(id) && native.eligibility.contains(id))
                        events.Rest(native.eligibility.at(id).copy, native.actors.at(id).killFlag);
            }
            // Advance the real playback clock through its minimum 60 ms interpolation delay.
            now += 33;
        }
    }
    PairEnded Begin(PairGame& aStarter, const Attack& aAttack)
    {
        REQUIRE(aStarter.Pick(aAttack));
        Frame(6);
        return aStarter.Active();
    }
    // Every other game's own victim clip reaches its blow after the starter's.
    void OtherClipsEnd(const PairGame& aStarter, ActionId aPair)
    {
        for (auto* current : {&home, &guest, &observer})
            if (current != &aStarter)
                current->VictimClipEnds(aPair);
    }
    bool Dead(ActorLife aBody)
    {
        return host.Actors().Status()->actors.at(aBody.actor).record.actor.state.dead;
    }
};
} // namespace Coop::Tests
