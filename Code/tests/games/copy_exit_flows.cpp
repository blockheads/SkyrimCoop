#include <catch2/catch.hpp>
#include <fake/RideGames.h>
#include <functional>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
// The host's copy of Ben's driver. Its owner's replay writes the copy's sit (SkyrimGraph::SetInputs).
struct CopyExitGames : RideGames
{
    std::map<SubjectId, GraphCursor> next;
    // Well behind the 1 ms frames, so each input is due at once.
    uint64_t tick{};
    FakePlayback& shown = home.playback;

    void Point(RiderGame& aOwner, uint8_t aSit)
    {
        tick = now - 400;
        auto point = Loop(2, tick);
        point.next.stream.body = aOwner.body;
        point.variables.sit = aSit;
        next[aOwner.body.actor] = point.next;
        aOwner.playback.Emit(aOwner.playback.local.at(aOwner.body.actor), point);
    }
    // Runs on the job right after replay writes that sit: before the main thread's next look.
    void AfterWrite(uint8_t aSit, std::function<void()> aRun)
    {
        shown.onInput = [this, aSit, run = std::move(aRun)](ActorLife aBody, const GraphInput& aInput) {
            if (aBody == second && aInput.variables.sit == aSit)
                std::exchange(shown.onInput, {}), run();
        };
    }
    // One job: each sit in its own update, in order.
    void Replay(RiderGame& aOwner, std::initializer_list<uint8_t> aSits)
    {
        auto& cursor = next.at(aOwner.body.actor);
        GraphRun run{cursor, {}};
        for (const auto sit : aSits)
        {
            auto step = StepAt(++tick);
            step.variables.sit = sit;
            run.inputs.push_back(step);
            ++cursor.operation;
            ++cursor.update;
        }
        aOwner.playback.Emit(aOwner.playback.local.at(aOwner.body.actor), run);
        // Through the frame whose job played the last of them.
        const auto played = [&] { return shown.graphs.at(aOwner.body.actor).next.update == cursor.update; };
        for (int i = 0; i < 8 && !played(); ++i)
            Frame();
        REQUIRE(played());
    }
    // Ben drives; the host's copy sits (3) with its bones in the horse's group, then leaves its saddle at 4.
    void LeaveSaddle()
    {
        Drive(benGame);
        Point(benGame, 3);
        Frame(4);
        REQUIRE(shown.graphs.at(second.actor).variables.sit == 3);
        REQUIRE(shown.Sit(second.actor) == 3);
        REQUIRE(shown.saddleBones.contains(second.actor));
        home.native.exiting.insert(second.actor);
        Frame(4);
        REQUIRE(home.native.exits.size() == 1);
        REQUIRE(shown.Sit(second.actor) == 4);
    }
};
} // namespace

TEST_CASE_METHOD(CopyExitGames, "A copy whose owner stands before its exit clip ends still gets its bones back",
                 "[mounts][copy-exit][leave-saddle][req:features/mounts:R1]")
{
    // native-mounted-join 192117: replay's 0 came first, 42835 found no sit, and the bones stayed on the horse's
    // layer: the copy was pushed off its owner and back for 12 s.
    const bool clipEnds = GENERATE(true, false);
    LeaveSaddle();
    // Its owner's exit clip still plays: the same 4 for a few frames, then 0.
    Replay(benGame, {4});
    Replay(benGame, {4});
    bool kept = false;
    AfterWrite(0, [&] {
        kept = shown.Sit(second.actor) == 4;
        if (clipEnds)
            shown.ExitClipEnds(second.actor);
    });
    Replay(benGame, {0});
    Frame(2);
    CAPTURE(clipEnds);
    CHECK(kept);
    CHECK(shown.Sit(second.actor) == 0);
    CHECK_FALSE(shown.saddleBones.contains(second.actor));
    // 39912 once: the native end, else the main thread's, never both.
    CHECK(shown.seatLeaves == 1);
}

TEST_CASE_METHOD(CopyExitGames, "A copy back on its horse before the main thread looks keeps its new seat",
                 "[mounts][copy-exit][leave-saddle][req:features/mounts:R1]")
{
    LeaveSaddle();
    // Up and on again within one job: the kept exit goes with the new seat.
    Replay(benGame, {0, 3});
    Frame(2);
    CAPTURE(shown.seatLeaves, shown.graphs.at(second.actor).variables.sit);
    CHECK(shown.Sit(second.actor) == 3);
    CHECK(shown.saddleBones.contains(second.actor));
    CHECK(shown.seatLeaves == 0);
}

TEST_CASE_METHOD(CopyExitGames, "A kept exit never crosses to a rebuilt copy, a new life or another cell",
                 "[mounts][copy-exit][leave-saddle][req:features/mounts:R1]")
{
    const int change = GENERATE(0, 1, 2);
    LeaveSaddle();
    // Between the job that kept the sit and the main thread's look.
    AfterWrite(0, [&] {
        auto& key = shown.copies.actors.at(second.actor).key;
        if (change == 0)
            ++key.model;
        else if (change == 1)
            key.body.life = LifeId{static_cast<uint32_t>(key.body.life) + 1};
        else
            shown.cells[second.actor] = 2;
    });
    Replay(benGame, {0});
    Frame(2);
    CAPTURE(change);
    CHECK(shown.seatLeaves == 0);
    CHECK(shown.Sit(second.actor) == 4);
}

TEST_CASE_METHOD(CopyExitGames, "Other actors' sit follows replay at once",
                 "[mounts][copy-exit][leave-saddle][req:features/mounts:R1]")
{
    LeaveSaddle();
    // Cy's copy sits elsewhere and stands: no exit of its own was kept.
    Point(cyGame, 4);
    Frame(4);
    REQUIRE(shown.Sit(third.actor) == 4);
    Replay(cyGame, {0});
    CHECK(shown.Sit(third.actor) == 0);
    CHECK(shown.Sit(second.actor) == 4);
    // Offscreen, 42835 writes a plain 0 as well.
    shown.distant.insert(second.actor);
    Replay(benGame, {0});
    CHECK(shown.Sit(second.actor) == 0);
    CHECK(shown.seatLeaves == 0);
}
