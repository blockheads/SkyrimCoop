#include <Messages/BodyMessages.h>
#include <fake/BodyGames.h>
#include <join/Images.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(BodyGames, "Arrival uses the saved pile plus a pending rest and a change made during transfer",
                 "[physics][save-sync][req:general/arriving-later:R1][req:features/physics:R1]")
{
    for (uint64_t i = 0; i < 64; ++i)
    {
        const BodyId id{SubjectId{0x3000 + i}};
        home.native.Add(id, 200).changed = true;
        observer.native.Add(id, 200); // Already in the native file.
    }
    Frame(45);
    for (uint64_t i = 0; i < 64; ++i)
        CHECK_FALSE(host.Physics().Current({SubjectId{0x3000 + i}}));
    // A quiet host pose hasn't made it into Havok yet when Skyrim takes the image.
    away.native.At().touched = true;
    Frame(5);
    home.native.unloaded.insert(bucket);
    away.native.Move(bucket, 315);
    Frame(42);
    REQUIRE(home.Track().resting);
    REQUIRE(host.Enter(cy, {CharacterId{912}, third, {}, StoryId{77}}));
    joined = true;
    Frame(6);
    REQUIRE(host.Saving() == SaveResult::Writing);
    const auto image = ReadRecords(home.files.saved);
    REQUIRE(image);
    REQUIRE(image->bodies.size() == 1);
    CHECK(image->bodies.front().id == bucket);
    home.native.unloaded.clear();
    home.native.Add(saucer, 420).changed = true;
    Frame(70);
    CHECK_FALSE(host.Physics().Current(bucket));
    CHECK_FALSE(host.Physics().Current(saucer));
    host.Files({home.files.key, home.files.saved});
    Frame(48);
    REQUIRE(observer.game.Entry().phase == EntryPhase::Ready);
    CHECK(observer.native.At(bucket).sample.parts.front().position.x == 315);
    CHECK(observer.native.At(saucer).sample.parts.front().position.x == 420);
    for (uint64_t i = 0; i < 64; ++i)
        CHECK_FALSE(observer.native.reads.contains({SubjectId{0x3000 + i}}));
    observer.native.At().touched = true;
    observer.native.Move(bucket, 340);
    Frame(7);
    CHECK(home.Track().writer == cy);
}

TEST_CASE_METHOD(BodyGames, "Two simultaneous pushers yield to the first grant until another real touch",
                 "[physics][mover][req:general/own-game-first:R4]")
{
    JoinObserver();
    Frame(5);
    away.native.At().touched = observer.native.At().touched = true;
    away.native.Move(bucket, 16);
    observer.native.Move(bucket, -12);
    Frame(8);
    REQUIRE(home.Track().writer == ben);
    CHECK(observer.Track().writer == ben);
    CHECK(observer.native.At().sample.parts.front().position.x > 0);
    observer.native.Move(bucket, 24);
    observer.native.At().touched = true;
    Frame(8);
    CHECK(home.Track().writer == cy);
    CHECK(away.Track().writer == cy);
}

TEST_CASE_METHOD(BodyGames, "A stale push cannot cross a trimmed rest while a fresh touch elsewhere still works",
                 "[physics][placed][req:features/physics:R1]")
{
    home.native.Add(saucer, 40).changed = true;
    Frame(5);
    auto before = away.Track(saucer).latest;
    home.native.Add(saucer, 400).changed = true;
    home.native.At(saucer).placed = true;
    Frame(43);
    REQUIRE_FALSE(host.Physics().Current(saucer));
    before.tick = now;
    Session sender(world, ben, ana);
    sender.Send(MessageFrom<RequestBodyEdit>({BodyChange::Touch, second, before}));
    for (auto& packet : sender.Outgoing())
        host.Bind(ben).Receive(std::move(packet.bytes));
    Frame(5);
    CHECK(home.native.At(saucer).sample.parts.front().position.x == 400);
    CHECK_FALSE(host.Physics().Current(saucer));
    away.native.At().touched = true;
    Frame(5);
    REQUIRE(home.Track().writer == ben);
    away.native.At(saucer).touched = true;
    Frame(5);
    CHECK(home.Track(saucer).writer == ben);
}

TEST_CASE_METHOD(BodyGames, "Loading a held cup restores its position without restoring the hand or its support",
                 "[physics][save-sync][held-knock-rest][req:features/physics:E1][req:features/physics:R1]")
{
    const auto id = bucket.subject;
    away.items.positions[id] = {id, {}, 0, 80, 10, 90};
    REQUIRE(away.items.TryGrab(id));
    Frame(12);
    REQUIRE(home.items.supported.contains(id));
    REQUIRE(host.Save());
    Frame(5);
    REQUIRE(host.Saving() == SaveResult::Writing);
    const auto image = ReadRecords(home.files.saved);
    REQUIRE(image);
    REQUIRE(image->inventory.objects.size() == 1);
    REQUIRE(image->inventory.objects.front().grip);
    CHECK(image->inventory.objects.front().pose.z == 90);
    host.Files({home.files.key, home.files.saved});
    Frame(2);

    away.items.positions[id].z = 144;
    Frame(10);
    REQUIRE(home.items.positions.at(id).z == 144);
    constexpr WorldId restored{199};
    REQUIRE(host.Load(restored, home.files.saved));
    Frame(48);
    REQUIRE(host.World() == restored);
    REQUIRE(away.game.World() == restored);
    REQUIRE(away.game.Entry().phase == EntryPhase::Ready);
    REQUIRE(host.HostItems()->Object(id));
    CHECK_FALSE(host.HostItems()->Object(id)->grip);
    for (auto* game : {&home, &away})
    {
        CHECK_FALSE(game->items.held);
        CHECK_FALSE(game->items.supported.contains(id));
        REQUIRE(game->items.positions.at(id).z == 90);
        game->items.Gravity(id);
        CHECK(game->items.positions.at(id).z == 85);
    }
    REQUIRE(home.items.TryGrab(id));
    Frame(6);
    REQUIRE(host.HostItems()->Object(id)->grip);
    CHECK(host.HostItems()->Object(id)->grip->writer == ana);
}
