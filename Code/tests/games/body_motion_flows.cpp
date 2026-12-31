#include <Messages/PlaybackMessages.h>
#include <fake/ArrivalPackets.h>
#include <fake/BodyGames.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(BodyGames, "A guest push stays dynamic and a later push takes a moving pile",
                 "[physics][mover][req:features/physics:R1]")
{
    auto& pushed = away.native.At();
    pushed.touched = pushed.awake = true;
    Frame(5);
    REQUIRE(home.Track().writer == ben);
    const auto firstPush = home.Track().latest.action;
    away.native.Move(bucket, 16);
    auto& other = away.native.At(saucer);
    away.native.Move(saucer, 8);
    other.contacts = {bucket};
    other.sample.parts[0].linear.x = 4;
    unsigned sentPose{};
    for (int i = 0; i < 8; ++i)
    {
        Frame();
        sentPose += DeliverGuestRequests(away.game, host, kRequestBodySample, false);
    }
    REQUIRE(sentPose > 0);
    REQUIRE(home.Track(saucer).writer == ben);
    CHECK(home.native.Count(BodyWrite::Steer) > 0);
    CHECK(home.native.At().sample.parts[0].position.x > 0);
    CHECK(home.native.At().sample.parts[0].position.x <= 16);
    home.native.At().touched = true;
    home.native.Move(bucket, 19);
    Frame(5);
    CHECK(away.Track().writer == ana);
    CHECK(away.Track().latest.action != firstPush);
    CHECK(away.Track(saucer).writer == ben);
    home.native.At(saucer).touched = true;
    Frame(5);
    CHECK(away.Track(saucer).writer == ana);
}

TEST_CASE_METHOD(BodyGames, "Only a left-behind node gets a repair on its writer", "[physics][req:features/physics:E12]")
{
    auto& seen = away.native.At();
    seen.touched = true;
    Frame(6);
    CHECK(std::ranges::none_of(away.native.writes, &BodyCommand::followNode));
    seen.nodeBehind = true;
    Frame(5);
    CHECK(std::ranges::count(away.native.writes, true, &BodyCommand::followNode) == 1);
    CHECK_FALSE(seen.nodeBehind);
    CHECK(away.native.Count(BodyWrite::Place) == 0);
}

TEST_CASE_METHOD(BodyGames, "A missed blast, a quiet apex and a lost final sample still converge",
                 "[physics][still][req:features/physics:E4][req:features/physics:R1]")
{
    away.native.Move(bucket, 72);
    Frame(8);
    CHECK(away.Track().resting);
    CHECK(away.native.At().sample.parts[0].position.x == 0);
    home.native.Move(bucket, 45);
    Frame(8);
    REQUIRE_FALSE(away.Track().resting);
    Frame(16);
    REQUIRE_FALSE(away.Track().resting);
    dropMotion = true;
    home.native.Move(bucket, 125);
    Frame(22);
    CHECK_FALSE(away.Track().resting);
    Frame(20);
    CHECK(lost > 0);
    REQUIRE(away.Track().resting);
    CHECK(away.Track().latest.parts.front().position.x == 125);
    CHECK(away.native.At().sample.parts[0].position.x == 125);
    const auto placements = away.native.Count(BodyWrite::Place);
    Frame(50);
    CHECK(away.native.Count(BodyWrite::Place) == placements);
}

