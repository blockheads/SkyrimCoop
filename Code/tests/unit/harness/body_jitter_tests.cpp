#include <catch2/catch.hpp>
#include <harness/TestHarness/Play/BodyControl.h>

TEST_CASE("A reversal counts both steps, a teleport breaks the comparison", "[harness][jitter]")
{
    TestHarness::Bodies::JitterPath path;
    path.Add({10, 0, 0});
    path.Add({12, 0, 0});
    path.Add({11, 0, 0});
    CHECK(path.path == 3);
    CHECK(path.Net() == 1);
    CHECK(path.reversals == 1);
    CHECK(path.Add({311, 0, 0}) == 300);
    path.Add({310, 0, 0});
    path.Add({310.01f, 0, 0});
    CHECK(path.reversals == 1);
    CHECK(path.biggest == 2);
    CHECK(path.path == Approx(4.01f));
}

TEST_CASE("A burst of reversals across a frame boundary survives the rest of the walk", "[harness][jitter]")
{
    TestHarness::Bodies::ReversalWindow turns;
    for (uint32_t frame = 1; frame < 1200; frame += 60)
        turns.Add(frame);
    CHECK(turns.most == 1);
    turns.Add(1200);
    CHECK(turns.most == 2);
    for (uint32_t frame = 1201; frame < 1229; ++frame)
        turns.Add(frame);
    CHECK(turns.most == 29);
    turns.Add(1500);
    CHECK(turns.most == 29);
}

TEST_CASE("A reversal measures how far it stepped back: a wiggle is short, a one-frame pop is its length",
          "[harness][jitter]")
{
    // chair-both-evidence 20261221-010420: copies' turns backed up 0.25 to 0.5 units, Embry's copy popped 47 and back.
    TestHarness::Bodies::JitterPath wiggle;
    wiggle.Add({0, 0, 0});
    wiggle.Add({0.5f, 0, 0});
    wiggle.Add({0.2f, 0, 0});
    CHECK(wiggle.reversals == 1);
    CHECK(wiggle.lastBack == Approx(0.3f));
    wiggle.Add({0.4f, 0, 0});
    CHECK(wiggle.backtrack == Approx(0.5f));

    TestHarness::Bodies::JitterPath pop;
    pop.Add({0, 0, 0});
    pop.Add({-37.4f, -28.7f, 0});
    pop.Add({0, 0, 0});
    CHECK(pop.reversals == 1);
    CHECK(pop.lastBack == Approx(47.14f).margin(0.01f));
    pop.Add({0, 0, 0});
    CHECK(pop.lastBack == 0);
}

TEST_CASE("The 60-frame window keeps the farthest backing up as well as the most turns", "[harness][jitter]")
{
    TestHarness::Bodies::ReversalWindow turns;
    for (uint32_t frame = 1; frame < 30; ++frame)
        turns.Add(frame, 0.3f);
    CHECK(turns.most == 29);
    CHECK(turns.mostUnits == Approx(8.7f));
    turns.Add(200, 47.f);
    CHECK(turns.most == 29);
    CHECK(turns.mostUnits == Approx(47.f));
    turns.Add(270, 1.f);
    CHECK(turns.units == Approx(1.f));
}

TEST_CASE("A standing copy races across a cell but falls and missing frames split a sweep", "[harness][jitter]")
{
    TestHarness::Bodies::StandingTravel watch;
    watch.Observe(1, 10, 0, true);
    watch.Observe(2, 0, 100, false);
    watch.Observe(3, 11, 300, true);
    watch.Observe(4, 11, 60, true);
    watch.Observe(5, 11, 50, true);
    watch.Observe(6, 11, 110, false);
    watch.Observe(7, 11, 40, true);
    watch.Observe(9, 11, 40, true);
    watch.Observe(10, 11, 32, true);
    CHECK(watch.changes == 1);
    CHECK(watch.cellFrames == 7);
    CHECK(watch.sweep == 3);
    CHECK(watch.warps == 3);
    CHECK(watch.racing == 0);
}

TEST_CASE("A copy fitted while hidden arrives once, but a pop between drawn frames still races", "[harness][jitter]")
{
    using TestHarness::Bodies::StandingTravel;
    // npc-copies-exterior: drawn 84 off its owner's spot (37618), then put back on the next frame.
    StandingTravel drawn;
    drawn.See(1, 10, {0, 0, 0}, true, false, 1);
    drawn.See(5, 11, {50084, 0, 0}, true, false, 1);
    drawn.See(6, 11, {50000, 0, 0}, true, false, 1);
    CHECK(drawn.sweep == 2);
    CHECK(drawn.hidden == 0);

    // The same moves while the first-frame wait hides its new model: one arrival, where its owner stands.
    StandingTravel hidden;
    hidden.See(1, 10, {0, 0, 0}, true, false, 1);
    hidden.See(5, 11, {50000, 0, 0}, true, true, 2);
    hidden.See(6, 11, {50084, 0, 0}, true, true, 2);
    hidden.See(7, 11, {50000, 0, 0}, true, false, 2);
    hidden.See(8, 11, {50002, 0, 0}, true, false, 2);
    CHECK(hidden.hidden == 2);
    CHECK(hidden.sweep == 1);
    CHECK(hidden.warps == 1);
    CHECK(hidden.changes == 1);
    CHECK(hidden.cellFrames == 4);

    // A hidden frame between two drawn pops neither ends the sweep nor hides the pop.
    StandingTravel pop;
    pop.See(1, 11, {0, 0, 0}, true, false, 1);
    pop.See(2, 11, {0, 0, 0}, true, true, 2);
    pop.See(3, 11, {84, 0, 0}, true, false, 2);
    pop.See(4, 11, {0, 0, 0}, true, false, 2);
    CHECK(pop.sweep == 2);
    CHECK(pop.hidden == 1);

    // Moved and back while hidden: nothing was seen.
    StandingTravel unseen;
    unseen.See(1, 11, {0, 0, 0}, true, false, 1);
    unseen.See(2, 11, {84, 0, 0}, true, true, 2);
    unseen.See(3, 11, {0, 0, 0}, true, false, 2);
    CHECK(unseen.sweep == 0);
    CHECK(unseen.warps == 0);

    // Only a model never drawn waits for its first frame. Hidden again later, it is measured as drawn.
    StandingTravel shown;
    shown.See(1, 11, {0, 0, 0}, true, true, 1);
    shown.See(2, 11, {90, 0, 0}, true, true, 2);
    shown.See(3, 11, {0, 0, 0}, true, false, 2);
    shown.See(4, 11, {84, 0, 0}, true, true, 2);
    shown.See(5, 11, {0, 0, 0}, true, true, 2);
    CHECK(shown.hidden == 2);
    CHECK(shown.sweep == 2);
}
