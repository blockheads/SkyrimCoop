#include <BSCore/LockOrder.h>
#include <BSCore/LockOrderAttribution.h>
#include <Functions/Core.h>
#include <Functions/Havok.h>
#include <Functions/Misc.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/Frames.h>
#include <Misc/GameVM.h>
#include <utility>

namespace Hooks
{
namespace
{
Frame s_betweenFrames;
Frame s_update;

// Skyrim runs console lines beside the frame's jobs. An open console pauses it, so there are none. A session never
// pauses, so both queues run before the next frame's jobs start (docs/re/systems/console.md).
struct QueuedLines : Detour<442673> // Console::ExecuteCommand's
{
    static void Run()
    {
        Real();
    }

    static void Hook()
    {
    }
};

struct MenuLines : Detour<52952> // typed in the Console menu
{
    static void Run()
    {
        ENGINE_FUNCTION(typed, 52950);
        Real(typed());
    }

    static void Hook(TypedLines*)
    {
    }
};

struct MainLoop : Detour<36564>
{
    static short Hook(Main* apMain)
    {
        static bool s_checked = false;
        if (!std::exchange(s_checked, true))
            FunctionHookManager::GetInstance().ReportPatchedOver();
        {
            const LockOrder::FrameStretch stretch(LockOrderAttribution::kMainLoopTasks);
            s_betweenFrames();
            QueuedLines::Run();
            MenuLines::Run();
        }
        return Real(apMain);
    }
};

struct UpdateVM : Detour<53926>
{
    static int Hook(SkyrimVM* apVM, float aDelta)
    {
        // FreezeAndWait also calls this while draining a save, possibly alongside the VM job.
        if (!apVM->isFrozen)
        {
            const LockOrder::FrameStretch stretch(LockOrderAttribution::kOurUpdate);
            s_update();
        }
        return Real(apVM, aDelta);
    }
};

struct HavokStep : Detour<77851>
{
    static bool Hook(bhkWorld* apWorld, bool aUnk)
    {
        // Marks bhkWorld::Step as its own stretch (lock-order.md); holds no lock of ours across Real.
        const LockOrder::FrameStretch stretch(LockOrderAttribution::kHavokStep);
        return Real(apWorld, aUnk);
    }
};

Initializer s_frames([] {
    Install<QueuedLines>();
    Install<MenuLines>();
    Install<MainLoop>();
    Install<UpdateVM>();
    Install<HavokStep>();
    LockOrder::IgnoreFrames(EntryOf<MainLoop>());
    LockOrder::IgnoreFrames(EntryOf<UpdateVM>());
    LockOrder::IgnoreFrames(EntryOf<HavokStep>());
});
} // namespace

void RunConsoleLines()
{
    QueuedLines::Run();
}

void SetFrameCallbacks(Frame aBetweenFrames, Frame aUpdate)
{
    s_betweenFrames = aBetweenFrames;
    s_update = aUpdate;
}
} // namespace Hooks
