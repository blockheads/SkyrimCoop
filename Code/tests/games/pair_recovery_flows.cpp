#include <fake/PairGames.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(PairGames, "The clip can still queue its kill after both visible halves have exited",
                 "[combat][kill-move][pair-hold][req:features/kill-moves:E6]")
{
    const auto active = Begin(guest, Swing());
    const auto kills = guest.Input();
    kills->Ended(active);
    OtherClipsEnd(guest, active.pair);
    Frame();
    REQUIRE_FALSE(guest.native.At(guard).instance);
    CHECK_FALSE(kills->OwnsGraph(active.instance.actors.attacker));
    CHECK_FALSE(kills->OwnsGraph(active.instance.actors.victim));
    CHECK(guest.native.At(guard).clipDeath);
    const auto queued = guest.Queue(active, Origin::EndKill);
    REQUIRE(queued.allowed);
    Frame(5);
    CHECK_FALSE(guest.game.Kills().Settled());
    CHECK(kills->Permitted(queued.task));
    REQUIRE(guest.native.At(guard).clipDeath);
    REQUIRE(home.Input()->Protected(guard));
    SECTION("The queued task executes")
    {
        guest.Execute(queued);
        Frame(6);
        CHECK(Dead(guard));
        CHECK(guest.native.awards.size() == 1);
    }
    SECTION("The queued task is cancelled")
    {
        kills->Cancelled({world, queued.task.task});
        Frame(6);
        CHECK_FALSE(Dead(guard));
        CHECK(guest.native.awards.empty());
    }
    CHECK_FALSE(home.Input()->Protected(guard));
    CHECK_FALSE(guest.native.At(guard).clipDeath);
    CHECK_FALSE(kills->Permitted(queued.task));
    CHECK_FALSE(guest.Queue(active).allowed);
    CHECK(guest.game.Kills().Settled());
}

TEST_CASE_METHOD(PairGames, "Ordinary motion cannot displace a playing pair, and resumes on release",
                 "[kill-move][copy-step][replay][req:features/kill-moves:E4]")
{
    host.Movement().Change({MotionChange::Start, {guard, {}, 850, {hall, 42}}});
    Frame(4);
    REQUIRE(observer.playback.positions.at(guard.actor).x == 42);
    const auto active = Begin(guest, Swing());
    REQUIRE(observer.native.At(guard).instance);
    const auto mark = guest.native.At(guard).place;
    REQUIRE(observer.playback.positions.at(guard.actor) == mark);
    auto sample = host.Movement().Current(guard.actor)->latest;
    sample.place.x = 60;
    sample.tick = 930;
    host.Movement().Change({MotionChange::Rest, sample});
    Frame(5);
    CHECK(observer.playback.positions.at(guard.actor) == mark);
    guest.Input()->Ended(active);
    Frame(6);
    CHECK_FALSE(observer.native.At(guard).instance);
    CHECK(observer.playback.positions.at(guard.actor).x == 60);
}

TEST_CASE_METHOD(PairGames, "An NPC starter keeps its original credit without awarding the host player",
                 "[kill-move][combat][pair-hold][req:party/each-players-own:R5]")
{
    const auto active = Begin(home, Swing(guard, bay));
    const auto job = home.Queue(active);
    CHECK(job.credit == guard);
    home.Execute(job);
    home.Input()->Ended(active);
    Frame(8);
    CHECK(Dead(bay));
    CHECK(host.Movement().Current(bay.actor)->writer == ana);
    CHECK(home.native.awards.empty());
    CHECK(observer.native.awards.empty());
    CHECK(guest.native.awards.empty());
}

TEST_CASE_METHOD(PairGames, "A failed victim replay still receives the confirmed death and fall exactly once",
                 "[kill-move][replay][friendly-fire][req:features/kill-moves:R3]")
{
    observer.native.blocked = true;
    observer.native.otherSweep = true;
    const auto active = Begin(guest, Swing(second, third));
    REQUIRE(observer.native.calls.size() == 1);
    REQUIRE_FALSE(observer.native.At(third).instance);
    REQUIRE(observer.native.restrictions == 0);
    const auto done = guest.Execute(guest.Queue(active));
    Frame(4);
    REQUIRE(Dead(third));
    REQUIRE(observer.native.deaths.size() == 1);
    CHECK(observer.native.At(third).place == done.place);
    CHECK(observer.playback.player == done.place);
    CHECK(observer.native.At(third).controls == 31);
    CHECK(observer.native.At(third).camera == 2);
    guest.Input()->Ended(active);
    Frame(6);
    CHECK(observer.native.deaths.size() == 1);
    CHECK(guest.native.awards.empty());
    CHECK_FALSE(observer.Input()->Protected(third));
}

