#include <algorithm>
#include <cmath>
#include <cstddef>
#include <fake/PlaybackGames.h>
#include <vector>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(PlaybackGames, "A dressed model waits for its own landing while its neighbour stays visible",
                 "[copies][spawn-loading][req:general/arriving-later:R6][req:general/close-enough:R5]")
{
    REQUIRE(awayActors.actors.contains(guard.actor));
    CHECK_FALSE(awayActors.visible.contains(guard.actor));
    Start();
    REQUIRE(awayActors.visible.contains(guard.actor));
    CHECK(awayActors.visible.at(guard.actor) == awayActors.actors.at(guard.actor).key);

    awayActors.hasProcess = false;
    host.Actors().Report(Dressed(first));
    host.Movement().Change({MotionChange::Start, {first, {}, 920, {hall, 1}}});
    Frames(8);
    REQUIRE(awayActors.actors.contains(first.actor));
    CHECK_FALSE(awayActors.visible.contains(first.actor));
    CHECK(awayActors.visible.contains(guard.actor));
    auto& arriving = awayActors.actors.at(first.actor);
    const auto action = host.Movement().Current(first.actor)->latest.action;
    const Location spot{hall, 888, 42, 6, .8f};
    host.Movement().Change({MotionChange::Teleport, {first, action, 980, spot}});
    arriving.process = true;
    guest.Actors().Changed({arriving.key, arriving.key});
    Frames(10);
    REQUIRE(awayActors.visible.contains(first.actor));
    CHECK(away.positions.at(first.actor) == spot);
    CHECK(arriving.hands == Dressed(first).hands);
    CHECK(arriving.state == Dressed(first).state);
    CHECK(awayActors.visible.size() == 2);

    const auto old = awayActors.Reload(first.actor);
    away.positions[first.actor] = {hall, 885, 42, 6};
    Frame();
    CHECK_FALSE(awayActors.visible.contains(first.actor));
    CHECK(awayActors.visible.contains(guard.actor));
    Frames(10);
    CHECK(awayActors.visible.at(first.actor) == arriving.key);
    CHECK(away.positions.at(first.actor) == spot);
    CHECK(awayActors.visible.at(first.actor) != old);
}

TEST_CASE_METHOD(PlaybackGames, "An incoming graph and position must belong to the new model before it is seen",
                 "[copies][animation][copy-clock][req:general/arriving-later:R6][req:general/close-enough:R6]")
{
    away.deferGraph = true;
    const auto point = Loop();
    Point(point);
    Start();
    Frames(3);
    REQUIRE_FALSE(away.scheduled.expired());
    CHECK_FALSE(awayActors.visible.contains(guard.actor));
    const auto key = awayActors.actors.at(guard.actor).key;
    {
        const auto job = away.scheduled.lock();
        REQUIRE(job);
        static_cast<void>(job->Execute(key, away));
    }
    Frames(2);
    REQUIRE(awayActors.visible.contains(guard.actor));
    CHECK(awayActors.visible.at(guard.actor) == key);
    CHECK(away.graphs.at(guard.actor) == point);
    awayActors.Reload(guard.actor);
    Frames(10);
    CHECK_FALSE(awayActors.visible.contains(guard.actor));
    host.Actors().RetireNpc(guard);
    Frames(5);
    CHECK_FALSE(awayActors.actors.contains(guard.actor));
    CHECK_FALSE(awayActors.visible.contains(guard.actor));
}

TEST_CASE_METHOD(PlaybackGames, "Ending an unavailable graph releases only the waiting model",
                 "[copies][spawn-loading][req:general/arriving-later:R6]")
{
    away.deferGraph = true;
    Point(Loop());
    Start();
    REQUIRE_FALSE(away.scheduled.expired());
    REQUIRE_FALSE(awayActors.visible.contains(guard.actor));
    home.local.erase(guard.actor);
    Frames(4);
    CHECK(away.scheduled.expired());
    CHECK(awayActors.visible.at(guard.actor) == awayActors.actors.at(guard.actor).key);
    CHECK(away.restores.empty());
}

