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
    Install<MainLoop>();
    Install<UpdateVM>();
    Install<HavokStep>();
    LockOrder::IgnoreFrames(EntryOf<MainLoop>());
    LockOrder::IgnoreFrames(EntryOf<UpdateVM>());
    LockOrder::IgnoreFrames(EntryOf<HavokStep>());
});
} // namespace

void SetFrameCallbacks(Frame aBetweenFrames, Frame aUpdate)
{
    s_betweenFrames = aBetweenFrames;
    s_update = aUpdate;
}
} // namespace Hooks