TEST_CASE_METHOD(PairGames, "Recovery leaves a new animation started during the first restore in control",
                 "[kill-move][pair-hold][req:features/kill-moves:R1]")
{
    const auto active = Begin(guest, Swing());
    auto replacement = active.instance;
    replacement.id = InstanceId{0x222};
    guest.native.restored = [&](ActorLife aActor) {
        if (aActor == second)
        {
            auto& other = guest.native.At(guard);
            other.instance = replacement;
            other.camera = 91;
            other.controls = 3;
        }
    };
    guest.Input()->Ended(active);
    Frame(4);
    const auto& other = guest.native.At(guard);
    REQUIRE(other.instance == replacement);
    CHECK(other.camera == 91);
    CHECK(other.controls == 3);
}

TEST_CASE("An old world's worker callbacks stay detached through further frames and game destruction",
          "[kill-move][lifetime][load][req:features/session:R3]")
{
    std::shared_ptr<PairCallbacks> input;
    QueuedKill job;
    {
        PairGames games;
        auto& guest = games.guest;
        const auto active = games.Begin(guest, Swing());
        input = guest.Input();
        const auto held = input->Read();
        REQUIRE(held);
        job = guest.Queue(active).task;
        REQUIRE(input->Permitted(job));
        input->Ended(active);
        input->Detach();
        games.Frame(3);
        CHECK_FALSE(input->Read());
        CHECK_FALSE(input->Permitted(job));
        CHECK_FALSE(guest.native.Pick(*input, Swing()));
        CHECK(guest.native.stopped.empty());
        CHECK_FALSE(games.Dead(guard));
        CHECK_FALSE(held->claims.empty());
    }
    input->Delivered({world, job.task, guard, true, false, {hall}, 1000});
    input->Cancelled({world, job.task});
    CHECK_FALSE(input->Queued(job).allowed);
    CHECK_FALSE(input->Protected(guard));
}

TEST_CASE_METHOD(PairGames, "A replay cannot authorize the starter's queued operation",
                 "[kill-move][replay][req:features/kill-moves:E6]")
{
    const auto active = Begin(guest, Swing());
    const auto copy = observer.Active();
    CHECK_FALSE(observer.Queue(copy).allowed);
    CHECK_FALSE(home.Queue(home.Active()).allowed);
    CHECK_FALSE(guest.Queue(active, Origin::Script).allowed);
    const auto job = guest.Queue(active);
    REQUIRE(job.allowed);
    guest.Input()->Cancelled({world, job.task.task});
    guest.Input()->Ended(active);
    Frame(2);
    CHECK_FALSE(guest.Input()->Permitted(job.task));
    CHECK_FALSE(guest.game.Kills().Settled());
    CHECK(guest.Input()->Protected(guard));
    Frame(5);
    CHECK(guest.game.Kills().Settled());
    CHECK_FALSE(guest.Input()->Protected(guard));
    CHECK_FALSE(Dead(guard));
}

TEST_CASE("Same-world shutdown blocks reentrant damage and closes clip permission before restoration",
          "[kill-move][lifetime][req:features/kill-moves:R1]")
{
    std::shared_ptr<PairCallbacks> input;
    bool restored{};
    bool protectedDuringRestore{};
    bool allowedDuringRestore{};
    {
        PairGames games;
        auto& guest = games.guest;
        const auto active = games.Begin(guest, Swing());
        input = guest.Input();
        const QueuedKill job{TaskId{7}, active.pair, active.instance, second, guard, Origin::EndKill};
        guest.native.restored = [&, job](ActorLife aActor) {
            if (aActor == second)
            {
                restored = true;
                protectedDuringRestore = input->Protected(guard);
                allowedDuringRestore = input->Queued(job).allowed;
            }
        };
    }
    CHECK(restored);
    CHECK(protectedDuringRestore);
    CHECK_FALSE(allowedDuringRestore);
    CHECK_FALSE(input->Read());
}