TEST_CASE_METHOD(PlaybackGames, "An already dead placed NPC in the loaded cell has no living movement grant",
                 "[copies][spawn-loading][req:general/arriving-later:R6]")
{
    const ActorLife body{SubjectId{0x10123}, LifeId{1}};
    auto corpse = Dressed(body);
    corpse.state.dead = true;
    corpse.state.sneaking = false;
    corpse.state.drawn = false;
    corpse.hands = {};
    host.Actors().Report(corpse);
    Frames(10);
    REQUIRE(awayActors.created.at(body.actor) == CopyKind::Placed);
    CHECK_FALSE(guest.Movement().Current(body.actor));
    CHECK(awayActors.actors.at(body.actor).state.dead);
    CHECK(awayActors.visible.contains(body.actor));
    CHECK_FALSE(awayActors.visible.contains(guard.actor));
}

TEST_CASE_METHOD(PlaybackGames, "A model catches up work received during its first pose job before showing",
                 "[copies][spawn-loading][req:general/arriving-later:R6][req:general/close-enough:R6]")
{
    away.deferGraph = true;
    const auto point = Loop();
    Point(point);
    Start();
    const auto& key = awayActors.actors.at(guard.actor).key;
    const auto installing = away.scheduled.lock();
    REQUIRE(installing);
    home.Emit(source, {point.next, {StepAt(921), StepAt(933)}});
    Frames(2);
    REQUIRE(installing->Execute(key, away) == GraphResult::Applied);
    Frame();
    CHECK_FALSE(awayActors.visible.contains(guard.actor));
    const auto catchingUp = away.scheduled.lock();
    REQUIRE(catchingUp);
    REQUIRE(catchingUp != installing);
    REQUIRE(catchingUp->Execute(key, away) == GraphResult::Applied);
    Frame();
    CHECK(away.steps.size() == 2);
    CHECK(awayActors.visible.at(guard.actor) == key);
}

TEST_CASE_METHOD(PlaybackGames, "A long frame after a load does not use up the second a copy has to get ready",
                 "[copies][spawn-loading][arrival-pose][req:general/arriving-later:R6]")
{
    away.deferGraph = true;
    Point(Loop());
    Start();
    REQUIRE_FALSE(awayActors.visible.contains(guard.actor));
    // Skyrim's own work after a load can fill one frame of over a second (dialogue-mouse-picks-fine, 060231).
    now += 1133;
    Frame();
    CHECK_FALSE(awayActors.visible.contains(guard.actor));
    const bool stuck = GENERATE(false, true);
    if (!stuck)
    {
        const auto job = away.scheduled.lock();
        REQUIRE(job);
        REQUIRE(job->Execute(awayActors.actors.at(guard.actor).key, away) == GraphResult::Applied);
        Frame();
        CHECK(awayActors.visible.contains(guard.actor));
        CHECK(guest.Actors().Waiting().timeouts == 0);
        return;
    }
    // A copy that never gets its pose is still shown after a second of play. A new model has its own second.
    PlayFor(800);
    awayActors.Reload(guard.actor);
    PlayFor(900);
    CHECK_FALSE(awayActors.visible.contains(guard.actor));
    PlayFor(200);
    CHECK(awayActors.visible.contains(guard.actor));
    CHECK(guest.Actors().Waiting().timeouts == 1);
}

TEST_CASE_METHOD(PlaybackGames, "A copy of a sneaking NPC keeps its stance and shows on time",
                 "[copies][spawn-loading][req:general/arriving-later:R6]")
{
    // FE00B880 kneels, which Skyrim counts as sneaking (dialogue-mouse-picks-fine).
    auto report = Dressed(guard);
    report.state.sneaking = true;
    host.Actors().Report(report);
    Frames(3);
    Start();
    REQUIRE(awayActors.visible.contains(guard.actor));
    CHECK(guest.Actors().Waiting().timeouts == 0);
    PlayFor(500);
    CHECK(awayActors.actors.at(guard.actor).state.sneaking);
    // It stands up when its owner does.
    report.state.sneaking = false;
    host.Actors().Report(report);
    Frames(5);
    CHECK_FALSE(awayActors.actors.at(guard.actor).state.sneaking);
}

