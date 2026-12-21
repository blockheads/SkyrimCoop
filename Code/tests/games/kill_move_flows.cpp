#include <fake/LoadingHost.h>
#include <fake/PairGames.h>
#include <game/GameInput.h>
#include <thread>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(PairGames, "A deferred kill move keeps the input-frame wind-up until the grant reaches that swing",
                 "[combat][kill-move][pair-hold][req:features/kill-moves:R2][req:general/once:R2]")
{
    const auto attack = Swing();
    const auto kills = guest.Input();
    CHECK_FALSE(guest.Pick(attack, PairSource::Replay));
    CHECK_FALSE(guest.Pick(attack, PairSource::Granted));
    REQUIRE(guest.Pick(attack));
    CHECK(guest.native.swings == std::vector{attack});
    CHECK(guest.native.calls.empty());
    CHECK(home.native.calls.empty());
    Frame(2);
    REQUIRE(guest.native.calls.size() == 1);
    const auto& start = guest.native.calls.front();
    CHECK(start.type == 2);
    CHECK(start.flag);
    CHECK(start.action == attack.selection.action);
    CHECK(start.idle == attack.selection.idle);
    CHECK(start.lead == attack.selection.lead);
    CHECK(start.partner == attack.selection.partner);
    CHECK(start.source == PairSource::Granted);
    CHECK(guest.native.At(second).random == attack.selection.random);
    CHECK(guest.native.At(guard).clipDeath);
    CHECK(guest.Input()->Protected(guard));
    CHECK(observer.native.calls.empty());
    Frame(5);
    for (auto* game : {&home, &observer})
    {
        REQUIRE(game->native.calls.size() == 1);
        CHECK(game->native.calls.front().source == PairSource::Replay);
        CHECK(game->native.swings.empty());
        CHECK(game->native.At(second).place == guest.native.At(second).place);
        CHECK(game->native.At(guard).place == guest.native.At(guard).place);
        REQUIRE(game->native.At(guard).instance);
        CHECK(game->native.At(guard).instance == game->native.At(second).instance);
        CHECK_FALSE(game->native.At(guard).clipDeath);
    }
    kills->Ended(guest.Active());
    Frame(7);
    CHECK_FALSE(kills->Protected(guard));
    CHECK_FALSE(guest.native.At(guard).clipDeath);
    CHECK(guest.native.At(second).random == 4);
    CHECK(guest.native.swings.size() == 1);
    for (const auto* side : {&home, &guest, &observer})
        CHECK(side->native.calls.size() == 1);
    CHECK_FALSE(Dead(guard));
}

TEST_CASE_METHOD(PairGames, "Two guests compete for one NPC, the other keeps a single ordinary swing",
                 "[combat][kill-move][pair-hold][req:features/kill-moves:R1]")
{
    REQUIRE(guest.Pick(Swing()));
    REQUIRE(observer.Pick(Swing(third)));
    observer.RecordPlainSwing(now);
    Frame(8);
    REQUIRE(home.playback.events.size() == 1);
    CHECK(home.playback.events.front().first == 71);
    CHECK_FALSE(home.native.At(third).instance);
    observer.combat.input->Landed({third, guard, 20});
    Frame(5);
    CHECK(home.combat.hits.empty());
    CHECK_FALSE(Dead(guard));
    CHECK(guest.native.swings.size() == 1);
    CHECK(observer.native.swings.size() == 1);
    for (auto* game : {&home, &guest, &observer})
    {
        REQUIRE(game->native.calls.size() == 1);
        CHECK(game->native.calls.front().actors.attacker.body == second);
        CHECK(game->Input()->Protected(guard));
    }
    guest.Input()->Ended(guest.Active());
    Frame(6);
    CHECK_FALSE(home.Input()->Protected(guard));
    const auto next = Begin(observer, Swing(third, guard, 2));
    CHECK(next.instance.actors.attacker.body == third);
}

TEST_CASE_METHOD(PairGames, "A player cannot be claimed by two kill moves",
                 "[combat][kill-move][pair-hold][req:party/between-players:R2]")
{
    REQUIRE(guest.Pick(Swing(second, first)));
    REQUIRE(observer.Pick(Swing(third, first)));
    Frame(7);
    for (auto* game : {&home, &guest, &observer})
    {
        REQUIRE(game->native.calls.size() == 1);
        CHECK(game->native.calls.front().actors.attacker.body == second);
        CHECK(game->native.calls.front().actors.victim.body == first);
        CHECK(game->Input()->Protected(first));
    }
    guest.Input()->Ended(guest.Active());
    Frame(6);
    CHECK_FALSE(home.Input()->Protected(first));
}