TEST_CASE_METHOD(BodyGames, "A script's motion type and an untouched rest wait for a loaded model and a late arrival",
                 "[physics][placed][traps][motion][load][req:features/physics:E9]")
{
    // A command without the host's model cannot change either game.
    home.native.unloaded.insert(bucket);
    home.native.scene.settings.push_back({{bucket.subject, 4, false}, 0});
    Frame(6);
    CHECK(away.native.applied.empty());
    CHECK(home.native.applied.empty());
    home.native.unloaded.clear();
    away.native.unloaded.insert(bucket);
    home.native.At().changed = true;
    home.native.At().sample.parts[0].position.x = 300;
    const BodySetting setting{bucket.subject, 2, true};
    home.native.scene.settings.push_back({setting, home.native.At().model});
    Frame(6);
    CHECK(away.native.applied.empty());
    CHECK(away.native.Count(BodyWrite::Place) == 0);
    away.native.unloaded.clear();
    now += 1000;
    away.native.neighborMoving = true;
    Frame(6);
    CHECK(away.native.applied.at(bucket.subject) == setting);
    CHECK(away.native.Count(BodyWrite::Place) == 1);
    CHECK(away.native.At().awake);
    away.native.neighborMoving = false;
    Frame(3);
    CHECK_FALSE(away.native.At().awake);
    const auto save = host.SavePoint();
    REQUIRE(save);
    CHECK(home.native.applied.empty());
    // Joining loads the host's native save, including this now quiet object.
    observer.native.Add(bucket, 300);
    JoinObserver();
    Frame(6);
    CHECK(observer.native.applied.at(bucket.subject) == setting);
    CHECK(observer.native.At().sample.parts[0].position.x == 300);
    away.native.At().sample.parts[0].position.x = -26;
    ++away.native.At().model;
    away.native.applied.clear();
    Frame(37);
    CHECK(away.native.Count(BodyWrite::Place) == 2);
    CHECK(away.native.applied.at(bucket.subject) == setting);
}

TEST_CASE_METHOD(BodyGames, "Host 3D owns the script command through unload, replacement and late arrival",
                 "[physics][motion][load][req:features/physics:E9]")
{
    const BodySetting keyed{bucket.subject, 4, false};
    auto& model = home.native.At().model;
    home.native.scene.settings.push_back({keyed, model});
    Frame(3);
    REQUIRE(away.native.applied.at(bucket.subject) == keyed);
    away.native.applied.clear();
    SECTION("An unload invalidates the command even when the address is later reused")
    {
        home.native.unloaded.insert(bucket);
        Frame(34);
        home.native.unloaded.clear();
    }
    SECTION("A replacement drops the command and any delayed observation of the old model")
    {
        home.native.scene.settings.push_back({keyed, model});
        ++model;
    }
    // The host looks once a second: a guest can join before it sees its new 3D, or after.
    const bool joinsBefore = GENERATE(true, false);
    if (joinsBefore)
        JoinObserver();
    Frame(35);
    if (!joinsBefore)
        JoinObserver();
    ++away.native.At().model;
    Frame(35);
    CHECK(home.native.applied.empty());
    // The host's new 3D is free: the guest's, held until now, is told so once.
    CHECK(away.native.applied.at(bucket.subject) == BodySetting{bucket.subject, 1});
    if (joinsBefore)
    {
        CHECK(observer.native.applied.at(bucket.subject) == BodySetting{bucket.subject, 1});
        observer.native.applied.clear();
    }
    away.native.applied.clear();
    Frame(70);
    CHECK(away.native.applied.empty());
    CHECK(observer.native.applied.empty());

    home.native.scene.settings.push_back({keyed, model});
    Frame(4);
    CHECK(home.native.applied.empty());
    CHECK(away.native.applied.at(bucket.subject) == keyed);
    CHECK(observer.native.applied.at(bucket.subject) == keyed);
}

TEST_CASE_METHOD(BodyGames, "A confirmed loose rest leaves the snapshot and can be pushed from either side of a join",
                 "[physics][placed][req:features/physics:R1]")
{
    home.native.Move(bucket, 300);
    home.native.At().placed = true;
    Frame(6);
    REQUIRE(home.Track().resting);
    home.native.At().awake = false;
    Frame(35);
    CHECK_FALSE(host.Physics().Current(bucket));
    observer.native.Add(bucket, 300);
    JoinObserver();
    Frame(4);
    CHECK_FALSE(observer.game.Physics().Current(bucket));
    REQUIRE(away.Track().resting);
    auto& pusher = GENERATE(false, true) ? away : observer;
    pusher.native.At().touched = true;
    pusher.native.Move(bucket, 320);
    Frame(6);
    CHECK(home.Track().writer == pusher.player);
    CHECK(home.Track().latest.parts.front().position.x == 320);
}