TEST_CASE_METHOD(PlaybackGames, "A late position, outfit or pose cannot leave an attackable copy invisible",
                 "[copies][spawn-loading][req:general/arriving-later:R6]")
{
    const auto stuck = GENERATE("position", "pose", "state", "build");
    const std::string_view reason = stuck;
    if (reason == "pose")
    {
        away.deferGraph = true;
        Point(Loop());
    }
    if (reason != "position")
        Start();
    if (reason == "state" || reason == "build")
    {
        awayActors.refuse = reason == "state" ? BuildStep::State : BuildStep::Hands;
        awayActors.Reload(guard.actor);
        Frames(10);
    }
    const auto& copies = guest.Actors();
    REQUIRE(copies.Waiting().count == 1);
    PlayFor(999);
    CHECK_FALSE(awayActors.visible.contains(guard.actor));
    CHECK(copies.Waiting().oldestMs == 999);
    CHECK(copies.Waiting().timeouts == 0);
    PlayFor(1);
    CHECK(awayActors.visible.contains(guard.actor));
    CHECK(copies.Waiting().count == 0);
    CHECK(copies.Waiting().oldestMs == 0);
    CHECK(copies.Waiting().timeouts == 1);
    REQUIRE(awayActors.warnings.size() == 1);
    CHECK(awayActors.warnings.front() == reason);
    now += 1200;
    Frames(3);
    CHECK(awayActors.warnings.size() == 1);
}

TEST_CASE_METHOD(PlaybackGames, "A player still loading in another place stays hidden until its first report here",
                 "[copies][spawn-loading][req:general/arriving-later:R6]")
{
    // The host's own game still loads: its reports come from a cell the guest has not loaded.
    constexpr SubjectId farm{346};
    const bool stuck = GENERATE(false, true);
    Start();
    REQUIRE(awayActors.visible.contains(guard.actor));
    away.unloaded.insert(farm);
    if (stuck)
        awayActors.refuse = BuildStep::Hands;
    host.Actors().Report(Dressed(first));
    host.Movement().Change({MotionChange::Start, {first, {}, 920, {farm, 1}}});
    Frames(8);
    REQUIRE(awayActors.actors.contains(first.actor));
    const auto& copies = guest.Actors();
    now += 5000;
    Frames(3);
    CHECK_FALSE(awayActors.visible.contains(first.actor));
    CHECK(copies.Waiting().count == 1);
    CHECK(copies.Waiting().timeouts == 0);
    CHECK(awayActors.ownerWaits.empty());

    // Its own game shows it here: the copy appears where its owner stands.
    const auto action = host.Movement().Current(first.actor)->latest.action;
    const Location spot{hall, 888, 42, 6, .8f};
    host.Movement().Change({MotionChange::Teleport, {first, action, 980, spot}});
    Frames(10);
    if (!stuck)
    {
        REQUIRE(awayActors.visible.contains(first.actor));
        CHECK(away.positions.at(first.actor) == spot);
        CHECK(copies.Waiting().timeouts == 0);
        CHECK(awayActors.ownerWaits == std::vector<uint64_t>{5000});
        return;
    }
    // Any other wait counts from that first report here.
    PlayFor(999);
    CHECK_FALSE(awayActors.visible.contains(first.actor));
    PlayFor(1);
    CHECK(awayActors.visible.contains(first.actor));
    CHECK(copies.Waiting().timeouts == 1);
    REQUIRE(awayActors.warnings.size() == 1);
    CHECK(awayActors.warnings.front() == "build");
    CHECK(awayActors.ownerWaits == std::vector<uint64_t>{5000});
}

namespace
{
// Where the copy is in each frame it is drawn, after the engine's own update.
std::vector<Location> Film(PlaybackGames& aGames, SubjectId aCopy, int aFrames)
{
    std::vector<Location> film;
    for (int i = 0; i < aFrames; ++i)
    {
        aGames.Frame();
        if (aGames.awayActors.visible.contains(aCopy))
            film.push_back(aGames.away.positions.at(aCopy));
    }
    return film;
}

// No drawn frame moves farther than a step: the harness's race limit (BodyControl.h StandingTravel).
void CheckNoHop(const std::vector<Location>& aFilm)
{
    for (std::size_t i = 1; i < aFilm.size(); ++i)
    {
        INFO("drawn frame " << i);
        CHECK(std::hypot(aFilm[i].x - aFilm[i - 1].x, aFilm[i].y - aFilm[i - 1].y) <= 32.f);
    }
}
} // namespace

