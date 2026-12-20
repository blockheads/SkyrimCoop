#include <hooks/BSCore/LockOrderAttribution.h>
#include <catch2/catch.hpp>

#include <array>

TEST_CASE("Pass-through travel frames do not hide a real engine callback", "[locks]")
{
    using namespace LockOrderAttribution;
    constexpr Range module{0x1000, 0x3000};
    constexpr std::array passThrough{Range{0x2000, 0x2358}};
    // Checker -> engine locks -> travel wrapper -> engine main loop.
    constexpr std::array<uintptr_t, 4> native{0x1100, 0x5000, 0x2200, 0x6000};
    CHECK(IntroducedByUs(native, module, {}));
    CHECK_FALSE(IntroducedByUs(native, module, passThrough));
    // A service called by the engine still introduces its own order, inside or below that wrapper.
    constexpr std::array<uintptr_t, 5> callback{0x1100, 0x5000, 0x1800, 0x2200, 0x6000};
    constexpr std::array<uintptr_t, 5> outer{0x1100, 0x5000, 0x2200, 0x1800, 0x6000};
    CHECK(IntroducedByUs(callback, module, passThrough));
    CHECK(IntroducedByUs(outer, module, passThrough));
    constexpr std::array<uintptr_t, 3> boundary{0x1100, 0x5000, 0x2358};
    CHECK(IntroducedByUs(boundary, module, passThrough));
}

TEST_CASE("A report names the frame that made it ours", "[locks]")
{
    using namespace LockOrderAttribution;
    constexpr Range module{0x1000, 0x3000};
    constexpr std::array passThrough{Range{0x2000, 0x2100}};
    // Checker -> engine -> pass-through hook -> engine -> our service.
    constexpr std::array<uintptr_t, 5> frames{0x1100, 0x5000, 0x2050, 0x6000, 0x1800};
    CHECK(OurFrame(frames, module, passThrough) == 4);
    CHECK(OurFrame(frames, module, {}) == 2);
    constexpr std::array<uintptr_t, 3> engineOnly{0x1100, 0x5000, 0x2050};
    CHECK(OurFrame(engineOnly, module, passThrough) == -1);
    // Passing &Real to a callback puts Detour::Real (0x1900) and the callback (0x1800) above the ignored Hook (0x2050).
    constexpr std::array<uintptr_t, 6> viaCallback{0x1100, 0x5000, 0x1900, 0x1800, 0x2050, 0x6000};
    CHECK(OurFrame(viaCallback, module, passThrough) == 2);
    // Calling Real directly from Hook leaves only the ignored Hook frame during the engine call,
    // while an after-callback running outside Real still reads as ours.
    constexpr std::array<uintptr_t, 4> directReal{0x1100, 0x5000, 0x2050, 0x6000};
    CHECK(OurFrame(directReal, module, passThrough) == -1);
    constexpr std::array<uintptr_t, 5> afterCallback{0x1100, 0x5000, 0x1800, 0x2050, 0x6000};
    CHECK(OurFrame(afterCallback, module, passThrough) == 2);
}

TEST_CASE("A pass-through hook's code is its own unwind entry", "[locks]")
{
    using namespace LockOrderAttribution;
    // HookUpdateAI in the 2026-11-16 build: written as 0x50, its entry 0x5F long, its call returning at +0x59.
    constexpr uintptr_t cBase = 0x180000000;
    const auto cRange = PassThroughRange(0x180BDA8E0, cBase, 0xBDA8E0, 0xBDA93F);
    REQUIRE(cRange);
    CHECK(cRange->second - cRange->first == 0x5F);
    constexpr std::array<uintptr_t, 3> frames{0x180001100, 0x140005000, 0x180BDA8E0 + 0x59};
    CHECK_FALSE(IntroducedByUs(frames, {cBase, 0x182000000}, std::array{*cRange}));
    // An entry that is not the hook's own (a leaf hook inside its caller's entry), or empty: none.
    CHECK_FALSE(PassThroughRange(0x180BDA8E0, cBase, 0xBDA800, 0xBDA93F));
    CHECK_FALSE(PassThroughRange(0x180BDA8E0, cBase, 0xBDA8E0, 0xBDA8E0));
}