TEST_CASE_METHOD(BodyGames, "A script can place a sliding object, and a replacement model picks up the new rest",
                 "[physics][placed][req:features/physics:R1]")
{
    away.native.At().touched = true;
    Frame(5);
    REQUIRE(home.Track().writer == ben);
    away.native.unloaded.insert(bucket);
    auto& seen = home.native.At();
    home.native.Move(bucket, 300);
    seen.placed = true;
    Frame(6);
    REQUIRE(home.Track().resting);
    CHECK(home.Track().latest.parts.front().position.x == 300);
    ++away.native.At().model;
    away.native.unloaded.clear();
    Frame(7);
    CHECK(away.native.At().sample.parts.front().position.x == 300);
    CHECK(away.native.Count(BodyWrite::Place) == 1);
}

TEST_CASE_METHOD(BodyGames, "A carrier can throw a sleeping item and a new pickup retires the stream",
                 "[physics][held-knock-rest][req:features/physics:R1][req:features/physics:R2]")
{
    auto& hands = away.items;
    REQUIRE(hands.TryGrab(bucket.subject));
    away.native.At().held = true;
    Frame(7);
    REQUIRE(host.Items().Status()->objects.at(bucket.subject).grip);
    home.native.At().touched = true;
    Frame(6);
    CHECK_FALSE(host.Physics().Current(bucket));
    hands.positions[bucket.subject] = {bucket.subject, {}, 0, 16};
    hands.held.reset();
    away.native.At().held = false;
    away.native.Move(bucket, 19);
    Frame(6);
    REQUIRE(home.Track().writer == ben);
    away.native.Move(bucket, 91);
    Frame(8);
    CHECK(home.Track().latest.parts[0].position.x == 91);
    REQUIRE(host.Items().PickUp(bucket.subject));
    Frame(8);
    CHECK(home.items.bag[plainMug] == 1);
    CHECK_FALSE(host.Physics().Current(bucket));
    CHECK_FALSE(away.game.Physics().Current(bucket));
    away.native.At().touched = true;
    Frame(8);
    CHECK_FALSE(host.Physics().Current(bucket));
}

TEST_CASE_METHOD(BodyGames, "A sleeping corpse gets a periodic pose check and wakes on the first active frame",
                 "[physics][corpse-rest][req:features/physics:R1]")
{
    Fall(true);
    Frame(55);
    REQUIRE(home.Track(fallen).resting);
    REQUIRE_FALSE(home.native.At(fallen).awake);
    REQUIRE_FALSE(away.native.At(fallen).awake);
    const auto local = home.native.reads[fallen];
    const auto remote = away.native.reads[fallen];
    Frame(62);
    CHECK(home.native.reads[fallen] - local == 2);
    CHECK(away.native.reads[fallen] - remote == 2);
    const auto before = home.native.reads[fallen];
    home.native.Move(fallen, 180);
    Frame();
    CHECK(home.native.reads[fallen] == before + 1);
    Frame(4);
    CHECK_FALSE(away.Track(fallen).resting);
    CHECK(away.Track(fallen).latest.parts.front().position.x == 180);
}

TEST_CASE_METHOD(BodyGames, "An unloaded settled corpse leaves the snapshot and is observed anew on return",
                 "[physics][corpse-rest][req:features/physics:R1]")
{
    Fall(true);
    Frame(50);
    REQUIRE(home.Track(fallen).resting);
    // A travel or exit gate can mask the entire scene. Only an actual full
    // observation without this corpse proves that its model disappeared.
    home.native.blocked = true;
    Frame(35);
    CHECK(host.Physics().Current(fallen));
    home.native.blocked = false;
    home.native.unloaded.insert(fallen);
    Frame(35);
    CHECK_FALSE(host.Physics().Current(fallen));
    JoinObserver();
    Frame(4);
    CHECK_FALSE(observer.game.Physics().Current(fallen));
    home.native.unloaded.clear();
    home.native.Move(fallen, 280);
    Frame(5);
    CHECK_FALSE(away.Track(fallen).resting);
    CHECK(away.Track(fallen).latest.parts.front().position.x == 280);
}

