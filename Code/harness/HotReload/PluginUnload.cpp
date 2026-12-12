#include <Play/Online.h>
#include <Play/Runtime.h>
#include <Play/Storage.h>
#include <Plugin.h>
#include <PluginPaths.h>
#include <Startup.h>
#include <TestHarness/TestHarness.h>
#include <hotreload/Exports.h>

#include <Hooks/FunctionHook.h>
#include <SkseRipAllocator.h>
#include <VersionDb.h>
#include <core/Profile.h>

// Hot reload (scripts/coop_test.py reload), test builds only: the resident loader
// (Code/hotreload/Loader.cpp) calls these to swap this DLL inside a running game. Unload runs on
// the main thread from the loader's own main-loop hook, so none of our frames are on that stack;
// the loader then waits until no other thread is inside our code before FreeLibrary.

// The resident loader runs the client from a copy outside Plugins.
extern "C" void SkyrimCoop_SetPluginDirectory(const wchar_t* apDirectory)
{
    PluginPaths::SetDirectory(apDirectory);
}

// The rewrite keeps co-op state outside Skyrim's actors. Refuse swaps from an extended layout.
extern "C" uint32_t SkyrimCoop_ExtensionLayout()
{
    return 1;
}

// The engine's main loop, which the loader hooks on top of ours.
extern "C" void* SkyrimCoop_MainLoopAddress()
{
    POINTER_SKYRIMSE(void, s_mainLoop, 36564);
    return s_mainLoop.GetPtr();
}

extern "C" bool SkyrimCoop_Unload()
{
    spdlog::info("Hot reload: unloading the plugin");
    if (!Coop::Runtime::Saves().Idle() || !TestHarness::Shutdown() || !Coop::Runtime::StopOnline() ||
        !Coop::Runtime::FinishNativeJobs())
        return false;
    Coop::CoSave::Detach();
    Coop::Runtime::Stop();

    // Nothing in the game may point into this DLL afterwards.
    Hooks::FunctionHookManager::GetInstance().RemoveAllHooks();
    Hooks::RestorePatches();
    Hooks::RunUnloadCallbacks();
    CoopSkse::HandOffJit(); // Only the patches just restored branched into it.
    Profile::Stop();        // its threads run our code

    // Our threads: the hang watchdog (crash handler), spdlog's flusher.
    g_plugin.reset();
    spdlog::info("Hot reload: unloaded");
    spdlog::shutdown();
    return true;
}