TEST_CASE("An inversion between the main loop's tasks and our update is kept apart by the frame", "[locks]")
{
    using namespace LockOrderAttribution;
    // ClearFills in MainLoopTasks against a respawn's cast in World::Update: never at once.
    CHECK(KeptApartByFrame(kMainLoopTasks, kOurUpdate));
    CHECK(KeptApartByFrame(kOurUpdate, kMainLoopTasks));
    // Our update on two worker threads: one job a frame, never two at once (a drop and the pickup it undoes, 2026-11-23).
    CHECK(KeptApartByFrame(kOurUpdate, kOurUpdate));
    // Main loop tasks run on the main thread only: the same stretch on two threads is not theirs. Anywhere else can overlap.
    CHECK_FALSE(KeptApartByFrame(kMainLoopTasks, kMainLoopTasks));
    CHECK_FALSE(KeptApartByFrame(kElsewhere, kOurUpdate));
    CHECK_FALSE(KeptApartByFrame(kMainLoopTasks, kElsewhere));
    // A reverse order also seen elsewhere is a risk however often it was seen in the other stretch.
    CHECK_FALSE(KeptApartByFrame(kMainLoopTasks, kOurUpdate | kElsewhere));
    CHECK_FALSE(KeptApartByFrame(kOurUpdate, kMainLoopTasks | kOurUpdate));
    CHECK_FALSE(KeptApartByFrame(kMainLoopTasks, 0));
}

TEST_CASE("An edge's stretch history turns a kept-apart pair back into a risk", "[locks]")
{
    using namespace LockOrderAttribution;
    const StretchOverlap frame;
    std::atomic<uint8_t> reverse{0}, reported{0};
    // The respawn takes the reverse order in our update; the main loop's task then inverts it.
    NoteStretch(reverse, kOurUpdate);
    CHECK(frame.KeptApart(kMainLoopTasks, reverse));
    CHECK(FirstReportOfKind(reported, true));
    CHECK_FALSE(FirstReportOfKind(reported, true));
    // The same order later taken elsewhere: the same pair is a risk, reported although it was reported kept apart.
    NoteStretch(reverse, kElsewhere);
    CHECK_FALSE(frame.KeptApart(kMainLoopTasks, reverse));
    CHECK(FirstReportOfKind(reported, false));
    CHECK_FALSE(FirstReportOfKind(reported, false));
}

TEST_CASE("A sighting made while an edge is published stays in its history", "[locks]")
{
    using namespace LockOrderAttribution;
    // Another thread finds the key before its publisher notes the publisher's own stretch.
    std::atomic<uint8_t> stretches{0};
    NoteStretch(stretches, kElsewhere);
    NoteStretch(stretches, kMainLoopTasks);
    CHECK(stretches == (kElsewhere | kMainLoopTasks));
    CHECK_FALSE(KeptApartByFrame(kOurUpdate, stretches));
}

TEST_CASE("Main loop tasks and our update seen at once keep nothing apart", "[locks]")
{
    using namespace LockOrderAttribution;
    StretchOverlap frame;
    CHECK_FALSE(frame.Enter(kMainLoopTasks));
    frame.Leave(kMainLoopTasks);
    CHECK_FALSE(frame.Enter(kOurUpdate));
    CHECK_FALSE(frame.Enter(kElsewhere));
    CHECK(frame.KeptApart(kOurUpdate, kMainLoopTasks));
    // Tasks start while our update runs: the frame's claim failed in this run.
    CHECK(frame.Enter(kMainLoopTasks));
    CHECK_FALSE(frame.Enter(kMainLoopTasks));
    frame.Leave(kMainLoopTasks);
    frame.Leave(kMainLoopTasks);
    frame.Leave(kOurUpdate);
    CHECK_FALSE(frame.KeptApart(kOurUpdate, kMainLoopTasks));
    CHECK_FALSE(frame.KeptApart(kMainLoopTasks, kOurUpdate));
}

TEST_CASE("Our update on two threads at once keeps nothing apart", "[locks]")
{
    using namespace LockOrderAttribution;
    StretchOverlap frame;
    CHECK(frame.KeptApart(kOurUpdate, kOurUpdate));
    CHECK_FALSE(frame.Enter(kOurUpdate));
    frame.Leave(kOurUpdate);
    CHECK_FALSE(frame.Enter(kOurUpdate)); // one after the other: the claim holds
    CHECK(frame.Enter(kOurUpdate));       // a second thread inside while the first still is
    CHECK_FALSE(frame.KeptApart(kOurUpdate, kOurUpdate));
    CHECK_FALSE(frame.KeptApart(kMainLoopTasks, kOurUpdate));
}

TEST_CASE("An inversion between main loop tasks and the Havok step is kept apart by the frame", "[locks]")
{
    using namespace LockOrderAttribution;
    CHECK(StretchNames(kHavokStep) == "havok step");
    // WorldRefs::Apply -> SetFlags in MainLoopTasks against bhkWorld::Step in Main::Update / Job_Cell_animations.
    CHECK(KeptApartByFrame(kMainLoopTasks, kHavokStep));
    CHECK(KeptApartByFrame(kHavokStep, kMainLoopTasks));
    // Our update and other stretches are not kept apart from the Havok step, nor two Havok steps from each other.
    CHECK_FALSE(KeptApartByFrame(kOurUpdate, kHavokStep));
    CHECK_FALSE(KeptApartByFrame(kHavokStep, kOurUpdate));
    CHECK_FALSE(KeptApartByFrame(kHavokStep, kHavokStep));
    CHECK_FALSE(KeptApartByFrame(kElsewhere, kHavokStep));
    CHECK_FALSE(KeptApartByFrame(kMainLoopTasks, kHavokStep | kElsewhere));
    CHECK_FALSE(KeptApartByFrame(kMainLoopTasks, kHavokStep | kOurUpdate));
}