TEST_CASE_METHOD(PairGames, "Confirmed playback retries a refusal but only observes a submitted death",
                 "[kill-move][lifetime][req:features/kill-moves:E7]")
{
    const auto active = Begin(guest, Swing());
    home.native.refuseDeath = true;
    guest.Execute(guest.Queue(active));
    guest.Input()->Ended(active);
    OtherClipsEnd(guest, active.pair);
    Frame(8);
    REQUIRE(Dead(guard));
    REQUIRE(home.native.deaths.empty());
    CHECK_FALSE(home.game.Kills().Settled());
    home.native.refuseDeath = false;
    home.native.holdDeath = true;
    Frame(5);
    REQUIRE(home.native.deaths.size() == 1);
    CHECK_FALSE(home.game.Kills().Settled());
    CHECK_FALSE(home.native.At(guard).dead);
    home.native.At(guard).dead = true;
    Frame(2);
    CHECK(home.game.Kills().Settled());
    CHECK(home.native.deaths.size() == 1);
    CHECK(guest.native.awards.size() == 1);
}

TEST_CASE_METHOD(PairGames, "Save capture waits for the host claim, late task and role release",
                 "[kill-move][save][req:features/session:R3]")
{
    REQUIRE(host.SavingRecords());
    REQUIRE(guest.Pick(Swing()));
    Frame(2);
    REQUIRE(home.Input()->Protected(guard));
    REQUIRE(home.native.calls.empty());
    CHECK_FALSE(host.SavePoint());
    CHECK_FALSE(host.SavingRecords());
    REQUIRE(host.Enter(dan, {CharacterId{883}, fourth}));
    const auto active = guest.Active();
    const auto job = guest.Queue(active);
    guest.Input()->Ended(active);
    Frame(6);
    CHECK(home.files.saves == 0);
    CHECK_FALSE(host.SavingRecords());
    guest.Input()->Cancelled({world, job.task.task});
    Frame(6);
    CHECK(home.files.saves == 1);
    CHECK(host.SavingRecords());
}

TEST_CASE_METHOD(PairGames, "A frozen host NPC rejects a guest selection before native entry",
                 "[kill-move][authority][req:features/kill-moves:R2]")
{
    home.native.eligibility.at(guard.actor).processMe = false;
    REQUIRE(guest.native.Pick(*guest.Input(), Swing()));
    guest.RecordPlainSwing(now);
    Frame(8);
    for (auto* watcher : {&home, &observer})
    {
        REQUIRE(watcher->playback.events.size() == 1);
        CHECK(watcher->playback.events.front().first == 71);
    }
    CHECK(guest.native.swings.size() == 1);
    for (auto* game : {&home, &guest, &observer})
    {
        CHECK(game->native.calls.empty());
        CHECK_FALSE(game->Input()->Protected(guard));
    }
    CHECK(guest.game.Kills().Settled());

    // Controls kept the ordinary swing. Its hit and kill use normal combat attribution.
    guest.combat.input->Landed({second, guard, 200});
    Frame(6);
    REQUIRE(home.combat.hits.size() == 1);
    const auto& hit = home.combat.hits.front();
    REQUIRE(hit.attacker == second);
    REQUIRE(hit.victim == guard);
    REQUIRE(home.combat.health.at(guard.actor) <= 0);
    home.combat.input->Killed({hit.attacker, hit.victim});
    auto dead = Dressed(guard);
    dead.state.dead = true;
    dead.state.health.current = 0;
    host.Actors().Report(dead);
    Frame(8);
    CHECK(Dead(guard));
    CHECK(guest.combat.awards == std::vector{guard});
    CHECK(guest.native.awards.empty());
}

TEST_CASE_METHOD(PairGames, "The confirmed local statistics update retries only an unavailable native target",
                 "[kill-move][req:party/each-players-own:R5]")
{
    const auto active = Begin(guest, Swing());
    guest.native.refuseAward = true;
    guest.Execute(guest.Queue(active));
    guest.Input()->Ended(active);
    OtherClipsEnd(guest, active.pair);
    Frame(8);
    REQUIRE(Dead(guard));
    CHECK(guest.native.awards.empty());
    CHECK_FALSE(guest.game.Kills().Settled());
    guest.native.refuseAward = false;
    Frame(4);
    CHECK(guest.native.awards.size() == 1);
    CHECK(guest.game.Kills().Settled());
    CHECK(home.native.deaths.size() == 1);
    CHECK(home.native.awards.empty());
}

