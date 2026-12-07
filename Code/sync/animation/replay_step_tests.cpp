#include <catch2/catch.hpp>
#include <animation/ReplayStep.h>

TEST_CASE("A staged action plays once", "[animation][replay-step]")
{
    AnimationReplayStep step;
    step.Phase.store(AnimationReplayStep::kAction);
    uint32_t plays = 0;
    const auto play = [&] { ++plays; return true; };
    RunAnimationReplayStep(step, play);
    RunAnimationReplayStep(step, play);
    CHECK(plays == 1);
    CHECK(step.Phase.load() == AnimationReplayStep::kTaken);
}

TEST_CASE("Refused actions get four graph attempts", "[animation][replay-step]")
{
    AnimationReplayStep step;
    step.Phase.store(AnimationReplayStep::kAction);
    uint32_t calls = 0;
    const auto play = [&] { ++calls; return false; };
    for (size_t i = 0; i < 5; ++i) RunAnimationReplayStep(step, play);
    CHECK(calls == 4);
    CHECK(step.Phase.load() == AnimationReplayStep::kRefused);
}

TEST_CASE("A graph job never takes another job's busy action", "[animation][replay-step]")
{
    AnimationReplayStep step;
    step.Phase.store(AnimationReplayStep::kBusy);
    RunAnimationReplayStep(step, [] {
        FAIL("Busy"); return false;
    });
    CHECK(step.Phase.load() == AnimationReplayStep::kBusy);
}

TEST_CASE("An action waits for its clips, not forever", "[animation][replay-step][replay-clips]")
{
    AnimationReplayStep step;
    CHECK(ClipWaitOver(step, 0));

    step.ClipsLoaded = std::make_shared<std::atomic<bool>>(false);
    CHECK_FALSE(ClipWaitOver(step, 1));
    CHECK(ClipWaitOver(step, 1000));

    step.ClipsLoaded->store(true);
    CHECK(ClipWaitOver(step, 1));
}
