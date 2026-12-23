#include <algorithm>
#include <cmath>
#include <fake/BodyGames.h>
#include <set>
#include <map>
#include <physics/BodyGroupTypes.h>
#include <physics/rules/Observe.h>
#include <physics/rules/Playback.h>
#include <physics/rules/Watch.h>
#include <vector>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
float X(BodyGame& aGame, BodyId aId)
{
    return aGame.native.At(aId).sample.parts.front().position.x;
}

struct PushedBodies : BodyGames
{
    void RestSaucer(float aX)
    {
        home.native.Add(saucer, aX).changed = true;
        Frame(11);
        REQUIRE(away.Track(saucer).resting);
    }
    // The host moves it and it stops there, its rest not yet granted.
    void MoveAndStop(BodyId aId, float aTo)
    {
        home.native.At(aId).touched = true;
        home.native.Move(aId, aTo);
        Frame(3);
        home.native.At(aId).awake = false;
    }
    // The guest pushes another object: the host's playback learns how late its samples arrive.
    void GuestPushesBucket()
    {
        auto& read = away.native.At(bucket);
        for (int i = 1; i <= 12; ++i)
        {
            read.touched = true;
            away.native.Move(bucket, -5.f * static_cast<float>(i));
            read.sample.parts.front().linear.x = -150;
            Frame();
        }
        read.sample.parts.front().linear.x = 0;
        read.awake = false;
        Frame(30);
    }
    struct Paths
    {
        std::vector<float> owner, copy;
    };
    // About 480 u/s at its first step, slowing to rest.
    Paths Shove(BodyGame& aWriter, BodyGame& aCopy, BodyId aId)
    {
        Paths paths{{X(aWriter, aId)}, {X(aCopy, aId)}};
        for (int i = 1; i <= 24; ++i)
        {
            auto& read = aWriter.native.At(aId);
            const float step = std::max(0.f, 18.f - 2.f * static_cast<float>(i - 1));
            read.touched = i <= 3;
            if (step > 0)
                aWriter.native.Move(aId, X(aWriter, aId) + step);
            read.sample.parts.front().linear.x = step / 0.033f;
            Frame();
            paths.owner.push_back(X(aWriter, aId));
            paths.copy.push_back(X(aCopy, aId));
        }
        return paths;
    }
};

float Peak(const std::vector<float>& aPath)
{
    float best = 0;
    for (size_t n = 0; n + 5 < aPath.size(); ++n) // about Skyrim's 10 frames
        best = std::max(best, (aPath[n + 5] - aPath[n]) / (5 * 0.033f));
    return best;
}

struct JointedContainers : BodyGames
{
    JointedContainers()
    {
        for (auto* game : {&home, &away})
            for (const auto id : {saucer, bucket})
                game->native.At(id).sample.parts.resize(3);
    }
    void Fly(BodyId aId, float aFrom)
    {
        home.native.At(aId).touched = true;
        for (int i = 1; i <= 6; ++i)
        {
            home.native.Move(aId, aFrom + 10.f * static_cast<float>(i));
            Frame();
        }
        home.native.At(aId).awake = false;
    }
    void FlyToRest(BodyId aId, float aFrom)
    {
        Fly(aId, aFrom);
        Frame(60);
        REQUIRE(away.Track(aId).resting);
    }
    [[nodiscard]] bool OnRest(BodyId aId)
    {
        const auto& rest = home.native.At(aId).sample.parts;
        const auto& held = away.native.At(aId).sample.parts;
        REQUIRE(held.size() == rest.size());
        return std::ranges::equal(held, rest, [](const RigidPose& aHeld, const RigidPose& aRest) {
            const auto &a = aHeld.rotation, &b = aRest.rotation;
            return std::abs(aHeld.position.x - aRest.position.x) <= 2 &&
                   std::abs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w) > std::cos(0.02f / 2);
        });
    }
    [[nodiscard]] bool Settled()
    {
        const auto writes = away.native.writes.size();
        Frame(30);
        return away.native.writes.size() == writes;
    }
};
} // namespace

TEST_CASE_METHOD(BodyGames, "A touching pile waits for the last moving piece while a separate cup rests",
                 "[physics][pile][req:features/physics:E1][req:general/close-enough:R6]")
{
    const BodyId mug{SubjectId{0x1265}};
    home.native.Add(mug);
    away.native.Add(mug);
    for (const auto id : {bucket, saucer, mug})
    {
        away.native.At(id).touched = true;
        away.native.Move(id, 22);
    }
    away.native.At(bucket).contacts = {saucer};
    Frame(6);
    for (int i = 0; i < 45; ++i)
    {
        away.native.Move(bucket, 25.f + 3.f * static_cast<float>(i));
        Frame();
    }
    REQUIRE(away.Track(mug).resting);
    REQUIRE_FALSE(away.Track(bucket).resting);
    CHECK_FALSE(away.Track(saucer).resting);
    CHECK(home.Track(saucer).writer == ben);
    for (int i = 0; i < 38; ++i)
    {
        Frame();
        REQUIRE(away.Track(bucket).resting == away.Track(saucer).resting);
    }
    CHECK(away.Track(bucket).resting);
    Frame(12);
    for (const auto id : {bucket, saucer})
    {
        CHECK(home.native.At(id).sample.parts.front().position.x ==
              Approx(away.native.At(id).sample.parts.front().position.x).margin(0.5));
        CHECK_FALSE(home.native.At(id).awake);
    }
}