TEST_CASE_METHOD(BodyGames, "A corpse settles as one group and a guest drags it through a second fall",
                 "[physics][corpse-rest][corpse-drag][ragdoll-part][req:features/physics:E11]"
                 "[req:party/between-players:R6]")
{
    Fall(true);
    REQUIRE(away.Track(fallen).writer == ana);
    home.native.At(fallen).sample.parts.back().position.z = 47;
    Frame(21);
    REQUIRE_FALSE(away.Track(fallen).resting);
    Frame(18);
    REQUIRE(away.Track(fallen).resting);
    CHECK(away.native.At(fallen).sample.parts[1].position.z == 47);
    CHECK(away.native.Count(BodyWrite::PlaceAsleep) == 1);
    away.native.At(fallen).held = true;
    Frame(6);
    REQUIRE(home.Track(fallen).dragger == second);
    away.native.Move(fallen, 287);
    Frame(38);
    REQUIRE_FALSE(home.Track(fallen).resting);
    REQUIRE(home.Track(fallen).writer == ben);
    home.native.At(fallen).held = true;
    Frame(4);
    CHECK(home.native.releases == 1);
    away.native.At(fallen).held = false;
    Frame(6);
    CHECK(home.Track(fallen).dragger == ActorLife{});
    away.native.Move(fallen, 328);
    Frame(39);
    CHECK(home.Track(fallen).resting);
    CHECK(home.Track(fallen).writer == ana);
    CHECK(home.native.At(fallen).sample.parts.front().position.x == 328);
    const auto* root = host.Movement().Current(guard.actor);
    REQUIRE(root);
    CHECK(root->resting);
    CHECK(root->latest.place.x == 328);
    observer.native.Add(fallen, 19, BodyPhase::Dead).awake = true;
    JoinObserver();
    Frame(7);
    CHECK(observer.Track(fallen).resting);
    CHECK_FALSE(observer.native.At(fallen).awake);
    CHECK(observer.native.At(fallen).sample.parts == home.Track(fallen).latest.parts);
}

TEST_CASE_METHOD(BodyGames, "A knocked actor waits for its owner and keeps the ragdoll through the get-up",
                 "[physics][rising][req:features/physics:E8]")
{
    Fall(false);
    CHECK(away.native.At(fallen).sample.phase == BodyPhase::Down);
    Frame(41);
    REQUIRE(away.Track(fallen).latest.phase == BodyPhase::Down);
    CHECK(std::ranges::count(away.native.writes, KnockStep::Knock, &BodyCommand::knock) == 1);
    CHECK(std::ranges::count(away.native.writes, KnockStep::Hold, &BodyCommand::knock) > 0);
    home.native.At(fallen).sample.phase = BodyPhase::Rising;
    Frame(5);
    CHECK(away.native.At(fallen).sample.phase == BodyPhase::Rising);
    observer.native.Add(fallen, 150, BodyPhase::Standing);
    JoinObserver();
    away.native.Add(fallen, 150, BodyPhase::Standing);
    Frame(5);
    CHECK(away.native.At(fallen).sample.phase == BodyPhase::Standing);
    CHECK(std::ranges::count(away.native.writes, KnockStep::Knock, &BodyCommand::knock) == 1);
    CHECK(observer.native.At(fallen).sample.phase == BodyPhase::Rising);
    CHECK(std::ranges::count(observer.native.writes, KnockStep::Knock, &BodyCommand::knock) == 1);
    observer.native.Add(fallen, 150, BodyPhase::Standing);
    home.native.Add(fallen, 150, BodyPhase::Standing);
    Frame(6);
    CHECK(std::ranges::count(away.native.writes, KnockStep::Knock, &BodyCommand::knock) == 1);
    CHECK_FALSE(away.game.Physics().Current(fallen));
    CHECK_FALSE(host.Physics().Current(fallen));
}