TEST_CASE_METHOD(PlaybackGames, "A player arriving on this player's spot is first drawn where its owner stands",
                 "[copies][spawn-loading][cells][req:general/arriving-later:R6][req:features/movement:R1]")
{
    // npc-copies-exterior: the host arrives from a place the guest has not loaded, on the spot where the guest stands.
    // Entering high process, 37618 fits the copy clear of the guest's player, 84 units off: in the frame of the move,
    // or frames later when its attach is queued.
    constexpr SubjectId farm{346};
    away.highDelay = GENERATE(0, 3);
    Start();
    away.unloaded.insert(farm);
    host.Actors().Report(Dressed(first));
    host.Movement().Change({MotionChange::Start, {first, {}, 920, {farm, 1}}});
    Frames(8);
    REQUIRE(awayActors.actors.contains(first.actor));
    REQUIRE_FALSE(awayActors.visible.contains(first.actor));
    const Location spot{hall, 888, 42, 6, .8f};
    away.player = spot;
    away.fitClear = 84;
    const auto action = host.Movement().Current(first.actor)->latest.action;
    host.Movement().Change({MotionChange::Teleport, {first, action, 980, spot}});
    const auto film = Film(*this, first.actor, 10);
    REQUIRE_FALSE(film.empty());
    CHECK(film.front() == spot);
    CHECK(film.back() == spot);
    CheckNoHop(film);
    CHECK(guest.Actors().Waiting().timeouts == 0);
}

TEST_CASE_METHOD(PlaybackGames, "A landed copy whose cell this game detaches is shown without waiting for a fit",
                 "[copies][spawn-loading][cells][req:general/arriving-later:R6][req:features/movement:R1]")
{
    // npc-copies 20261221-013011 inn round: five NPC copies outside got their models as the guest went inside. Only an
    // attached cell builds a controller (37171), so no fit can come: each was shown only by the one-second deadline.
    constexpr SubjectId yard{347};
    away.player = Location{hall, 888, 42, 6};
    away.fitClear = 84;
    away.highDelay = 200;
    host.Movement().Change({MotionChange::Start, {guard, {}, 900, {yard, 300, 20, 6}}});
    Point(Loop());
    Frames(2);
    REQUIRE(awayActors.actors.contains(guard.actor));
    REQUIRE(away.enteringHigh.contains(guard.actor));
    REQUIRE_FALSE(awayActors.visible.contains(guard.actor));
    away.unloaded.insert(yard);
    PlayFor(300);
    CHECK(awayActors.visible.contains(guard.actor));
    CHECK(guest.Actors().Waiting().timeouts == 0);
}

TEST_CASE_METHOD(PlaybackGames, "A drawn copy fitted off this player stays drawn and returns to its owner's spot",
                 "[copies][cells][req:features/movement:R1]")
{
    // Already on screen: the first-frame wait never hides it again. Its next placement fits nothing (37309).
    constexpr SubjectId yard{347};
    Start();
    host.Actors().Report(Dressed(first));
    host.Movement().Change({MotionChange::Start, {first, {}, 920, {hall, 1}}});
    Frames(8);
    REQUIRE(awayActors.visible.contains(first.actor));
    const Location spot{yard, 300, 20, 6, .8f};
    away.player = spot;
    away.fitClear = 84;
    const auto action = host.Movement().Current(first.actor)->latest.action;
    host.Movement().Change({MotionChange::Teleport, {first, action, 980, spot}});
    const auto film = Film(*this, first.actor, 10);
    CHECK(film.size() == 10);
    CHECK(film.back() == spot);
}