TEST_CASE_METHOD(BodyGames, "A slight capsule push remains the guest's while it leans and refreshes the claim",
                 "[physics][mover][req:features/physics:E6][req:features/physics:R1]")
{
    away.native.At().touched = true;
    away.native.Move(bucket, 1.6f);
    for (int i = 0; i < 125; ++i)
    {
        away.native.At().touched = true;
        Frame();
        if (i > 4)
        {
            CHECK(home.Track().writer == ben);
            REQUIRE_FALSE(away.Track().resting);
        }
    }
    Frame(27);
    CHECK(away.Track().resting);
    CHECK(away.native.Count(BodyWrite::Place) == 0);
    CHECK(away.native.At().sample.parts.front().position.x == Approx(1.6f));
    CHECK(home.native.At().sample.parts.front().position.x == Approx(1.6f).margin(0.01));
}

TEST_CASE_METHOD(PushedBodies, "A released bucket shifts a resting plate before or after the next read",
                 "[physics][pile][held-knock-rest][req:features/physics:E1][req:features/physics:R1]")
{
    RestSaucer(8);
    REQUIRE(away.items.TryGrab(bucket.subject));
    away.items.positions[bucket.subject] = {bucket.subject, {}, 0, 2, 0, 90};
    away.native.At().held = true;
    Frame(8);
    away.native.writes.clear();
    away.items.held.reset();
    away.native.At().held = false;
    away.native.Move(bucket, 4);
    if (GENERATE(false, true))
        Frame(7);
    auto& plate = away.native.At(saucer);
    plate.contacts = {bucket};
    away.native.Move(saucer, 9.5f);
    Frame(10);
    REQUIRE(home.Track(saucer).writer == ben);
    REQUIRE(home.Track(saucer).latest.parts.front().position.x == 9.5f);
    SECTION("The hand's pile comes to rest where it landed")
    {
        Frame(45);
        CHECK(away.Track(saucer).resting);
        CHECK(plate.sample.parts.front().position.x == Approx(9.5f));
        CHECK(home.native.At(saucer).sample.parts.front().position.x == Approx(9.5f).margin(0.01));
        CHECK(away.native.Count(BodyWrite::Place) == 0);
    }
    SECTION("A direct host touch takes only the plate")
    {
        home.native.At(saucer).touched = true;
        home.native.Move(saucer, 41);
        Frame(6);
        CHECK(away.Track(saucer).writer == ana);
        CHECK(away.Track().writer == ben);
        Frame(45);
        CHECK(plate.sample.parts.front().position.x == Approx(41).margin(0.5));
    }
}

TEST_CASE_METHOD(BodyGames, "A played bucket passes an untouched plate and returns its original group at rest",
                 "[physics][pile][req:features/physics:E5]")
{
    using namespace BodyGroups;
    away.native.At().touched = true;
    away.native.Move(bucket, 25);
    Frame(6);
    REQUIRE(home.native.groups.at(bucket) == BodyGroup::Played);
    REQUIRE(away.native.groups.at(bucket) == BodyGroup::Moving);
    CHECK(Decide((uint32_t{kPlayed} << 16) | 4, 4) == Meet::kPass); // It cannot push the plate.
    Frame(45);
    for (auto* side : {&home, &away})
    {
        CHECK(side->native.At(saucer).sample.parts.front().position.x == 0);
        CHECK_FALSE(side->game.Physics().Current(saucer));
        CHECK_FALSE(side->native.groups.contains(bucket));
    }
}

TEST_CASE_METHOD(BodyGames, "A bumped bucket passes its motion to a plate and the writer receives no correction",
                 "[physics][mover][req:features/physics:R1]")
{
    away.native.At().touched = true;
    away.native.Move(bucket, 14);
    Frame(8);
    auto& plate = away.native.At(saucer);
    plate.contacts = {bucket};
    away.native.Move(saucer, 21);
    plate.sample.parts[0].linear.x = 20;
    Frame(7);
    REQUIRE(home.Track(saucer).writer == ben);
    plate.sample.parts[0].linear.x = 0;
    away.native.Move(saucer, 72);
    Frame(45);
    REQUIRE(away.Track(saucer).resting);
    CHECK(home.native.At(saucer).sample.parts.front().position.x == Approx(72).margin(0.01));
    CHECK(away.native.Count(BodyWrite::Steer) == 0);
    CHECK(away.native.Count(BodyWrite::Place) == 0);
}

TEST_CASE_METHOD(BodyGames, "A fresh pile settle on the host does not preempt a guest's knock",
                 "[physics][pile][woken-still][req:features/physics:E2][req:features/physics:R1]")
{
    // A pile settling 0.2 units wakes at 5 u/s and 0.35 rad/s. That is no claim against the guest's bucket.
    home.native.Move(saucer, 0.2f);
    auto& kettle = home.native.At(saucer);
    kettle.sample.parts.front().linear.x = 5.0f;
    kettle.sample.parts.front().angular.y = 0.35f;
    Frame(6);
    CHECK_FALSE(host.Physics().Current(saucer));

    // The guest's pushed bucket knocks the kettle: the guest claims it cleanly.
    away.native.At(bucket).touched = true;
    away.native.Move(bucket, 14.f);
    Frame(6);
    auto& awayKettle = away.native.At(saucer);
    awayKettle.contacts = {bucket};
    away.native.Move(saucer, 8.f);
    awayKettle.sample.parts.front().linear.x = 25.f;
    Frame(7);
    CHECK(home.Track(saucer).writer == ben);
}