TEST_CASE_METHOD(PairGames, "A swing passes through fellow riders and they become targets once off the horse",
                 "[combat][mounts][passengers][friendly-fire][kill-move][req:party/between-players:R2]")
{
    // Only the driver can draw a weapon. Put the attacker in that seat.
    REQUIRE(guest.Press(bay));
    Frame(7);
    REQUIRE(std::get<Driven>(host.Rides().Current(bay.actor)->state).driver.body == second);
    for (auto* passenger : {&home, &observer})
    {
        REQUIRE(passenger->Press(bay));
        Frame(8);
    }
    const auto& links = guest.mounts.links;
    const auto mount = [&](ActorLife aRider) {
        const auto it = links.find(aRider.actor);
        return it == links.end() ? 0u : static_cast<uint32_t>(it->second.horse.actor);
    };
    REQUIRE(mount(second) != 0);
    REQUIRE(mount(first) == mount(second));
    REQUIRE(mount(third) == mount(second));
    const auto swing = [&] {
        // The native sweep keeps the nearest remaining hit. A later actor in the cone still counts.
        for (const auto target : {first, third, guard})
        {
            const auto side = target == guard ? CombatSide::NpcCopy : CombatSide::OtherPlayer;
            if (!CombatCallbacks::RideTogether(CombatSide::Here, side, mount(second), mount(target)))
            {
                guest.combat.input->Landed({second, target, 18});
                break;
            }
        }
        Frame(7);
    };
    swing();
    REQUIRE(home.combat.hits.size() == 1);
    CHECK(home.combat.hits.front().victim == guard);
    CHECK(observer.combat.hits.empty());

    // Even an unfiltered contact which reached the host cannot hurt a fellow rider.
    guest.combat.input->Landed({second, first, 30});
    guest.combat.input->Landed({second, third, 30});
    home.combat.input->Landed({first, second, 30});
    REQUIRE(guest.Pick(Swing(second, first)));
    Frame(7);
    CHECK(home.combat.hits.size() == 1);
    CHECK(observer.combat.hits.empty());
    CHECK(guest.combat.hits.empty());
    CHECK(guest.native.calls.empty());
    const auto link = guest.mounts.Remove(second.actor);
    guest.game.Rides().Inputs()->Detached({link});
    Frame(8);
    REQUIRE(mount(second) == 0);
    swing();
    REQUIRE(home.combat.hits.size() == 2);
    CHECK(home.combat.hits.back().victim == first);
}

TEST_CASE_METHOD(PairGames, "The kill move cannot claim a ridden victim or its driver",
                 "[mounts][combat][kill-move][pair-hold][req:features/kill-moves:R2]")
{
    REQUIRE(home.Press(bay));
    Frame(7);
    REQUIRE(std::holds_alternative<Driven>(host.Rides().Current(bay.actor)->state));
    REQUIRE(guest.Pick(Swing(second, bay)));
    Frame(5);
    REQUIRE(guest.Pick(Swing(second, first, 2)));
    Frame(5);
    CHECK(guest.native.swings.size() == 2);
    CHECK(guest.native.calls.empty());
    CHECK(home.mounts.links.contains(first.actor));
    const auto link = home.mounts.Remove(first.actor);
    host.Rides().Inputs()->Detached({link});
    Frame(5);
    const auto granted = Begin(guest, Swing(second, bay, 3));
    CHECK(granted.instance.actors.victim.body == bay);
}

