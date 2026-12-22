#include <hooks/BSCore/LockOrderAttribution.h>
#include <catch2/catch.hpp>

#include <array>
#include <initializer_list>
#include <span>

namespace
{
using LockOrderAttribution::Forward;
using LockOrderAttribution::Frame;

// Our DLL is 0x1000 to 0x3000. The checker's own frame is always innermost.
constexpr LockOrderAttribution::Range kOurs{0x1000, 0x3000};
constexpr Frame kChecker{0x1110, 0x1100}, kLocks{0x5010, 0x5000};
constexpr Frame kTravel{0x6010, 0x6000}, kMainLoop{0x7010, 0x7000}; // engine functions
constexpr Frame kTravelHook{0x2010, 0x2000}, kLoopHook{0x2110, 0x2100}, kService{0x1810, 0x1800};
constexpr std::array kForwards{Forward{0x2000, 0x6000}, Forward{0x2100, 0x7000}};

int OurFrameOf(std::initializer_list<Frame> aFrames)
{
    return LockOrderAttribution::OurFrame(std::span(aFrames.begin(), aFrames.size()), kOurs, kForwards);
}
} // namespace

TEST_CASE("A call the engine made through our hook is the engine's own", "[locks]")
{
    CHECK(OurFrameOf({kChecker, kLocks, kTravel, kTravelHook, kMainLoop, kLoopHook}) == -1);
    // Our callback may sit between the hook and the engine's function.
    CHECK(OurFrameOf({kChecker, kLocks, kTravel, kService, kTravelHook, kMainLoop}) == -1);
    CHECK(OurFrameOf({kChecker, kLocks, kMainLoop}) == -1);
}

TEST_CASE("Engine work our code started is ours and names its frame", "[locks]")
{
    // The hook's callback called another engine function than the hook's own.
    CHECK(OurFrameOf({kChecker, kLocks, kService, kTravelHook, kMainLoop}) == 2);
    CHECK(OurFrameOf({kChecker, kLocks, kMainLoop, kService, kTravelHook, kMainLoop}) == 3);
    // The outermost frame of ours is no hook, or another function's.
    CHECK(OurFrameOf({kChecker, kLocks, kTravel, kTravelHook, kService, kMainLoop}) == 3);
    CHECK(OurFrameOf({kChecker, kLocks, kTravel, kLoopHook}) == 3);
    // A forwarded call inside does not clear our service further out.
    CHECK(OurFrameOf({kChecker, kLocks, kTravel, kTravelHook, kMainLoop, kService}) == 5);
}

TEST_CASE("A chained unwind entry leads to its function's first", "[locks]")
{
    // UNWIND_INFO: version and flags, prolog size, code count, frame register, then the codes in pairs.
    alignas(4) constexpr uint8_t first[]{0x01, 0, 0, 0};
    alignas(4) constexpr uint8_t chained[4 + 4 + 12]{0x21, 0, 1, 0};
    CHECK(LockOrderAttribution::ChainedEntry(first) == nullptr);
    CHECK(LockOrderAttribution::ChainedEntry(chained) == chained + 8);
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