TEST_CASE_METHOD(JointedContainers, "A jointed container's rest is placed whole and asleep instead of being steered forever",
                 "[physics][rest][req:features/physics:R1][req:general/close-enough:R1]")
{
    // MQ206's DesecratedStormCloak (CONT EBE06): an 11-part ragdoll the guest steered every frame after the rest.
    // Awake after a write (a sleep the island refused too), its joints hold the last part off the written pose. Skyrim's
    // held 0.4 to 0.9 degrees, and steering never removed it.
    away.native.wrote = [](const BodyCommand& aCommand, BodyRead& aRead) {
        if (aCommand.id == saucer && aRead.awake && (Placed(aCommand) || aCommand.write == BodyWrite::Steer))
            aRead.sample.parts.back().rotation = Tilt(0.012f);
    };
    SECTION("It sleeps exactly on the rest")
    {
        FlyToRest(saucer, 0);
        CHECK(Settled());
        CHECK_FALSE(away.native.At(saucer).awake);
        CHECK(away.native.Count(BodyWrite::PlaceAsleep) >= 1);
        CHECK(OnRest(saucer));
    }
    SECTION("The guest's own player standing on it refuses the sleep: placed again for 2 s, then left as it lies")
    {
        away.native.neighborMoving = true;
        Fly(saucer, 0);
        Frame(100);
        REQUIRE(away.Track(saucer).resting);
        CHECK(Settled());
        // Placed asleep each frame of the settle window only (Skyrim's window is wall time; frames here are 33 ms).
        CHECK(away.native.Count(BodyWrite::PlaceAsleep) <= kSettleMs / 33 + 2);
        away.native.neighborMoving = false;
        CHECK(Settled());
        CHECK(OnRest(saucer));
    }
    SECTION("A later flight wakes it, it follows, and the next rest places it asleep again")
    {
        FlyToRest(saucer, 0);
        REQUIRE_FALSE(away.native.At(saucer).awake);
        const auto steers = away.native.Count(BodyWrite::Steer);
        Fly(saucer, 60);
        CHECK(away.native.Count(BodyWrite::Steer) > steers);
        Frame(60);
        REQUIRE(away.Track(saucer).resting);
        CHECK(away.Track(saucer).latest.parts.front().position.x == 120);
        CHECK(Settled());
        CHECK_FALSE(away.native.At(saucer).awake);
        CHECK(OnRest(saucer));
    }
}

TEST_CASE_METHOD(JointedContainers, "Two jointed containers in one island: a place that wakes the other is repaired and ends",
                 "[physics][rest][req:features/physics:R1][req:general/close-enough:R1]")
{
    // MQ206: a new rest for 1019DE placed it against 1019A9, whose island slept with it 2.35 degrees off its rest.
    // A place of one steps the island before it sleeps again, and leaves the other's last part off its pose.
    int drifts = 0;
    away.native.wrote = [&](const BodyCommand& aCommand, BodyRead&) {
        if (drifts == 0 || !Placed(aCommand))
            return;
        away.native.At(aCommand.id == saucer ? bucket : saucer).sample.parts.back().rotation = Tilt(0.04f);
        if (drifts > 0)
            --drifts;
    };
    FlyToRest(bucket, 200);
    FlyToRest(saucer, 0);
    REQUIRE(OnRest(bucket));

    SECTION("The woken mate is placed back once and both end on their rests")
    {
        drifts = 1;
        FlyToRest(saucer, 60);
        Frame(90);
        CHECK(Settled());
        CHECK(OnRest(saucer));
        CHECK(OnRest(bucket));
    }
    SECTION("Each place waking the other: the chase ends at the bound, each left as it lies")
    {
        drifts = -1; // every place
        FlyToRest(saucer, 60);
        // 20 s of frames: without the bound the two would still be placing each other.
        const auto placed = away.native.Count(BodyWrite::PlaceAsleep);
        Frame(600);
        CHECK(Settled());
        const uint64_t window = kSettleMs / 33 + 2;
        CHECK(away.native.Count(BodyWrite::PlaceAsleep) - placed <= 2 * (kRestRepairs + 1ull) * window);
        CHECK_FALSE(away.native.At(saucer).awake);
        CHECK_FALSE(away.native.At(bucket).awake);
    }
}