TEST_CASE_METHOD(PairGames, "A disconnect withdraws the published pair before releasing the actors",
                 "[kill-move][session-exit][req:features/session:R3]")
{
    const auto active = Begin(guest, Swing());
    const auto input = guest.native.input;
    REQUIRE(input);
    const auto queued = guest.Queue(active);
    REQUIRE(input->Permitted(queued.task));
    REQUIRE(guest.game.ReleaseWorld());
    CHECK_FALSE(input->Read());
    CHECK_FALSE(guest.native.input);
    CHECK_FALSE(input->Permitted(queued.task));
    CHECK_FALSE(guest.native.At(second).instance);
    CHECK_FALSE(guest.native.At(guard).clipDeath);
}

TEST_CASE_METHOD(PairGames, "A queued task cannot block the surviving actor after the host stops sharing",
                 "[kill-move][session-exit][req:features/session:R3][req:features/kill-moves:E7]")
{
    const auto active = Begin(home, Swing(first, guard));
    const auto input = home.Input();
    const auto job = home.Queue(active);
    REQUIRE(job.allowed);
    REQUIRE(home.native.queued.contains(guard.actor));

    SECTION("Leaving in the same world releases the pending bit without executing the task")
    {
        REQUIRE(home.game.ReleaseWorld());
        CHECK_FALSE(home.native.queued.contains(guard.actor));
        CHECK_FALSE(home.native.At(guard).dead);
    }
    SECTION("Rebuilding the model keeps the same process and its pending bit")
    {
        auto& key = home.native.At(guard).key;
        ++key.registration;
        ++key.model;
        ++key.graph;
        REQUIRE(home.game.ReleaseWorld());
        CHECK_FALSE(home.native.queued.contains(guard.actor));
    }
    SECTION("A replacement process owns its own queued bit")
    {
        ++home.native.processes[guard.actor];
        REQUIRE(home.game.ReleaseWorld());
        CHECK(home.native.queued.contains(guard.actor));
    }
    SECTION("A stale graph can release its process flag without playing the old task")
    {
        ++home.native.At(guard).key.graph;
        home.Execute(job);
        CHECK_FALSE(home.native.queued.contains(guard.actor));
        CHECK_FALSE(home.native.At(guard).dead);
        REQUIRE(home.game.ReleaseWorld());
    }
    SECTION("A load can reuse the exact handle and registration")
    {
        home.game.AbandonWorld();
        REQUIRE(home.game.ReleaseWorld());
        CHECK(home.native.queued.contains(guard.actor));
    }
    CHECK_FALSE(input->Permitted(job.task));
}

TEST_CASE_METHOD(PairGames, "A held guard survives ordinary blows until the clip ends or its starter leaves",
                 "[combat][kill-move][pair-hold][req:features/kill-moves:R1][req:features/kill-moves:E4]")
{
    const auto active = Begin(guest, Swing());
    // No animation end callback while the graph is stopped, even past the clip's duration.
    now += 8000;
    Frame();
    for (auto* game : {&home, &guest, &observer})
    {
        REQUIRE(game->Input()->Protected(guard));
        REQUIRE(game->native.At(guard).instance);
    }
    // Even hits already in transit when protection went up are spent.
    guest.combat.input->Landed({second, guard, 25});
    observer.combat.input->Landed({third, guard, 10});
    Frame(5);
    CHECK(home.combat.hits.empty());
    SECTION("The graph steps to the end without a killing task")
    {
        guest.Input()->Ended(active);
    }
    SECTION("The starter leaves mid-clip")
    {
        host.Leave(ben);
    }
    Frame(8);
    REQUIRE_FALSE(Dead(guard));
    for (auto* game : {&home, &observer})
    {
        CHECK_FALSE(game->Input()->Protected(guard));
        CHECK_FALSE(game->native.At(guard).instance);
        CHECK_FALSE(game->native.At(guard).killFlag);
        CHECK(game->native.deaths.empty());
    }
    observer.combat.input->Landed({third, guard, 200});
    Frame(6);
    REQUIRE(home.combat.hits.size() == 1);
    CHECK(home.combat.hits.front().attacker == third);
    REQUIRE(home.combat.health.at(guard.actor) <= 0);
    auto dead = Dressed(guard);
    dead.state.dead = true;
    dead.state.health.current = 0;
    host.Actors().Report(dead);
    Frame(6);
    CHECK(Dead(guard));
    CHECK(observer.native.awards.empty());
}