TEST_CASE_METHOD(PairGames, "A late grant or a failed start leaves one plain swing and releases both actors",
                 "[kill-move][pair-hold][req:features/kill-moves:R2]")
{
    const auto attack = Swing();
    REQUIRE(guest.Pick(attack));
    SECTION("A normal hit closed the window")
    {
        guest.Input()->Hit(second, attack.swing);
    }
    SECTION("A new attack replaced it")
    {
        ++guest.native.At(second).swing;
    }
    SECTION("The victim was knocked down")
    {
        guest.native.At(guard).knockedDown = true;
    }
    SECTION("The victim changed life")
    {
        guest.native.At(guard).key.body.life = LifeId{555};
    }
    SECTION("The original sweep is blocked")
    {
        guest.native.blocked = true;
    }
    SECTION("Only the lead started")
    {
        guest.native.noPartner = true;
    }
    SECTION("The native call reported failure after attachment")
    {
        guest.native.fail = true;
    }
    Frame(8);
    CHECK(guest.native.swings.size() == 1);
    CHECK(home.native.calls.empty());
    CHECK_FALSE(guest.native.At(second).instance);
    CHECK_FALSE(guest.native.At(second).killFlag);
    CHECK_FALSE(guest.native.At(guard).clipDeath);
    CHECK(guest.native.At(second).random == 4);
    CHECK_FALSE(home.Input()->Protected(guard));
    CHECK_FALSE(Dead(guard));
    REQUIRE(observer.Pick(Swing(third)));
    Frame(4);
    REQUIRE(observer.native.At(guard).instance);
}

TEST_CASE_METHOD(PairGames, "Only an approved replay sweep can bypass a blocked mark and restrict the victim",
                 "[kill-move][replay][pair-hold][req:features/kill-moves:E8]")
{
    guest.native.blocked = true;
    guest.native.stopBoth = GENERATE(true, false);
    bool succeeds = false;
    SECTION("The approved victim mark")
    {
        succeeds = true;
    }
    SECTION("A different sweep stays blocked")
    {
        guest.native.otherSweep = true;
    }
    SECTION("A clip without both kill flags never owns controls")
    {
        guest.native.missingFlag = true;
    }
    const auto original = guest.native.At(second).place;
    const auto active = Begin(home, Swing(guard, second));
    REQUIRE(guest.native.calls.size() == 1);
    CHECK(guest.native.restrictions == (succeeds ? 1 : 0));
    if (succeeds)
    {
        CHECK(guest.native.At(second).controls == 0);
        CHECK(guest.native.At(second).camera == 7);
        CHECK(guest.native.At(second).place == home.native.At(second).place);
    }
    else
    {
        CHECK(guest.native.At(second).place == original);
        CHECK(guest.native.At(second).controls == 31);
        CHECK_FALSE(guest.native.At(second).instance);
    }
    home.Input()->Ended(active);
    Frame(8);
    CHECK(guest.native.At(second).controls == 31);
    CHECK(guest.native.At(second).camera == 2);
    CHECK_FALSE(guest.native.At(second).killFlag);
    if (succeeds)
        CHECK(guest.native.stopped.size() == (guest.native.stopBoth ? 1 : 2));
}

TEST_CASE_METHOD(PairGames, "A later unrelated instance survives cleanup when the starter disconnects",
                 "[kill-move][pair-hold][session-exit][req:features/kill-moves:E4]")
{
    const auto active = Begin(guest, Swing(second, third));
    REQUIRE(observer.native.At(third).controls == 0);
    auto replacement = observer.Active().instance;
    replacement.id = InstanceId{902};
    observer.native.At(second).instance = replacement;
    host.Leave(ben);
    Frame(6);
    CHECK(observer.native.At(second).instance == replacement);
    CHECK_FALSE(observer.native.At(third).instance);
    CHECK(observer.native.At(third).controls == 31);
    CHECK(observer.native.At(third).camera == 2);
    CHECK_FALSE(home.Input()->Protected(third));
    CHECK_FALSE(Dead(third));
    CHECK(home.native.awards.empty());
    CHECK(active.instance.id != replacement.id);
}

TEST_CASE_METHOD(LoadingHost, "A paused native load cannot start a wind-up or a pending pair",
                 "[kill-move][load][req:features/session:R3]")
{
    const auto selection = pairs.input;
    REQUIRE(selection);
    REQUIRE(pairs.Pick(*selection, Swing(player)));
    net.Update(now); // Selected on this frame, before the native playback pass.
    REQUIRE_FALSE(net.Playing()->Kills().Settled());
    Pending();
    const SelectedSwing next{Swing(player, guard, 2), {pairs.At(player).key, pairs.At(guard).key}, true};
    // As in 32803, consume the targeted selection without requesting a pair.
    CHECK(selection->Select(next, PairSource::Selection, native.input->CanAct()));
    Frame(4);
    CHECK(pairs.swings.size() == 1);
    CHECK(pairs.calls.empty());
    native.nextWorld = WorldId{991};
    native.frame.changingWorld = false;
    native.frame.ordinary = LoadResult::Loaded;
    Frame(6);
    REQUIRE(net.Playing());
    CHECK(net.Playing()->World() == native.nextWorld);
    CHECK(pairs.input != selection);
    CHECK(pairs.calls.empty());
}