namespace
{
// A place wakes the bodies it touches. One placed against a body awake off its own place is pushed up 4 units in the
// steps after, and refuses its sleep until it stops.
struct TouchingCopies : BodyGames
{
    static constexpr float kShove = 4;
    std::map<BodyId, std::set<BodyId>> touching;
    float driftStep{1};
    std::map<BodyId, float> drifting; // How far each is still pushed up.
    std::set<BodyId> onPlace, placedNow;
    // Havok deactivates it where it lies once a push with no write of ours ends.
    std::set<BodyId> selfSleep;
    const BodyId mug{SubjectId{0x1265}};
    size_t from{};
    TouchingCopies()
    {
        home.native.Add(mug);
        away.native.Add(mug);
        touching = {{bucket, {saucer}}, {saucer, {bucket, mug}}, {mug, {saucer}}};
        away.native.before = [this](std::span<const BodyCommand> aCommands) { Push(aCommands); };
        away.native.wrote = [this](const BodyCommand& aCommand, BodyRead& aRead) { Touch(aCommand, aRead); };
        // Each touch holds a steered copy slightly off its pose (bottle 1: 0.06 units, about 0.01 radians).
        for (const auto id : {bucket, saucer, mug})
            away.native.contactTurn[id] = 0.01f;
    }
    void Push(std::span<const BodyCommand> aCommands)
    {
        placedNow.clear();
        for (const auto& command : aCommands)
            if (Placed(command))
                placedNow.insert(command.id);
        for (auto& [id, left] : drifting)
        {
            auto& read = away.native.At(id);
            auto& part = read.sample.parts.front();
            const float step = std::min(driftStep, left);
            left -= step;
            part.position.z += step;
            read.sample.root.z += step;
            part.linear.z = left > 0 ? step / away.native.seconds : 0;
            read.awake = left > 0 || !selfSleep.contains(id);
            onPlace.erase(id);
        }
        std::erase_if(drifting, [](const auto& aRow) { return aRow.second <= 0; });
    }
    void Touch(const BodyCommand& aCommand, BodyRead& aRead)
    {
        const auto id = aCommand.id;
        if (aCommand.write == BodyWrite::Steer)
            onPlace.erase(id);
        if (Placed(aCommand))
        {
            const auto& mates = touching[id];
            drifting.erase(id);
            if (std::ranges::any_of(mates, [&](BodyId aMate) {
                    return !placedNow.contains(aMate) && !onPlace.contains(aMate) && away.native.At(aMate).awake;
                }))
                drifting[id] = kShove;
            onPlace.insert(id);
            for (const auto mate : mates) // A place wakes what it touches.
                away.native.At(mate).awake = true;
        }
        if (drifting.contains(id) && aCommand.write != BodyWrite::None)
            aRead.awake = true;
    }
    // The host moves each, then lets it rest on its own: not touching there.
    void RestApart(std::initializer_list<BodyId> aIds, int aGap = 4)
    {
        float x = 20;
        for (const auto id : aIds)
        {
            home.native.At(id).touched = true;
            home.native.Move(id, x += 10);
            Frame(aGap);
        }
    }
    [[nodiscard]] int Writes(BodyId aId, BodyWrite aWrite) const
    {
        return static_cast<int>(std::ranges::count_if(away.native.writes.begin() + static_cast<std::ptrdiff_t>(from),
                                                      away.native.writes.end(), [&](const BodyCommand& aCommand) {
                                                          return aCommand.id == aId && aCommand.write == aWrite;
                                                      }));
    }
    // On the writer's place, or pushed at most aLift up off it.
    [[nodiscard]] bool OnRest(BodyId aId, float aLift = 0)
    {
        const auto& copy = away.native.At(aId).sample.parts.front().position;
        const auto& writer = home.native.At(aId).sample.parts.front().position;
        return std::abs(copy.x - writer.x) <= 0.5f && std::abs(copy.z - writer.z) <= aLift + 0.5f;
    }
};
} // namespace

TEST_CASE_METHOD(TouchingCopies, "Touching rests that reach a copy apart end where the writer left them",
                 "[physics][pile][rest][req:features/physics:R1]")
{
    RestApart({bucket, saucer, mug});
    Frame(150);
    for (const auto id : {bucket, saucer, mug})
    {
        CAPTURE(id.subject);
        REQUIRE(away.Track(id).resting);
        CHECK(OnRest(id));
        CHECK_FALSE(InMotion(away.native.At(id).sample)); // Still. Its sleep is Havok's, not forced.
        // Its place, then at most kRestCorrections more.
        CHECK(Writes(id, BodyWrite::PlaceAsleep) <= 1 + kRestCorrections);
    }
}

TEST_CASE_METHOD(TouchingCopies, "A rest beside a body still moving is put back at most a count of times, the mover left to move",
                 "[physics][pile][rest][req:features/physics:R1]")
{
    RestApart({bucket, saucer});
    from = away.native.writes.size();
    // The mug keeps moving on the host, so its copy stays awake beside the saucer.
    for (int i = 0; i < 150; ++i)
    {
        home.native.At(mug).touched = true;
        home.native.Move(mug, 50 + static_cast<float>(i % 2));
        Frame();
    }
    // Beside a mover it may stay as pushed: put back a bounded number of times (corrections in the window, repairs once
    // it sleeps off it), never chasing it.
    for (const auto id : {bucket, saucer})
    {
        CHECK(Writes(id, BodyWrite::PlaceAsleep) <= 1 + kRestCorrections + kRestRepairs);
        CHECK(OnRest(id, kShove));
    }
    for (const auto write : {BodyWrite::Place, BodyWrite::PlaceAsleep, BodyWrite::Sleep})
        CHECK(Writes(mug, write) == 0);
}

TEST_CASE_METHOD(TouchingCopies, "A rest beside a held or never sleeping body is put back at most a count of times",
                 "[physics][pile][rest][req:features/physics:R1]")
{
    const bool held = GENERATE(true, false);
    CAPTURE(held);
    // The guest's own hand holds the mug, or it never sleeps there (nobody writes it).
    away.native.At(mug).held = held;
    from = away.native.writes.size();
    RestApart({bucket, saucer});
    for (int i = 0; i < 150; ++i)
    {
        away.native.At(mug).awake = true;
        Frame();
    }
    const auto mugAt = away.native.At(mug).sample.parts.front().position;
    for (const auto id : {bucket, saucer})
    {
        CHECK(Writes(id, BodyWrite::PlaceAsleep) <= 1 + kRestCorrections + kRestRepairs);
        CHECK(OnRest(id, kShove));
    }
    // Never moved. A held one is never put to sleep either.
    for (const auto write : {BodyWrite::Steer, BodyWrite::Place, BodyWrite::PlaceAsleep})
        CHECK(Writes(mug, write) == 0);
    if (held)
        CHECK(Writes(mug, BodyWrite::Sleep) == 0);
    CHECK(mugAt.z == 0);
}

