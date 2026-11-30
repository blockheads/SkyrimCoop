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
#include <VersionDb.h>
#endif

extern std::unique_ptr<Plugin> g_plugin;


struct Main;
using TVMUpdate = int(SkyrimVM*, float);
using TMainLoop = short(Main*);
using TVMDestructor = uintptr_t(void*);

static TVMUpdate* VMUpdate = nullptr;
static TMainLoop* MainLoop = nullptr;
static TVMDestructor* VMDestructor = nullptr;
// The VM's update ran since the last main loop tick (it does not at the main menu).
static std::atomic<bool> s_vmUpdated{false};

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

int HookVMUpdate(SkyrimVM* apThis, float a2)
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

    return VMUpdate(apThis, a2);
}

short HookMainLoop(Main* apThis)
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

    return MainLoop(apThis);
}

uintptr_t HookVMDestructor(void* apThis)
{
    EMPTY_HOOK_PLACEHOLDER

    return VMDestructor(apThis);
}

static Hooks::Initializer s_mainHooks(
    []()
    {
        const HookGate cGate(__FILE__);
        HOOK_ID(53926, &VMUpdate, HookVMUpdate);
        HOOK_ID(36564, &MainLoop, HookMainLoop);
        // Every main thread stack runs through them: the engine's own lock orders there are not ours.
        LockOrder::IgnoreFrames(reinterpret_cast<const void*>(&HookMainLoop));
        LockOrder::IgnoreFrames(reinterpret_cast<const void*>(&HookVMUpdate));
        HOOK_ID(40412, &VMDestructor, HookVMDestructor);
    });