TEST_CASE_METHOD(LoadingHost, "A refused native load reopens the original world's selection callback",
                 "[kill-move][load][req:features/session:R3]")
{
    const auto input = native.input;
    const auto selection = pairs.input;
    REQUIRE(selection);
    Pending();
    const SelectedSwing pick{Swing(player), {pairs.At(player).key, pairs.At(guard).key}, true};
    CHECK(selection->Select(pick, PairSource::Selection, input->CanAct()));
    CHECK(net.Playing()->Kills().Settled());
    Refuse();
    REQUIRE(native.input == input);
    REQUIRE(pairs.input == selection);
    REQUIRE(pairs.Pick(*selection, Swing(player, guard, 2)));
    Frame(6);
    REQUIRE(pairs.calls.size() == 1);
    CHECK(pairs.swings.size() == 1);
}

TEST_CASE_METHOD(PairGames, "Another selection callback cannot reopen a swing after its ordinary hit",
                 "[combat][kill-move][pair-hold][req:features/kill-moves:R2]")
{
    const auto swing = Swing();
    const auto kills = guest.Input();
    REQUIRE(guest.Pick(swing));
    kills->Hit(swing.attacker, swing.swing);
    const SelectedSwing repeat{swing, {guest.native.At(second).key, guest.native.At(guard).key}, true};
    REQUIRE(kills->Select(repeat, PairSource::Selection, true));
    Frame(7);
    CHECK(guest.native.swings.size() == 1);
    CHECK(guest.native.calls.empty());
    CHECK_FALSE(kills->Protected(guard));
}

TEST_CASE_METHOD(PairGames, "A local selection on a copy cannot start another player's ordinary swing",
                 "[combat][kill-move][copies][req:general/same-on-every-game:R4]")
{
    REQUIRE(observer.Pick(Swing()));
    REQUIRE(home.Pick(Swing()));
    Frame(6);
    CHECK(home.native.swings.empty());
    CHECK(observer.native.swings.empty());
    CHECK(observer.native.calls.empty());
}

TEST_CASE_METHOD(PairGames, "The worker defers selection, the input frame swings, only the grant can start the pair",
                 "[kill-move][pair-hold][req:features/kill-moves:R2]")
{
    const auto attack = Swing();
    const auto input = guest.Input();
    const auto before = input->Read();
    REQUIRE(before);
    REQUIRE(guest.native.input == input);
    REQUIRE(guest.game.Kills().Settled());
    bool deferred{};
    std::thread worker([&] { deferred = guest.native.Pick(*input, attack); });
    worker.join();
    REQUIRE(deferred);
    CHECK(guest.native.swings == std::vector{attack});
    CHECK(guest.native.calls.empty());
    CHECK_FALSE(guest.game.Kills().Settled());
    CHECK_FALSE(input->Protected(guard));

    size_t starts{};
    SECTION("Only the serial update can submit the request")
    {
        Frame();
        CHECK(guest.native.calls.empty());
        CHECK_FALSE(guest.game.Kills().Settled());
        Frame();
        REQUIRE(guest.native.calls.size() == 1);
        starts = 1;
        const auto active = guest.Active();
        CHECK(guest.native.calls.front().instance == active.instance.id);
        CHECK(input->Protected(guard));
        CHECK(before->claims.empty());
        input->Ended(active);
    }
    SECTION("The ordinary hit already happened by the first drain")
    {
        guest.native.At(second).hit = true;
        input->Hit(second, attack.swing);
    }
    SECTION("The target registration changed after sending but before grant")
    {
        Frame();
        ++guest.native.At(guard).key.registration;
    }
    SECTION("The ordinary hit closed the admitted swing")
    {
        Frame();
        input->Hit(second, attack.swing);
    }
    Frame(8);
    CHECK(guest.native.calls.size() == starts);
    CHECK(guest.native.swings == std::vector{attack});
    CHECK_FALSE(guest.native.At(guard).instance);
    CHECK(guest.game.Kills().Settled());
    CHECK_FALSE(home.Input()->Protected(guard));
    CHECK_FALSE(Dead(guard));
}