TEST_CASE_METHOD(TouchingCopies, "A correction that wakes a settled neighbour leaves it on its rest, with no correction of its own",
                 "[physics][pile][rest][req:features/physics:R1]")
{
    // The bucket rests and settles long before; the saucer is placed beside the awake mug, shoved, and put back,
    // and that place wakes the bucket.
    RestApart({bucket}, 150);
    REQUIRE(OnRest(bucket));
    REQUIRE_FALSE(away.native.At(bucket).awake);
    from = away.native.writes.size();
    // The guest's hand holds the mug beside the saucer as it is placed, then puts it down.
    away.native.At(mug).held = true;
    away.native.At(mug).awake = true;
    RestApart({saucer}, 0);
    for (int i = 0; i < 100 && !drifting.contains(saucer); ++i)
        Frame();
    REQUIRE(drifting.contains(saucer));
    away.native.At(mug).held = false;
    away.native.At(mug).awake = false;
    Frame(150);
    CHECK(Writes(saucer, BodyWrite::PlaceAsleep) >= 2); // Its place and a correction.
    CHECK(away.native.At(bucket).awake);                  // That correction woke the settled bucket.
    CHECK(OnRest(saucer));
    CHECK(OnRest(bucket));
    CHECK(Writes(bucket, BodyWrite::PlaceAsleep) == 0);
    CHECK(Writes(bucket, BodyWrite::Place) == 0);
    Frame(150); // Lasting: no later correction moves either.
    CHECK(OnRest(bucket));
    CHECK(OnRest(saucer));
}

TEST_CASE_METHOD(TouchingCopies, "A correction never restarts its rest's window", "[physics][pile][rest][req:features/physics:R1]")
{
    // A slow push (1.3 s) beside a held mug: one correction fits the window, a second only if a correction restarted it.
    driftStep = 0.1f;
    away.native.At(mug).held = true;
    RestApart({saucer}, 0);
    std::vector<uint64_t> placed;
    for (int i = 0; i < 200; ++i)
    {
        const auto before = away.native.writes.size();
        away.native.At(mug).awake = true;
        Frame();
        for (auto k = before; k < away.native.writes.size(); ++k)
            if (away.native.writes[k].id == saucer && away.native.writes[k].write == BodyWrite::PlaceAsleep)
                placed.push_back(now);
    }
    REQUIRE(placed.size() == 2); // Its place and one correction.
    CHECK(placed.back() - placed.front() < kSettleMs);
}

TEST_CASE_METHOD(TouchingCopies, "A guest's rest shoved after its window is put back on it once it sleeps",
                 "[physics][pile][rest][req:features/physics:R1]")
{
    // warehouse_traps_hurt_both: a rock put exactly on its rest and settled was later shoved on the guest alone (the
    // host's second-spring rocks played there, or a capsule) and slept 2 to 7 units off. The shover is not synced here.
    touching.clear();
    RestApart({bucket}, 150);
    REQUIRE(OnRest(bucket));
    REQUIRE_FALSE(away.native.At(bucket).awake);
    const auto writer = home.native.At(bucket).sample;
    from = away.native.writes.size();
    selfSleep.insert(bucket);
    drifting[bucket] = 4;
    Frame(100); // Read on the 1 s poll: one to see it settle where pushed, the next to repair it.
    CHECK(OnRest(bucket));
    CHECK_FALSE(away.native.At(bucket).awake);
    CHECK(Writes(bucket, BodyWrite::PlaceAsleep) == 1);
    CHECK(Writes(bucket, BodyWrite::Steer) == 0);
    // The host's own rest is untouched and nothing went back to it.
    CHECK(home.native.At(bucket).sample == writer);
    // A push that comes back after each place: put back at most kRestRepairs times (and kRestCorrections inside the
    // window each place starts), then left as it lies.
    for (int i = 0; i < 6; ++i)
    {
        drifting[bucket] = 4;
        Frame(100);
    }
    CHECK(Writes(bucket, BodyWrite::PlaceAsleep) <= kRestRepairs + kRestCorrections);
}

TEST_CASE_METHOD(TouchingCopies, "A copy that already lay on its rest is put back on it, not steered, once it is shoved",
                 "[physics][pile][rest][req:features/physics:R1]")
{
    touching.clear();
    away.native.contactTurn.clear();
    auto& copy = away.native.At(bucket).sample;
    copy.root.x = copy.parts.front().position.x = 30; // Where the host's bucket comes to rest.
    RestApart({bucket}, 150);
    REQUIRE(OnRest(bucket));
    REQUIRE_FALSE(away.native.At(bucket).awake);
    REQUIRE(away.native.Count(BodyWrite::Place) + away.native.Count(BodyWrite::PlaceAsleep) == 0);
    selfSleep.insert(bucket);
    from = away.native.writes.size();
    drifting[bucket] = 0.8f; // Too little to steer back: it sleeps there until the repair.
    for (int i = 0; i < 100 && Writes(bucket, BodyWrite::PlaceAsleep) == 0; ++i)
        Frame();
    REQUIRE(OnRest(bucket));
    drifting[bucket] = kShove; // Harder, inside the window the repair opened.
    Frame(100); // A sleeping body is read once a second.
    CHECK(OnRest(bucket));
    CHECK(Writes(bucket, BodyWrite::PlaceAsleep) == 2);
    CHECK(Writes(bucket, BodyWrite::Steer) == 0);
}