TEST_CASE_METHOD(BodyGames, "Any living player can drag a dead player and leave the same bones on all three games",
                 "[physics][death][corpse-drag][req:party/between-players:R6]")
{
    JoinObserver();
    Frame(6);
    // Guest to host, host to guest, guest to guest, then the same with a disconnect.
    const auto route = GENERATE(0, 1, 2, 3);
    auto& victim = route == 0 ? home : away;
    auto& dragger = route == 0 ? away : route == 1 ? home : observer;
    const BodyId corpse{victim.body.actor, victim.body.life};
    host.SetPlayer(victim.player, {victim.body, false});
    auto report = Dressed(victim.body);
    report.state.dead = true;
    report.state.health.current = 0;
    victim.game.Actors().Report(report);
    Frame(6);
    for (auto* side : {&home, &away, &observer})
        side->native.Add(corpse, 35, BodyPhase::Dead).awake = true;
    Frame(42);
    REQUIRE(victim.Track(corpse).resting);

    dragger.native.At(corpse).held = true;
    Frame(6);
    REQUIRE(victim.Track(corpse).dragger == dragger.body);
    REQUIRE(victim.Track(corpse).writer == dragger.player);
    dragger.native.Move(corpse, 270);
    Frame(9);
    CHECK(victim.Track(corpse).latest.parts.front().position.x == 270);
    if (route == 3)
    {
        host.Leave(cy);
        joined = false;
        Frame(12);
        for (auto* side : {&home, &away})
        {
            CHECK(side->Track(corpse).resting);
            CHECK(side->Track(corpse).dragger == ActorLife{});
            CHECK(side->native.At(corpse).sample.parts.front().position.x == 270);
        }
        return;
    }
    dragger.native.At(corpse).held = false;
    Frame(6);
    REQUIRE(victim.Track(corpse).dragger == ActorLife{});

    // The last free slide loses its motion packets. Rest carries the complete pose.
    dropMotion = true;
    dragger.native.Move(corpse, 328);
    dragger.native.At(corpse).sample.parts.back().position.z = 41;
    Frame(45);
    CHECK(lost > 0);
    for (auto* side : {&home, &away, &observer})
    {
        const auto track = side->Track(corpse);
        REQUIRE(track.resting);
        CHECK(track.writer == ana);
        CHECK(track.latest.parts.front().position.x == 328);
        CHECK(track.latest.parts.back().position.z == 41);
        CHECK(side->native.At(corpse).sample.parts == track.latest.parts);
        const auto* root = side->game.Movement().Current(victim.body.actor);
        REQUIRE(root);
        CHECK(root->resting);
        CHECK(root->latest.body == victim.body);
        CHECK(root->latest.place.x == 328);
    }
}

TEST_CASE_METHOD(BodyGames, "A new life frees the native hand even when the old ragdoll is already gone",
                 "[physics][corpse-drag][req:features/physics:R1][req:party/between-players:R6]")
{
    constexpr BodyId body{first.actor, first.life};
    constexpr ActorLife next{first.actor, LifeId{91}};
    host.SetPlayer(ana, {first, false});
    auto report = Dressed(first);
    report.state.dead = true;
    report.state.health.current = 0;
    host.Actors().Report(report);
    Frame(6);
    home.native.Add(body, 35, BodyPhase::Dead);
    away.native.Add(body, 35, BodyPhase::Dead);
    Frame(6);
    away.native.At(body).held = true;
    Frame(6);
    REQUIRE(home.Track(body).dragger == second);
    SECTION("Landing replaces the root while the old life is still dead")
    {
        Session landing(world, ana, ana);
        REQUIRE(landing.Admit(ana));
        REQUIRE(landing.Admit(ben));
        const ActorSample root{first, ActionId{100000}, 0, {hall, 600}};
        HostOutput(landing).SendTo(ben, MessageFrom<NotifyMotionState>({root, ana, true}));
        away.game.Bind(ana).Receive(landing.Outgoing().front().bytes);
        Frame(3);
        CHECK_FALSE(away.game.Physics().Current(body));
        CHECK_FALSE(away.native.At(body).held);
        CHECK(away.native.releases == 1);
        away.native.At(body).held = true;
        Frame(2);
        CHECK_FALSE(away.native.At(body).held);
        CHECK(away.native.releases == 2);
    }
    SECTION("Retirement can also arrive before another ragdoll read")
    {
        away.native.unloaded.insert(body);
        home.native.unloaded.insert(body);
        host.SetPlayer(ana, {next});
        away.native.Add({next.actor, next.life}, 600, BodyPhase::Standing);
        SECTION("The old grip survives the disappearing model")
        {
            Frame(6);
            CHECK(away.native.releases == 1);
            CHECK_FALSE(away.native.At(body).held);
        }
        SECTION("A different grip must survive retirement")
        {
            away.native.At(body).held = false;
            away.native.At().held = true;
            Frame(6);
            CHECK(away.native.releases == 0);
            CHECK(away.native.At().held);
            away.native.At().held = false;
        }
        CHECK_FALSE(host.Physics().Current(body));
        CHECK_FALSE(away.game.Physics().Current(body));
        REQUIRE(away.items.TryGrab(bucket.subject));
        Frame(6);
        CHECK(away.items.held == bucket.subject);
    }
}