TEST_CASE_METHOD(PairGames, "A copied selection or an unknown target cannot request a grant",
                 "[kill-move][copies][req:features/kill-moves:R2]")
{
    const auto input = guest.Input();
    CHECK_FALSE(guest.native.Pick(*input, Swing(), PairSource::Replay));
    CHECK_FALSE(guest.native.Pick(*input, Swing(), PairSource::Granted));
    REQUIRE(guest.native.Eligibility(second));
    CHECK_FALSE(guest.native.Eligibility(second)->copy);
    REQUIRE(guest.native.Eligibility(guard));
    CHECK(guest.native.Eligibility(guard)->copy);
    REQUIRE(home.native.Eligibility(guard));
    CHECK_FALSE(home.native.Eligibility(guard)->copy);
    REQUIRE(guest.native.Pick(*input, Swing(third)));
    CHECK(guest.native.swings.empty());
    guest.native.actors.erase(guard.actor);
    CHECK_FALSE(guest.native.Eligibility(guard));
    REQUIRE(guest.native.Pick(*input, Swing()));
    CHECK(guest.native.swings == std::vector{Swing()});
    CHECK(guest.game.Kills().Settled());
    Frame(6);
    CHECK(guest.native.calls.empty());
    CHECK_FALSE(home.Input()->Protected(guard));
}

TEST_CASE_METHOD(PairGames, "A swing interrupted before HitFrame settles even with an outstanding grant",
                 "[kill-move][save][req:features/kill-moves:R2]")
{
    const auto attack = Swing();
    REQUIRE(guest.native.Pick(*guest.Input(), attack));
    Frame();
    REQUIRE_FALSE(guest.game.Kills().Settled());
    SECTION("AttackStop")
    {
        guest.native.swingStates[second.actor] = {0, false, false, true};
    }
    SECTION("Recoil")
    {
        guest.native.swingStates[second.actor] = {2, true, false, true};
    }
    SECTION("Missing reply and a frozen attack")
    {
        now += 1000;
    }
    // Leave the request in transit. No HitFrame or retirement callback can help here.
    guest.game.UpdateAt(now);
    guest.game.BetweenFrames();
    CHECK(guest.game.Kills().Settled());
    Frame(7);
    CHECK(guest.native.calls.empty());
    CHECK_FALSE(home.Input()->Protected(guard));
    CHECK(host.SavingRecords());
}

TEST_CASE_METHOD(PairGames, "A guard finishes a guest on all three games without awarding the host a kill",
                 "[combat][kill-move][req:party/who-the-player-is:R5]")
{
    const auto active = Begin(home, Swing(guard, second));
    for (auto* side : {&home, &guest, &observer})
    {
        REQUIRE(side->native.calls.size() == 1);
        const auto& actors = side->native.calls.front().actors;
        CHECK(actors.attacker.body == guard);
        CHECK(actors.victim.body == second);
    }
    CHECK_FALSE(Dead(second));
    const auto task = home.Queue(active);
    REQUIRE(task.allowed);
    home.Execute(task);
    home.Input()->Ended(active);
    OtherClipsEnd(home, active.pair);
    Frame(10);
    CHECK(Dead(second));
    CHECK_FALSE(Dead(first));
    for (auto* side : {&home, &guest, &observer})
    {
        CHECK(side->native.At(second).dead);
        CHECK(side->native.awards.empty());
    }
}

TEST_CASE_METHOD(PairGames, "An NPC that breaks off a granted swing cannot hold a host save open",
                 "[kill-move][save][req:features/kill-moves:R2]")
{
    REQUIRE(home.native.Pick(*home.Input(), Swing(guard, third)));
    Frame();
    REQUIRE_FALSE(home.game.Kills().Settled());
    home.native.swingStates[guard.actor] = {};
    Frame(6);
    CHECK(home.native.calls.empty());
    CHECK(home.game.Kills().Settled());
    CHECK_FALSE(home.Input()->Protected(third));
    CHECK(host.SavingRecords());
}