TEST_CASE_METHOD(PushedBodies, "A rest beside a standing copy sleeps on its pose instead of rolling off",
                 "[physics][pile][rest][req:features/physics:E1][req:features/physics:R1]")
{
    // A standing copy's kCharacter (7) rigid body shares the bottle's island. Left awake, a bottle caught mid-rock
    // rolls off.
    struct Neighbor
    {
        uint8_t motion{};
        float speed{};
    };
    std::map<BodyId, Neighbor> neighbors{{bucket, {7, 0.f}}};
    // DeactivateIsland asks every body in the island.
    away.native.wrote = [&](const BodyCommand& aCommand, BodyRead& aRead) {
        const auto it = neighbors.find(aCommand.id);
        if (it != neighbors.end() && (aCommand.write == BodyWrite::Sleep || aCommand.write == BodyWrite::PlaceAsleep))
            aRead.awake = !StillToSleep(it->second.motion, it->second.speed, 0);
    };
    // Left awake, gravity rolls the bottle toward its valley.
    away.native.after = [&](std::span<const BodyCommand>) {
        auto& read = away.native.At(bucket);
        constexpr float valley = 150.f - 2.6f;
        if (read.awake && X(away, bucket) > valley)
            read.sample.root.x = read.sample.parts.front().position.x = std::max(valley, X(away, bucket) - 0.4f);
    };

    MoveAndStop(bucket, 150.f);
    Frame(100);

    REQUIRE(away.Track(bucket).resting);
    CHECK(home.native.At(bucket).sample.parts.front().position.x == Approx(150.f));
    CHECK_FALSE(away.native.At(bucket).awake);
    CHECK(away.native.At(bucket).sample.parts.front().position.x == Approx(150.f).margin(0.01f));

    // A walking copy (kCharacter moving) and a keyframed body (4) still keep the island awake.
    neighbors[saucer] = {7, 10.f};
    MoveAndStop(saucer, 60.f);
    Frame(45);
    REQUIRE(away.Track(saucer).resting);
    CHECK(away.native.At(saucer).awake);

    neighbors[saucer] = {4, 0.f};
    Frame(5);
    CHECK(away.native.At(saucer).awake);

    neighbors[saucer] = {7, 0.f};
    Frame(5);
    CHECK_FALSE(away.native.At(saucer).awake);
}

TEST_CASE_METHOD(PushedBodies, "A rest that only holds asleep is kept while a moving copy beside it wakes its island",
                 "[physics][pile][rest][req:features/physics:R1]")
{
    // The copy's controller activates the island in every step (79201, 60849). Awake, the bucket tips off its rest ever
    // faster (measured: 7.6 times its lean a second, turning about a point 19 units away).
    bool walks = true;
    float furthest{};
    away.native.after = [&](std::span<const BodyCommand>) {
        auto& read = away.native.At(bucket);
        if (!walks || !away.Has(bucket) || !away.Track(bucket).resting)
            return;
        read.awake = true;
        auto& part = read.sample.parts.front();
        const float lean = part.position.x - 150.f;
        part.linear.x = lean < 6.8f ? 7.6f * (lean + 0.05f) : 0.f; // There it lies still, awake.
        part.angular.z = part.linear.x / 19.f;
        part.position.x += part.linear.x * away.native.seconds;
        read.sample.root.x = part.position.x;
        const float turn = (part.position.x - 150.f) / 19.f;
        part.rotation = {0, 0, std::sin(turn / 2), std::cos(turn / 2)};
        furthest = std::max(furthest, part.position.x - 150.f);
    };
    MoveAndStop(bucket, 150.f);
    Frame(300);
    REQUIRE(away.Track(bucket).resting);
    CHECK(furthest < 0.5f);

    walks = false;
    Frame(100);
    CHECK_FALSE(away.native.At(bucket).awake);
    CHECK(away.native.At(bucket).sample.parts.front().position.x == Approx(150.f).margin(0.5f));
}

TEST_CASE_METHOD(PushedBodies, "The host's own push just after its rest is granted moves the object on both games",
                 "[physics][pile][rest][req:features/physics:R1]")
{
    // The rest is granted in a frame in which the host's player begins the push: one of these still frames.
    RestSaucer(10);
    MoveAndStop(saucer, 20);
    REQUIRE_FALSE(home.Track(saucer).resting);
    REQUIRE(home.Track(saucer).writer == ana);
    const int still = GENERATE(range(20, 45));
    CAPTURE(still);
    Frame(still);
    const auto places = home.native.Count(BodyWrite::Place) + home.native.Count(BodyWrite::PlaceAsleep);
    for (int i = 1; i <= 20; ++i)
    {
        home.native.At(saucer).touched = true;
        home.native.Move(saucer, 20.f + 6.f * static_cast<float>(i));
        Frame();
    }
    home.native.At(saucer).awake = false;
    Frame(45);
    CHECK(home.native.Count(BodyWrite::Place) + home.native.Count(BodyWrite::PlaceAsleep) == places);
    CHECK(home.native.At(saucer).sample.parts.front().position.x == Approx(140));
    CHECK(away.native.At(saucer).sample.parts.front().position.x == Approx(140).margin(0.5));
}