TEST_CASE_METHOD(BodyGames, "A silent or departed writer loses the drag at the last confirmed bones",
                 "[physics][corpse-drag][req:features/physics:R1]")
{
    Fall(true);
    away.native.At(fallen).held = true;
    Frame(6);
    away.native.Move(fallen, 344);
    Frame(8);
    REQUIRE(home.Track(fallen).writer == ben);
    left = true;
    if (GENERATE(false, true))
        host.Leave(ben);
    Frame(73);
    CHECK(home.Track(fallen).dragger == ActorLife{});
    CHECK(home.Track(fallen).resting);
    CHECK(home.Track(fallen).latest.parts[1].position.x == 344);
    CHECK(home.Track(fallen).writer == ana);
}

TEST_CASE_METHOD(BodyGames, "A tripwire changes from keyframed to dynamic and the current motion joins",
                 "[physics][traps][motion][req:features/physics:E9][req:general/arriving-later:R1]")
{
    const BodySetting hanging{bucket.subject, 4, false};
    const BodySetting falling{bucket.subject, 1, false};
    const bool joinEarly = GENERATE(false, true);
    home.native.scene.settings.push_back({hanging, home.native.At().model});
    Frame(6);
    REQUIRE(away.native.applied.at(bucket.subject) == hanging);
    if (joinEarly)
    {
        JoinObserver();
        Frame(6);
        REQUIRE(observer.native.applied.at(bucket.subject) == hanging);
    }
    home.native.scene.settings.push_back({falling, home.native.At().model});
    Frame(6);
    if (!joinEarly)
        JoinObserver();
    Frame(6);
    CHECK(away.native.applied.at(bucket.subject) == falling);
    CHECK(observer.native.applied.at(bucket.subject) == falling);
}

TEST_CASE_METHOD(BodyGames, "Loading the hanging rocks restores native motion without replaying the fall",
                 "[physics][traps][load][req:features/physics:E9][req:general/once:R4]")
{
    const BodySetting hanging{bucket.subject, 4, false};
    const BodySetting falling{bucket.subject, 1, false};
    const auto script = [&](const BodySetting& setting) {
        home.native.applied[bucket.subject] = setting;
        home.native.scene.settings.push_back({setting, home.native.At().model});
        Frame(6);
        REQUIRE(away.native.applied.at(bucket.subject) == setting);
    };
    script(hanging);
    Frame(5);
    REQUIRE(home.files.Write(host.SavePoint()));
    Frame(2);
    script(falling);
    constexpr WorldId before{199};
    home.files.Resume(host, before, home.files.saved);
    Frame(48);
    REQUIRE(host.World() == before);
    REQUIRE(away.game.World() == before);
    REQUIRE(away.game.Entry().phase == EntryPhase::Ready);
    CHECK(home.native.applied.at(bucket.subject) == hanging);
    CHECK(away.native.applied.at(bucket.subject) == hanging);
    // Replacement models do not inherit a command from the discarded world.
    ++away.native.At().model;
    away.native.applied.clear();
    Frame(36);
    CHECK(away.native.applied.empty());
}