TEST_CASE_METHOD(PairGames, "Crossed player finishers grant one clip and only its starter can deliver a blow",
                 "[kill-move][friendly-fire][req:features/kill-moves:R1][req:features/kill-moves:R3]")
{
    const bool hostFirst = GENERATE(false, true);
    const bool together = GENERATE(false, true);
    auto& early = hostFirst ? home : guest;
    auto& late = hostFirst ? guest : home;
    REQUIRE(early.Pick(Swing(early.body, late.body)));
    if (!together)
        Frame(5);
    REQUIRE(late.Pick(Swing(late.body, early.body)));
    Frame(8);

    REQUIRE(home.native.calls.size() == 1);
    const auto lead = home.native.calls.front().actors.attacker.body;
    if (!together)
        CHECK(lead == early.body);
    auto& winner = lead == first ? home : guest;
    auto& loser = lead == first ? guest : home;
    const auto pair = winner.Active();
    for (auto* side : {&home, &guest, &observer})
    {
        REQUIRE(side->native.calls.size() == 1);
        const auto& call = side->native.calls.front();
        CHECK(call.pair == pair.pair);
        CHECK(call.actors.attacker.body == winner.body);
        CHECK(call.actors.victim.body == loser.body);
        CHECK(call.source == (side == &winner ? PairSource::Granted : PairSource::Replay));
        REQUIRE(side->native.At(winner.body).instance);
        CHECK(side->native.At(winner.body).instance == side->native.At(loser.body).instance);
        CHECK(side->native.At(loser.body).clipDeath == (side == &winner));
    }
    // No losing clip ever starts, so no pairedStop from it is needed.
    REQUIRE(loser.native.At(loser.body).controls == 0);
    CHECK_FALSE(loser.Queue(loser.Active()).allowed);
    CHECK_FALSE(Dead(loser.body));
    const auto job = winner.Queue(pair);
    REQUIRE(job.allowed);
    winner.Execute(job);
    CHECK(winner.native.At(loser.body).dead);
    CHECK_FALSE(loser.native.At(loser.body).dead);
    winner.Input()->Ended(pair);
    OtherClipsEnd(winner, pair.pair);
    Frame(10);
    CHECK(Dead(loser.body));
    CHECK_FALSE(Dead(winner.body));
    CHECK(loser.native.At(loser.body).dead);
    CHECK(loser.combat.bars.empty());
    CHECK(loser.native.At(loser.body).controls == 31);
    CHECK(winner.native.awards.empty());
    CHECK_FALSE(loser.native.At(winner.body).instance);
    CHECK_FALSE(loser.native.At(winner.body).killFlag);
    CHECK_FALSE(loser.Input()->OwnsGraph(loser.native.At(winner.body).key));
    const auto key = winner.playback.local.at(winner.body.actor);
    auto walk = Loop(key.graph, now);
    walk.next.stream.body = winner.body;
    walk.state = "WalkForward";
    winner.playback.Emit(key, walk);
    winner.game.Movement().Change({MotionChange::Start, {winner.body, {}, now, {hall, 777}}});
    Frame(10);
    REQUIRE(loser.playback.graphs.contains(winner.body.actor));
    CHECK(loser.playback.graphs.at(winner.body.actor) == walk);
    CHECK(loser.playback.positions.at(winner.body.actor).x == 777);
    for (const auto& key : loser.playback.falls)
        CHECK(key.body != winner.body);
}

TEST_CASE_METHOD(PairGames, "The attacker's hit during a pair stays dropped and the yielded player can swing again",
                 "[kill-move][friendly-fire][pair-hold][req:features/kill-moves:R1][req:party/between-players:R1]")
{
    const auto active = Begin(home, Swing(first, second));
    REQUIRE(guest.Pick(Swing(second, first)));
    REQUIRE(home.Input()->Protected(second));
    home.combat.input->Landed({first, second, 60});
    Frame(6);
    CHECK(guest.combat.hits.empty());
    CHECK_FALSE(Dead(second));
    home.Input()->Ended(active);
    Frame(10);
    CHECK_FALSE(home.Input()->Protected(second));
    CHECK(guest.combat.hits.empty());
    CHECK_FALSE(Dead(second));
    guest.combat.input->Landed({second, first, 10});
    Frame(10);
    CHECK(home.combat.hits == std::vector{Strike{second, first, 10, 0, 1}});
    CHECK(home.combat.health.at(first.actor) == 170);
}