TEST_CASE_METHOD(PushedBodies, "A guest's push as the host's rest arrives moves the object on both games",
                 "[physics][pile][rest][req:features/physics:R1]")
{
    // The guest's player pushes an object, already on the host's flight pose, as the host's rest arrives.
    RestSaucer(10);
    MoveAndStop(saucer, 20);
    REQUIRE(home.Track(saucer).writer == ana);
    const int still = GENERATE(range(20, 45));
    const float step = GENERATE(6.f, 25.f);
    CAPTURE(still, step);
    Frame(still);
    const auto places = away.native.Count(BodyWrite::Place) + away.native.Count(BodyWrite::PlaceAsleep);
    for (int i = 1; i <= 20; ++i)
    {
        away.native.At(saucer).touched = true;
        away.native.Move(saucer, 20.f + step * static_cast<float>(i));
        Frame();
    }
    away.native.At(saucer).awake = false;
    Frame(45);
    const float end = 20.f + step * 20.f;
    CHECK(away.native.Count(BodyWrite::Place) + away.native.Count(BodyWrite::PlaceAsleep) == places);
    CHECK(away.native.At(saucer).sample.parts.front().position.x == Approx(end));
    CHECK(home.native.At(saucer).sample.parts.front().position.x == Approx(end).margin(0.5));
}

TEST_CASE_METHOD(PushedBodies, "An object knocked as its rest is granted moves on the other game at once",
                 "[physics][pile][rest][req:features/physics:R1]")
{
    // The host pushes one object into the next in the frames in which the next one's rest is granted.
    RestSaucer(10);
    MoveAndStop(saucer, 20);
    const int still = GENERATE(range(1, 40));
    CAPTURE(still);
    Frame(still);
    auto& knocked = home.native.At(saucer);
    knocked.contacts = {bucket};
    int late = 0, moved = 0;
    for (int i = 1; i <= 30; ++i)
    {
        home.native.At(bucket).touched = true;
        home.native.Move(bucket, 4.f * static_cast<float>(i));
        home.native.Move(saucer, 20.f + 4.f * static_cast<float>(i));
        home.native.At(saucer).sample.parts.front().linear.x = 240;
        Frame();
        if (home.Track(saucer).resting || home.Track(saucer).writer != ana)
            late = i;
        if (!moved && away.native.At(saucer).sample.parts.front().position.x > 21)
            moved = i;
    }
    CHECK(late <= 6);
    REQUIRE(moved > 0);
    CHECK(moved <= 6);
}

TEST_CASE_METHOD(PushedBodies, "A copy stays still until its owner's body moves, then moves as fast",
                 "[physics][mover][req:features/physics:R1]")
{
    // The first moving sample follows a still keepalive. The copy must not spread the push's first step over that gap.
    RestSaucer(10);
    MoveAndStop(saucer, 12);
    REQUIRE(home.Track(saucer).writer == ana);
    REQUIRE_FALSE(home.Track(saucer).resting);
    Frame(GENERATE(9, 12, 15)); // still; the owner sends only its keepalive
    const auto [owner, copy] = Shove(home, away, saucer);
    CAPTURE(copy);
    CAPTURE(owner);
    CHECK(Peak(copy) >= 0.9f * Peak(owner));
}

TEST_CASE_METHOD(PushedBodies, "A copy on its rest stays there until its owner's push from it, then moves as fast",
                 "[physics][mover][rest][req:features/physics:R1]")
{
    // The push opens a new track whose first point is already off the rest. The copy must not creep there early.
    awayLag = GENERATE(0, 1, 2, 3);
    CAPTURE(awayLag);
    RestSaucer(10);
    MoveAndStop(saucer, 20);
    GuestPushesBucket();
    REQUIRE(away.Track(saucer).resting);
    const auto [owner, copy] = Shove(away, home, saucer);
    CAPTURE(copy);
    CAPTURE(owner);
    REQUIRE(home.Track(saucer).writer == ben);
    CHECK(Peak(copy) >= 0.9f * Peak(owner));
}

TEST_CASE_METHOD(PushedBodies, "A copy far from where a push starts is placed there, not flown",
                 "[physics][mover][rest][req:features/physics:R1]")
{
    awayLag = GENERATE(0, 1, 2, 3);
    CAPTURE(awayLag);
    RestSaucer(10);
    GuestPushesBucket();
    REQUIRE(away.Track(saucer).resting);
    // The host's copy never got to that rest.
    auto& copy = home.native.At(saucer).sample;
    copy.root.x = copy.parts.front().position.x = -90;
    const auto from = home.native.writes.size();
    for (int i = 1; i <= 20; ++i)
    {
        away.native.At(saucer).touched = i <= 3;
        away.native.Move(saucer, 10.f + 6.f * static_cast<float>(i));
        away.native.At(saucer).sample.parts.front().linear.x = 180;
        Frame();
    }
    REQUIRE(home.Track(saucer).writer == ben);
    const auto first = std::find_if(home.native.writes.begin() + static_cast<std::ptrdiff_t>(from), home.native.writes.end(),
                                    [](const BodyCommand& aCommand) {
                                        return aCommand.id == saucer && aCommand.write != BodyWrite::None;
                                    });
    REQUIRE(first != home.native.writes.end());
    CHECK(first->write == BodyWrite::Place);
}