TEST_CASE_METHOD(PlaybackGames, "A late copy tells its age now and when it was last looked at",
                 "[copies][spawn-loading][req:general/arriving-later:R6]")
{
    constexpr SubjectId farm{346};
    away.unloaded.insert(farm);
    host.Movement().Change({MotionChange::Start, {guard, {}, 900, {farm}}});
    Frames(2);
    REQUIRE(guest.Actors().Waiting().count == 1);
    PlayFor(400);
    // No frame runs while this game loads another place. That counts for 100 ms of its second.
    now += 1000;
    Frame();
    CHECK(guest.Actors().Late().empty());
    PlayFor(500);
    CHECK(awayActors.visible.contains(guard.actor));
    REQUIRE(guest.Actors().Late().size() == 1);
    const auto& late = guest.Actors().Late().front();
    CHECK(late.copy == *guest.Actors().Status()->actors.at(guard.actor).binding);
    CHECK(late.kind == CopyKind::Created);
    CHECK(late.reason == "position");
    CHECK(late.hidden);
    CHECK(late.lastAge == 1896);
    CHECK(late.age == 1900);
}

TEST_CASE_METHOD(PlaybackGames, "An NPC reported from an unloaded place keeps the one-second deadline",
                 "[copies][spawn-loading][req:general/arriving-later:R6]")
{
    constexpr SubjectId farm{346};
    away.unloaded.insert(farm);
    host.Movement().Change({MotionChange::Start, {guard, {}, 900, {farm}}});
    Frames(2);
    const auto& copies = guest.Actors();
    REQUIRE(copies.Waiting().count == 1);
    PlayFor(999);
    CHECK_FALSE(awayActors.visible.contains(guard.actor));
    PlayFor(1);
    CHECK(awayActors.visible.contains(guard.actor));
    CHECK(copies.Waiting().timeouts == 1);
    CHECK(awayActors.ownerWaits.empty());
}

TEST_CASE_METHOD(PlaybackGames, "A city arriving several seconds behind asks for the owner's current pose",
                 "[copies][spawn-loading][arrival-pose][req:general/arriving-later:R6]")
{
    away.deferGraph = true;
    const auto point = Loop();
    Point(point);
    Start();
    const auto& key = awayActors.actors.at(guard.actor).key;
    const auto installing = away.scheduled.lock();
    REQUIRE(installing);
    GraphRun backlog{point.next};
    auto current = point;
    for (uint64_t i = 1; i <= 100; ++i)
    {
        current.tick = point.tick + i * 30;
        backlog.inputs.push_back(StepAt(current.tick));
        ++current.next.operation;
        ++current.next.update;
    }
    current.state = "MarketIdle";
    current.clips = {{3, "Pray"}};
    home.captured = current;
    home.Emit(source, backlog);
    now = 1100;
    Frame();
    REQUIRE(installing->Execute(key, away) == GraphResult::Applied);
    Frames(8);
    CHECK_FALSE(awayActors.visible.contains(guard.actor));
    // A duplicate of the pending refreshed point cannot wipe its in-flight clip read.
    REQUIRE(away.jobs.size() == 1);
    const auto clipJob = away.TakeJob();
    home.Emit(source, current);
    Frames(3);
    CHECK(away.jobs.empty());
    clipJob.Complete(7);
    Frames(3);
    const auto replacement = away.scheduled.lock();
    REQUIRE(replacement);
    REQUIRE(replacement->Execute(key, away) == GraphResult::Applied);
    Frame();
    CHECK(away.queued == std::vector<std::string>{"Pray"});
    CHECK(away.restores.back().state == current.state);
    CHECK(awayActors.visible.contains(guard.actor));
}