TEST_CASE("A thrown actor's copy gets up where its owner does, never back where the fall began",
          "[physics][rising][copy-ragdoll][req:features/physics:E8]")
{
    BodyGames games(true);
    auto& owner = games.away;
    auto& viewer = games.home;
    const BodyId body{second.actor, second.life};
    owner.game.Actors().Report(Dressed(second));
    games.Frame(6);
    owner.game.Movement().Change({MotionChange::Start, {second, {}, games.now, {hall, 100}}});
    games.Frame(12);
    REQUIRE(viewer.playback.positions.at(second.actor).x == 100);
    owner.native.Add(body, 100, BodyPhase::Down).awake = true;
    viewer.native.Add(body, 100, BodyPhase::Standing);
    games.Frame(6);
    REQUIRE(viewer.native.At(body).sample.phase == BodyPhase::Down);
    // Thrown 400 units. Its walk track stays where the fall began.
    owner.native.Move(body, 500);
    games.Frame(6);
    owner.native.At(body).sample.root.x = 500;
    owner.native.At(body).sample.phase = BodyPhase::Rising;
    games.Frame(12);
    REQUIRE(viewer.native.At(body).sample.phase == BodyPhase::Rising);
    viewer.playback.positions.at(second.actor).x = 500; // A ragdolled actor's reference follows its first body.
    owner.native.Add(body, 500, BodyPhase::Standing);
    for (int i = 0; i < 12; ++i)
    {
        games.Frame();
        CAPTURE(i);
        CHECK(viewer.playback.positions.at(second.actor).x == 500);
    }
    // The owner's next walk continues from there.
    auto walk = owner.game.Movement().Current(second.actor)->latest;
    walk.tick = games.now;
    walk.place = {hall, 510};
    owner.game.Movement().Change({MotionChange::Teleport, walk});
    games.Frame(12);
    CHECK(viewer.playback.positions.at(second.actor).x == 510);
}

TEST_CASE("A copy still getting up is not placed until it stands, so its body never sinks",
          "[physics][rising][copy-ragdoll][req:features/physics:E8]")
{
    BodyGames games(true);
    auto& owner = games.away;
    auto& viewer = games.home;
    const BodyId body{second.actor, second.life};
    owner.game.Actors().Report(Dressed(second));
    games.Frame(6);
    owner.game.Movement().Change({MotionChange::Start, {second, {}, games.now, {hall, 100}}});
    games.Frame(12);
    owner.native.Add(body, 100, BodyPhase::Down).awake = true;
    viewer.native.Add(body, 100, BodyPhase::Standing);
    games.Frame(6);
    owner.native.At(body).sample.phase = BodyPhase::Rising;
    games.Frame(12);
    REQUIRE(viewer.native.At(body).sample.phase == BodyPhase::Rising);
    // The owner's reference falls to the floor as it rises. The copy's stays at its ragdoll's height.
    auto& place = viewer.playback.positions.at(second.actor);
    place.z = 65;
    viewer.playback.knock[second.actor] = 6;
    owner.native.Add(body, 100, BodyPhase::Standing);
    games.Frame(6);
    auto walk = owner.game.Movement().Current(second.actor)->latest;
    walk.tick = games.now;
    walk.place = {hall, 101};
    walk.place.yaw = 2;
    owner.game.Movement().Change({MotionChange::Teleport, walk});
    games.Frame(6);
    CHECK(viewer.playback.carried[second.actor] == 0);
    CHECK(place.z == 65);
    CHECK(place.yaw == 2); // Its owner has turned already (ragdoll-lies-as-host: the copy did 5 s later).
    // Its pose stands on its reference from then on (5 of 6 recorded get-ups): a frame later it would stand in the air.
    viewer.playback.knock[second.actor] = 0;
    games.Frame();
    CHECK(place.z == 0);
    CHECK(place.x == 101);
    // A copy whose owner stands elsewhere goes there at once.
    viewer.playback.knock[second.actor] = 6;
    walk = owner.game.Movement().Current(second.actor)->latest;
    walk.tick = games.now;
    walk.place = {hall, 400};
    owner.game.Movement().Change({MotionChange::Teleport, walk});
    games.Frame(12);
    CHECK(place.x == 400);
}