TEST_CASE_METHOD(BodyGames, "A copy grabbed while its pile still plays stays on the body under it until the hand's first pose",
                 "[physics][pile][held][req:features/physics:R1]")
{
    // The grip reaches the copy some frames before its first held pose.
    for (auto* game : {&home, &away})
    {
        auto& top = game->native.At(bucket);
        top.sample.parts.front().position.z = top.sample.root.z = 16;
    }
    // Awake with no write in a step and both played (BodyGroups::Decide passes them), it falls through the one below.
    away.native.after = [&](std::span<const BodyCommand> aCommands) {
        const auto played = [&](BodyId aId) {
            const auto it = away.native.groups.find(aId);
            return it != away.native.groups.end() && it->second == BodyGroup::Played;
        };
        auto& read = away.native.At(bucket);
        if (!read.awake || !played(bucket) || !played(saucer) ||
            std::ranges::any_of(aCommands, [](const BodyCommand& aCommand) {
                return aCommand.id == bucket && aCommand.write != BodyWrite::None;
            }))
            return;
        auto& part = read.sample.parts.front();
        part.linear.z -= 686 * away.native.seconds; // Havok's 9.8 m/s² in game units.
        part.position.z += part.linear.z * away.native.seconds;
        read.sample.root.z = part.position.z;
    };
    float x = 20;
    for (int i = 0; i < 6; ++i)
    {
        x += 1;
        home.native.Move(saucer, x);
        home.native.Move(bucket, x);
        Frame();
    }
    REQUIRE_FALSE(away.Track(bucket).resting);
    const auto lift = home.native.At(bucket).sample.parts.front().position;
    home.items.positions[bucket.subject] = {bucket.subject, {}, 0, lift.x, lift.y, lift.z};
    REQUIRE(home.items.TryGrab(bucket.subject));
    home.native.At(bucket).held = true;
    twice = GENERATE(false, true); // The same grip again: a copy still held, no release.
    float lowest = away.native.At(bucket).sample.parts.front().position.z;
    int sleptMoving = 0, unwritten = 0;
    for (int i = 0; i < 15; ++i)
    {
        home.native.Move(saucer, x += 1); // The pile under the hand still moves.
        const auto before = away.native.At(bucket);
        const auto from = away.native.writes.size();
        Frame();
        if (!away.items.supported.contains(bucket.subject) &&
            std::none_of(away.native.writes.begin() + static_cast<std::ptrdiff_t>(from), away.native.writes.end(),
                         [&](const BodyCommand& aCommand) {
                             return aCommand.id == bucket && aCommand.write != BodyWrite::None;
                         }))
            ++unwritten;
        const auto& after = away.native.At(bucket);
        const auto& v = before.sample.parts.front().linear;
        if (before.awake && !after.awake && std::hypot(v.x, v.y, v.z) > 20)
            ++sleptMoving;
        lowest = std::min(lowest, after.sample.parts.front().position.z);
    }
    REQUIRE(away.items.supported.contains(bucket.subject)); // The hand plays now.
    CHECK(lowest >= 16 - 0.5f);
    CHECK(sleptMoving == 0);
    CAPTURE(twice);
    CHECK(unwritten == 0); // Its record holds it up every frame until the hand shows.
}

TEST_CASE_METHOD(BodyGames, "A jittering body on a dropped rest opens no new track on the host",
                 "[physics][pile][rest][woken-still][req:features/physics:E2][req:features/physics:R1]")
{
    // After DropRest Havok's island wakes about every 0.35 s, within 0.2 units of its rest, at up to 1.7 u/s and 0.14
    // rad/s. It then blinks asleep through followNode (19826).
    home.native.neighborMoving = true;
    home.native.At(bucket).touched = true;
    home.native.Move(bucket, 20.f);
    Frame(3);
    Frame(117);
    REQUIRE(away.Track(bucket).resting);
    REQUIRE_FALSE(host.Physics().Current(bucket)); // DropRest dropped the host's rest while awake.
    const auto restAction = away.Track(bucket).latest.action;
    const auto guestWrites = away.native.writes.size();
    const auto hostWrites = home.native.writes.size();

    // Alternate solver jitter (spin >= 0.1 rad/s and linear >= 2 u/s within 0.2 u) and 1-frame followNode sleeps.
    for (int i = 0; i < 40; ++i)
    {
        auto& read = home.native.At(bucket);
        const bool sleepBlink = (i % 10) == 9;
        home.native.Move(bucket, 20.f + (i % 2 ? 0.15f : -0.05f));
        read.sample.parts.front().linear.x = sleepBlink ? 0.15f : (i % 4 == 0 ? 3.0f : 1.2f);
        read.sample.parts.front().angular.y = sleepBlink ? 0.01f : 0.14f;
        if (sleepBlink)
        {
            read.awake = false;
            read.placed = read.followed = true;
        }
        Frame();
    }

    CHECK_FALSE(host.Physics().Current(bucket));
    CHECK(away.Track(bucket).resting);
    CHECK(away.Track(bucket).latest.action == restAction);
    CHECK(away.native.writes.size() == guestWrites);
    CHECK(home.native.writes.size() == hostWrites);
    CHECK(away.native.At(bucket).sample.parts.front().position.x == Approx(20.f).margin(0.01f));

    // A real displacement off the rest still wakes a flight and settles on the guest (even after Forget).
    home.native.neighborMoving = false;
    home.native.At(bucket).sample.parts.front().linear = {};
    home.native.At(bucket).sample.parts.front().angular = {};
    home.native.Move(bucket, 22.f);
    Frame();
    home.native.Move(bucket, 25.f);
    Frame(7);
    CHECK_FALSE(away.Track(bucket).resting);
    home.native.At(bucket).awake = false;
    Frame(45);
    CHECK(away.Track(bucket).resting);
    CHECK(away.native.At(bucket).sample.parts.front().position.x == Approx(25.f).margin(0.01f));
}