TEST_CASE_METHOD(PairGames, "A player pair ignores the victim's late motion and wall contact until the clip kill",
                 "[kill-move][friendly-fire][req:features/kill-moves:E4][req:features/kill-moves:E9]")
{
    guest.game.Movement().Change({MotionChange::Start, {second, {}, now, {hall, 225}}});
    Frame(6);
    REQUIRE(host.Movement().Current(second.actor));
    REQUIRE(guest.game.Movement().Current(second.actor));
    auto late = guest.game.Movement().Current(second.actor)->latest;
    const auto active = Begin(home, Swing(first, second));
    const auto replay = guest.Active();
    const auto mark = home.native.At(second).place;
    REQUIRE(guest.Input()->Suppress({replay.instance, replay.instance.actors.victim, false, true}));
    late.tick = now;
    late.place.x = 600;
    guest.game.Movement().Change({MotionChange::Rest, late});
    Frame(6);
    CHECK_FALSE(Dead(second));
    CHECK(home.native.At(second).place == mark);
    CHECK(home.native.At(first).instance == active.instance);
    CHECK(home.native.At(second).instance == active.instance);
    CHECK(guest.native.At(first).instance == replay.instance);
    CHECK(guest.native.At(second).instance == replay.instance);
    REQUIRE(home.native.At(second).clipDeath);
    const auto job = home.Queue(active);
    REQUIRE(job.allowed);
    home.Execute(job);
    CHECK(home.native.At(second).dead);
    home.Input()->Ended(active);
    OtherClipsEnd(home, active.pair);
    Frame(10);
    CHECK(Dead(second));
    CHECK(guest.native.At(second).dead);
    CHECK(home.native.At(second).dead);
}

TEST_CASE_METHOD(PairGames, "A blocked mark stops a player's own start but cannot veto the approved victim half",
                 "[kill-move][friendly-fire][req:features/kill-moves:E8]")
{
    const bool blockedHere = GENERATE(false, true);
    home.native.blocked = blockedHere;
    guest.native.blocked = true;
    REQUIRE(home.Pick(Swing(first, second)));
    Frame(8);
    CHECK(home.native.At(first).killFlag == !blockedHere);
    CHECK(guest.native.At(second).killFlag == !blockedHere);
    CHECK(guest.native.restrictions == (blockedHere ? 0 : 1));
    if (blockedHere)
    {
        CHECK(guest.native.calls.empty());
        CHECK_FALSE(home.Input()->Protected(second));
    }
    else
    {
        CHECK(guest.native.At(second).place == home.native.At(second).place);
        home.Input()->Ended(home.Active());
        Frame(8);
        CHECK_FALSE(guest.native.At(second).killFlag);
    }
}

TEST_CASE_METHOD(PairGames, "A victim plays both halves on time despite a stalled graph and a late victim event",
                 "[kill-move][friendly-fire][replay][animation][replay-start][pair-stream]"
                 "[req:features/kill-moves:E4]")
{
    const auto key = home.playback.local.at(first.actor);
    auto before = Loop(key.graph, now);
    before.next.stream.body = key.body;
    guest.playback.deferGraph = true;
    home.playback.Emit(key, before);
    Frame(7);
    REQUIRE_FALSE(guest.playback.scheduled.expired());
    uint64_t started{}, shown{};
    home.native.nested = [&] { started = home.native.tick; };
    guest.native.nested = [&] { shown = guest.native.tick; };
    const auto active = Begin(home, Swing(first, second));
    REQUIRE(started);
    REQUIRE(shown >= started);
    CHECK(shown - started < 100);
    REQUIRE(guest.playback.scheduled.expired());
    const auto replay = guest.Active();
    CHECK(guest.native.At(first).instance == replay.instance);
    CHECK(guest.native.At(second).instance == replay.instance);
    CHECK(guest.Input()->OwnsGraph(replay.instance.actors.attacker));
    CHECK(guest.Input()->OwnsGraph(replay.instance.actors.victim));
    guest.playback.deferGraph = false;
    const auto player = guest.playback.local.at(second.actor);
    auto half = Loop(player.graph, now);
    half.next.stream.body = second;
    half.state = "VictimStart";
    guest.playback.Emit(player, half);
    Frame(6);
    CHECK(home.playback.restores.empty());
    CHECK(home.native.At(first).instance == active.instance);
    CHECK(home.native.At(second).instance == active.instance);
    CHECK(home.native.calls.size() == 1);
    CHECK(guest.native.calls.size() == 1);
}