TEST_CASE("A guest walks before the copy finishes getting up without replacing its simulated bones",
          "[physics][rising][copy-ragdoll][req:features/physics:E8]")
{
    BodyGames games(true);
    auto& owner = games.away;
    auto& viewer = games.home;
    const BodyId body{second.actor, second.life};
    owner.game.Actors().Report(Dressed(second));
    games.Frame(6);
    owner.native.Add(body, 120, BodyPhase::Down).awake = true;
    viewer.native.Add(body, 100, BodyPhase::Standing);
    games.Frame(6);
    REQUIRE(viewer.native.At(body).sample.phase == BodyPhase::Down);
    owner.native.At(body).sample.phase = BodyPhase::Rising;
    games.Frame(6);
    const auto& copy = viewer.native.At(body).sample;
    REQUIRE(copy.phase == BodyPhase::Rising);
    REQUIRE_FALSE(copy.parts.empty());

    owner.native.Add(body, 120, BodyPhase::Standing);
    games.Frame(6);
    viewer.native.writes.clear();
    viewer.playback.moves.clear();
    const auto bones = copy.parts;
    owner.game.Movement().Change({MotionChange::Start, {second, {}, games.now, {hall, 160}}});
    games.Frame(6);
    REQUIRE(owner.game.Movement().Current(second.actor));
    auto point = owner.game.Movement().Current(second.actor)->latest;
    for (int i = 0; i < 16; ++i)
    {
        point.tick = games.now;
        point.place.x += 3;
        owner.game.Movement().Report({point, {}});
        games.Frame();
    }
    CHECK(viewer.playback.moves.size() > 10);
    CHECK(viewer.playback.positions.at(second.actor).x > 160);
    CHECK(copy.phase == BodyPhase::Rising);
    CHECK(copy.parts == bones);
    for (const auto& command : viewer.native.writes)
        if (command.id == body)
        {
            CHECK(command.knock == KnockStep::None);
            CHECK(command.write == BodyWrite::None);
        }
    viewer.native.Add(body, point.place.x, BodyPhase::Standing);
    games.Frame(6);
    CHECK(copy.parts.empty());
    CHECK_FALSE(viewer.game.Physics().Current(body));
}

TEST_CASE("A guest who walks up to a body that rolled far away sees it where the host has it",
          "[physics][far][req:features/physics:R1]")
{
    BodyGames games(false, true);
    auto& prop = games.home.native.At();
    const auto& copy = games.away.native.At();
    const auto x = [](const BodyRead& aRead) { return aRead.sample.parts.front().position.x; };
    ActorSample guest{second, {}, games.now, {hall, 12000}};
    games.away.game.Movement().Change({MotionChange::Start, guest});
    games.Frame(6);
    const auto walk = [&](float aTo) {
        guest = games.away.game.Movement().Current(second.actor)->latest;
        guest.tick = games.now;
        guest.place.x = aTo;
        games.away.game.Movement().Report({guest, {}});
    };
    float at{};
    const auto roll = [&] {
        at += 10;
        games.home.native.Move(bucket, at);
        prop.sample.parts.front().linear.x = 300;
        games.Frame();
    };
    for (int i = 0; i < 120; ++i)
        roll();
    REQUIRE_FALSE(games.home.Track().resting);
    REQUIRE(x(copy) < 100); // Its flight is not sent this far.
    SECTION("It came to rest while the guest was far")
    {
        prop.sample.parts.front().linear = {};
        prop.awake = false;
        games.Frame(90);
        CHECK(x(copy) == Approx(at).margin(0.5));
        for (int to = 12000; to > 1000; to -= 500)
        {
            walk(static_cast<float>(to));
            games.Frame();
        }
        games.Frame(60);
        CHECK(x(copy) == Approx(at).margin(0.5));
        CHECK_FALSE(copy.awake);
    }
    SECTION("It is still rolling as the guest comes near, and then rests")
    {
        for (int to = 12000; to > 3000; to -= 500)
        {
            walk(static_cast<float>(to));
            roll();
        }
        for (int i = 0; i < 10; ++i)
            roll();
        for (int i = 0; i < 30; ++i)
        {
            roll();
            CHECK(x(copy) == Approx(at).margin(100)); // The playback runs a few frames behind.
        }
        prop.sample.parts.front().linear = {};
        prop.awake = false;
        games.Frame(90);
        CHECK(x(copy) == Approx(at).margin(0.5));
        CHECK_FALSE(copy.awake);
    }
}
