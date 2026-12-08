#include <Startup.h>
#include <BSCore/LockOrder.h>
#include <BSCore/LockOrderAttribution.h>
#include <HookSwitch.h>
#include "Plugin.h"
#include "CrashHandler.h"
#include "core/MainLoopTasks.h"
#include <Interface/UI.h>
#include <Misc/GameVM.h>

#include <atomic>
#include <utility>
#if COOP_TEST_HARNESS
#include "TestHarness/TestHarness.h"
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <VersionDb.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Misc.h>
#endif



struct Main;
namespace
{
// The VM's update ran since the last main loop tick (it does not at the main menu).
std::atomic<bool> s_vmUpdated{false};

// Each in its stretch of the frame for the lock checker (lock-order.md); out of line, so what they run counts as
// ours and not as the pass-through hook.
__declspec(noinline) static void UpdateInStretch()
{
    const LockOrder::FrameStretch cStretch(LockOrderAttribution::kOurUpdate);
    g_plugin->Update();
}

// Before Main::Update releases the job that runs our update.
__declspec(noinline) static void RunTasksInStretch()
{
    const LockOrder::FrameStretch cStretch(LockOrderAttribution::kMainLoopTasks);
    MainLoopTasks::Run();
}

struct VMUpdate : Hooks::Detour<53926>
{
    static int Hook(SkyrimVM* apThis, float a2)
    {
        // FreezeAndWait (54015) drains this function during a save. Services must not run
        // inside that drain, which can overlap their regular VM job.
        static bool s_loggedFirstUpdate = false;
        if (!s_loggedFirstUpdate)
        {
            s_loggedFirstUpdate = true;
            spdlog::info("Papyrus VM update: client update loop running");
        }

        s_vmUpdated = true;
        if (!apThis->isFrozen)
            UpdateInStretch();

        return Real(apThis, a2);
    }
};

struct MainLoop : Hooks::Detour<36564>
{
    static short Hook(Main* apThis)
    {
        EMPTY_HOOK_PLACEHOLDER

        CrashHandler::OnMainLoopTick();
        static bool s_pluginsLoaded = false; // every plugin's SKSEPlugin_Load has run: their call-site writes are in
        if (!std::exchange(s_pluginsLoaded, true))
            Hooks::FunctionHookManager::GetInstance().ReportPatchedOver();
    #if COOP_TEST_HARNESS
        // Every frame from boot (the VM update hook only runs in-world), so the test
        // harness sees the plugin alive at the main menu too.
        TestHarness::Poll();
    #endif
        RunTasksInStretch();
        // At the main menu the VM's update, where ours runs, does not tick: the session (a join from there) runs here.
        const UI* pUI = UI::Get();
        if (!s_vmUpdated.exchange(false) && g_plugin && pUI && pUI->GetMenuOpen("Main Menu"))
            g_plugin->Update();

        return Real(apThis);
    }
};

struct VMDestructor : Hooks::Detour<40412>
{
    static uintptr_t Hook(void* apThis)
    {
        EMPTY_HOOK_PLACEHOLDER

        return Real(apThis);
    }
};

Hooks::Initializer s_mainHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<VMUpdate>();
        Hooks::Install<MainLoop>();
        // Every main thread stack runs through them: the engine's own lock orders there are not ours.
        LockOrder::IgnoreFrames(Hooks::EntryOf<MainLoop>());
        LockOrder::IgnoreFrames(Hooks::EntryOf<VMUpdate>());
        Hooks::Install<VMDestructor>();
    });
} // namespace