TEST_CASE_METHOD(PlaybackGames, "An arriving copy waiting for a fresh pose queues only files that pose can use",
                 "[copies][spawn-loading][arrival-pose][req:general/arriving-later:R6]")
{
    // A turn has passed by the time the fresh pose comes. A guard leaning on a wall still leans.
    const bool passing = GENERATE(true, false);
    const bool answered = GENERATE(true, false);
    CAPTURE(passing, answered);
    const uint8_t slot = passing ? 47 : 4;
    auto old = Loop();
    old.clips = {{slot, passing ? "TurnLeft" : "Lean"}};
    GraphRun backlog{old.next};
    auto current = old;
    for (uint64_t i = 1; i <= 100; ++i)
    {
        current.tick = old.tick + i * 30;
        backlog.inputs.push_back(StepAt(current.tick));
        ++current.next.operation;
        ++current.next.update;
    }
    current.state = "MarketIdle";
    current.clips = {{slot, passing ? "TurnRight" : "Lean"}};
    if (answered)
        home.captured = current;
    home.Emit(source, old);
    home.Emit(source, backlog);
    Frames(2);
    Start();
    REQUIRE_FALSE(awayActors.visible.contains(guard.actor));
    // The lasting idle takes its place in the line before any answer.
    if (!answered)
        CHECK(away.queued == (passing ? std::vector<std::string>{} : std::vector<std::string>{"Lean"}));
    const auto play = [&](int aFrames) {
        for (int i = 0; i < aFrames; ++i)
        {
            now += 16;
            away.UpdateFiles();
            Frame();
        }
    };
    play(20);
    if (answered)
    {
        CHECK(away.queued == std::vector<std::string>{passing ? "TurnRight" : "Lean"});
        REQUIRE_FALSE(away.restores.empty());
        CHECK(away.restores.back().state == current.state);
        CHECK(awayActors.visible.contains(guard.actor));
        CHECK(guest.Actors().Waiting().timeouts == 0);
        return;
    }
    // With no answer the copy is still shown after its second, and then plays the pose it has.
    play(60);
    CHECK(awayActors.visible.contains(guard.actor));
    CHECK(away.queued == std::vector<std::string>{passing ? "TurnLeft" : "Lean"});
    REQUIRE_FALSE(away.restores.empty());
    CHECK(away.restores.back().state == old.state);
}

namespace
{
// The host player's reports arrive 340 ms old, which holds this guest's playback 400 ms back.
struct DistantHost : PlaybackGames
{
    const ActorLife citizen{SubjectId{99}, LifeId{1}};
    const ActorKey citizenSource{world, citizen, 299, 1, 2, 3};
    GraphPoint pose;
    bool streaming{};
    bool reading{true};
    uint64_t frames{}, reports{};
    DistantHost()
    {
        Start();
        host.Movement().Change({MotionChange::Start, {first, {}, now, {hall}}});
        Frames(2);
        for (int i = 0; i < 40; ++i)
            Play();
    }
    void Play()
    {
        now += 16;
        if (frames++ % 4 == 0)
        {
            const auto walk = host.Movement().Current(first.actor)->latest.action;
            host.Movement().Report({{first, walk, now - 340, {hall, static_cast<float>(++reports % 10)}}, {}});
        }
        if (streaming)
        {
            home.Emit(citizenSource, GraphRun{pose.next, {StepAt(now)}});
            ++pose.next.operation;
            ++pose.next.update;
        }
        if (reading)
            away.UpdateFiles();
        Frame();
        // One graph job a frame, as Skyrim's workers run them.
        if (const auto job = away.scheduled.lock(); away.deferGraph && job)
            (void)job->Execute(awayActors.actors.at(citizen.actor).key, away);
    }
    void Send(GraphPoint aPose)
    {
        pose = std::move(aPose);
        pose.next.stream.body = citizen;
        home.Emit(citizenSource, pose);
        streaming = true;
    }
    void Arrive(GraphPoint aPose)
    {
        home.local[citizen.actor] = citizenSource;
        host.Actors().Report(Dressed(citizen));
        host.Movement().Change({MotionChange::Start, {citizen, {}, now, {hall, 20}}});
        Send(std::move(aPose));
        for (int i = 0; i < 12 && !awayActors.actors.contains(citizen.actor); ++i)
            Play();
        REQUIRE(awayActors.actors.contains(citizen.actor));
        REQUIRE_FALSE(awayActors.visible.contains(citizen.actor));
    }
    [[nodiscard]] uint64_t Playback() const
    {
        const auto it = away.skeletons.find(citizen.actor);
        return it == away.skeletons.end() ? 0 : it->second.playback;
    }
};
} // namespace