TEST_CASE_METHOD(PairGames, "A pending clip kill leaves the fallen player copy free after the visible pair ends",
                 "[kill-move][friendly-fire][copy-ragdoll][req:features/kill-moves:E6][req:features/kill-moves:R3]")
{
    const auto active = Begin(home, Swing(first, second));
    home.Input()->Ended(active);
    OtherClipsEnd(home, active.pair);
    Frame();
    REQUIRE_FALSE(home.native.At(second).instance);
    REQUIRE_FALSE(home.Input()->OwnsGraph(active.instance.actors.victim));
    const auto job = home.Queue(active, Origin::EndKill);
    REQUIRE(job.allowed);
    auto& body = home.playback.positions.at(second.actor);
    body.lying = true;
    for (int i = 0; i < 17; ++i)
    {
        // Havok keeps integrating while the kill task is outstanding.
        body.x += 3;
        const auto x = body.x;
        Frame();
        CHECK(body.x == x);
        CHECK_FALSE(home.playback.targets.contains(second.actor));
    }
    CHECK(home.native.At(second).clipDeath);
    CHECK_FALSE(Dead(second));
    const auto place = body;
    home.Execute(job);
    Frame(8);
    CHECK(Dead(second));
    CHECK(guest.native.At(second).dead);
    CHECK(home.playback.positions.at(second.actor) == place);
    CHECK(home.playback.falls.empty());
    CHECK_FALSE(home.native.At(second).clipDeath);
}

TEST_CASE_METHOD(PairGames, "A closed guest input cannot turn a native selection into a pair",
                 "[kill-move][travel][session-exit][req:features/kill-moves:R2]")
{
    GameInput callbacks;
    const auto input = guest.Input();
    const SelectedSwing pick{Swing(), {guest.native.At(second).key, guest.native.At(guard).key}, true};
    // The game view may still be accepting when travel or exit closes the native input.
    REQUIRE(input->Read()->accepting);
    CHECK_FALSE(callbacks.CanAct());
    REQUIRE(input->Select(pick, PairSource::Selection, callbacks.CanAct()));
    CHECK(guest.game.Kills().Settled());
    Frame(6);
    CHECK_FALSE(home.Input()->Protected(guard));
    CHECK(guest.native.calls.empty());
    callbacks.playing = true;
    REQUIRE(callbacks.CanAct());
    REQUIRE(guest.Pick(Swing(second, guard, 2)));
    Frame(6);
    CHECK(guest.native.calls.size() == 1);
}

TEST_CASE_METHOD(PairGames, "A player's granted kill move plays the kill cam on that player's game alone",
                 "[combat][kill-move][req:features/kill-moves:R2]")
{
    // kill-moves-every 20261219-182152: no granted kill move ever reached the kill cam (41233, VATS mode 4).
    const bool host = GENERATE(false, true);
    auto& starter = host ? home : guest;
    const auto active = Begin(starter, Swing(host ? first : second));
    REQUIRE(starter.native.calls.size() == 1);
    REQUIRE(starter.native.killCams.size() == 1);
    CHECK(starter.native.killCams.front().actors.attacker.body == (host ? first : second));
    CHECK(starter.native.killCams.front().actors.victim.body == guard);
    for (const auto* side : {&home, &guest, &observer})
        if (side != &starter)
        {
            CHECK(side->native.calls.size() == 1);
            CHECK(side->native.killCams.empty());
        }
    starter.Input()->Ended(active);
    Frame(10);
    CHECK(starter.native.killCams.size() == 1);
}

TEST_CASE_METHOD(PairGames, "An NPC's kill move on a player plays no kill cam", "[combat][kill-move][req:features/kill-moves:R2]")
{
    static_cast<void>(Begin(home, Swing(guard, second)));
    for (const auto* side : {&home, &guest, &observer})
    {
        REQUIRE(side->native.calls.size() == 1);
        CHECK(side->native.killCams.empty());
    }
}