TEST_CASE("Main loop tasks and the Havok step seen at once keep nothing apart", "[locks]")
{
    using namespace LockOrderAttribution;
    StretchOverlap frame;
    // Two Havok steps at once (e.g. multiple cells) or our update beside a Havok step do not trip the claim.
    CHECK_FALSE(frame.Enter(kHavokStep));
    CHECK_FALSE(frame.Enter(kHavokStep));
    CHECK_FALSE(frame.Enter(kOurUpdate));
    CHECK(frame.KeptApart(kMainLoopTasks, kHavokStep));
    frame.Leave(kOurUpdate);
    frame.Leave(kHavokStep);
    // Main loop tasks entering while a Havok step is still running: the frame's claim failed.
    CHECK(frame.Enter(kMainLoopTasks));
    CHECK_FALSE(frame.Enter(kMainLoopTasks));
    frame.Leave(kMainLoopTasks);
    frame.Leave(kMainLoopTasks);
    frame.Leave(kHavokStep);
    CHECK_FALSE(frame.KeptApart(kMainLoopTasks, kHavokStep));
    CHECK_FALSE(frame.KeptApart(kHavokStep, kMainLoopTasks));
    CHECK_FALSE(frame.KeptApart(kMainLoopTasks, kOurUpdate));

    // Opposite order: another thread's Havok step (mainLoopDepth 0) entering while main loop tasks are running.
    StretchOverlap reverse;
    CHECK_FALSE(reverse.Enter(kMainLoopTasks));
    // Same-thread CenterOnCell -> bhkWorld::Step inside main loop tasks (mainLoopDepth 1) cannot deadlock with itself.
    CHECK_FALSE(reverse.Enter(kHavokStep, 1));
    CHECK(reverse.KeptApart(kMainLoopTasks, kHavokStep));
    // Re-entering main loop tasks while that Havok step is active still trips the claim.
    CHECK(reverse.Enter(kMainLoopTasks, 1));
    reverse.Leave(kMainLoopTasks);
    reverse.Leave(kHavokStep);
    reverse.Leave(kMainLoopTasks);
    CHECK_FALSE(reverse.KeptApart(kMainLoopTasks, kHavokStep));

    // Another thread entering Havok step while main loop tasks are active trips the claim immediately.
    StretchOverlap otherThread;
    CHECK_FALSE(otherThread.Enter(kMainLoopTasks));
    CHECK(otherThread.Enter(kHavokStep, 0));
    otherThread.Leave(kHavokStep);
    otherThread.Leave(kMainLoopTasks);
    CHECK_FALSE(otherThread.KeptApart(kMainLoopTasks, kHavokStep));
}

TEST_CASE("A status read before delayed lock hooks commit cannot disable the audit for the run", "[locks]")
{
    LockOrderAttribution::TrackingHooks tracking;
    unsigned checks = 0;
    bool installed = false;
    const auto verify = [&] {
        ++checks;
        return installed;
    };
    CHECK_FALSE(tracking.Installed(verify));
    CHECK_FALSE(tracking.Installed(verify));
    installed = true;
    CHECK(tracking.Installed(verify));
    CHECK(tracking.Installed(verify));
    CHECK(checks == 3); // Only a successful check stops the scans.
}

TEST_CASE("A task dispatch hook that only forwards leaves the engine's order the engine's", "[locks]")
{
    using namespace LockOrderAttribution;
    // copies_follow_owners_graphs_in_town 20261219-173018, the host: Set3D on a post-process task against the Havok step.
    constexpr Range module{0x1000, 0x3000};
    constexpr std::array passThrough{Range{0x2000, 0x2100}}; // Dispatch::Hook on 36991
    // Checker -> bhkWorldObject::SetProperty -> Set3D -> HandleTask -> Dispatch::Hook -> task queue -> Job_Post_process.
    constexpr std::array<uintptr_t, 7> forwarded{0x1100, 0x1200, 0x5000, 0x5100, 0x5200, 0x2080, 0x6000};
    CHECK(IntroducedByUs(forwarded, module, {}));
    CHECK_FALSE(IntroducedByUs(forwarded, module, passThrough));
    CHECK(OurFrame(forwarded, module, passThrough) == -1);
    // A kill: Hook calls our dispatch callback, which calls Detour::Real (0x1900) from its own frame (0x1800).
    constexpr std::array<uintptr_t, 8> kill{0x1100, 0x1200, 0x5000, 0x5200, 0x1900, 0x1800, 0x2080, 0x6000};
    CHECK(IntroducedByUs(kill, module, passThrough));
    CHECK(OurFrame(kill, module, passThrough) == 4);
}