TEST_CASE_METHOD(DistantHost, "An arriving copy reads its pose's files while the pose is not due yet",
                 "[copies][spawn-loading][arrival-pose][req:general/arriving-later:R6]")
{
    auto praying = Loop(1, now);
    praying.clips = {{3, "Pray"}};
    Arrive(praying);
    for (int i = 0; i < 6; ++i)
        Play();
    REQUIRE(Playback() < praying.tick);
    CHECK(away.queued == std::vector<std::string>{"Pray"});
    CHECK(away.restores.empty());
    while (away.restores.empty() && now < praying.tick + 1000)
        Play();
    // The files are there, and the pose still waits for its own time.
    REQUIRE(away.restores.size() == 1);
    CHECK(Playback() >= praying.tick);
    CHECK(Playback() < praying.tick + 40);
    CHECK(away.queued.size() == 1);
    for (int i = 0; i < 60; ++i)
        Play();
    REQUIRE(awayActors.visible.contains(citizen.actor));

    // A visible copy still plays the old action, so its files stay until the new pose is due.
    auto sweeping = Loop(2, now);
    sweeping.clips = {{3, "Sweep"}};
    Send(sweeping);
    for (int i = 0; i < 6; ++i)
        Play();
    REQUIRE(Playback() < sweeping.tick);
    CHECK(away.queued.size() == 1);
    for (int i = 0; i < 60; ++i)
        Play();
    CHECK(away.queued.size() == 2);
    CHECK(away.restores.size() == 2);
}

TEST_CASE_METHOD(DistantHost, "An arriving copy level with playback is shown without waiting a second delay",
                 "[copies][spawn-loading][arrival-pose][req:general/arriving-later:R6]")
{
    away.deferGraph = true;
    Arrive(Loop(1, now));
    while (away.restores.empty() && now < pose.tick + 1000)
        Play();
    REQUIRE(away.restores.size() == 1);
    for (int i = 0; i < 4; ++i)
        Play();
    CHECK(awayActors.visible.contains(citizen.actor));
    CHECK(guest.Actors().Waiting().timeouts == 0);
}

TEST_CASE_METHOD(DistantHost, "An arriving copy behind playback stays hidden until it has caught up",
                 "[copies][spawn-loading][arrival-pose][req:general/arriving-later:R6][req:general/close-enough:R4]")
{
    away.deferGraph = true;
    reading = false;
    auto praying = Loop(1, now);
    praying.clips = {{3, "Pray"}};
    Arrive(praying);
    // Its files come 240 ms after the pose was due, so fifteen updates wait with it.
    while (Playback() < praying.tick + 240)
        Play();
    REQUIRE(away.restores.empty());
    reading = true;
    const auto behind = [&] {
        const auto played = guest.Graphs().Played();
        const auto it = std::ranges::find(played, citizen.actor,
                                          [](const GraphTime& aTime) { return aTime.actor.body.actor; });
        return it == played.end() ? UINT64_MAX : Playback() - std::min(Playback(), it->tick);
    };
    size_t hiddenJobs{};
    for (int i = 0; i < 60 && !awayActors.visible.contains(citizen.actor); ++i)
    {
        Play();
        hiddenJobs += !away.restores.empty() && !awayActors.visible.contains(citizen.actor);
    }
    REQUIRE(awayActors.visible.contains(citizen.actor));
    CHECK(guest.Actors().Waiting().timeouts == 0);
    CHECK(hiddenJobs >= 3);
    // What is left fits in the next job, as for any visible copy.
    CHECK(behind() <= 64);
    Play();
    Play();
    CHECK(behind() <= 32);
}

TEST_CASE_METHOD(PlaybackGames, "A visible guard never jumps to a requested point on a new stream",
                 "[copies][spawn-loading][arrival-pose][req:general/arriving-later:R4]")
{
    Point(Loop());
    Start();
    REQUIRE(awayActors.visible.contains(guard.actor));
    away.deferGraph = true;
    auto point = Loop(2);
    Point(point);
    const auto installing = away.scheduled.lock();
    REQUIRE(installing);
    GraphRun backlog{point.next};
    for (uint64_t i = 1; i <= 100; ++i)
        backlog.inputs.push_back(StepAt(point.tick + i * 30));
    home.Emit(source, backlog);
    point.next.operation += 100;
    point.next.update += 100;
    point.tick += 3000;
    home.captured = point;
    Frames(10);
    CHECK(away.scheduled.lock() == installing);
}
