#include <HotReload/Log.h>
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
#include <spdlog/sinks/dist_sink.h>

// Hot reload (scripts/coop_test.py reload), test builds only: the resident loader
// (Code/hotreload/Loader.cpp) calls these to swap this DLL inside a running game. Unload runs on
// the main thread from the loader's own main-loop hook, so none of our frames are on that stack.
// The loader keeps the old copy mapped. An engine worker can still return into an old detour.

namespace
{
std::shared_ptr<spdlog::sinks::dist_sink_mt> s_output;
}

std::shared_ptr<spdlog::logger> CoopReload::MakeLogger(spdlog::sinks_init_list aSinks)
{
    s_output = std::make_shared<spdlog::sinks::dist_sink_mt>(aSinks);
    return std::make_shared<spdlog::logger>("", s_output);
}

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

extern "C" uint32_t SkyrimCoop_MissingHooks()
{
    return Hooks::FunctionHookManager::GetInstance().MissingHooks();
}

// The engine's main loop, which the loader hooks on top of ours.
extern "C" void* SkyrimCoop_MainLoopAddress()
{
    POINTER_SKYRIMSE(void, s_mainLoop, 36564);
    return s_mainLoop.GetPtr();
}

extern "C" const char* SkyrimCoop_PrepareUnload()
{
    if (!Coop::Runtime::Saves().Idle())
        return "the current save or load";
    return TestHarness::PrepareUnload();
}

extern "C" bool SkyrimCoop_TryUnload(bool aLoaderDetached)
{
    if (!aLoaderDetached || !Hooks::FunctionHookManager::GetInstance().DisableForReload())
    {
        // PrepareUnload closed admission to new callbacks on this frame.
        Coop::Runtime::InstallOnline();
        return false;
    }

    spdlog::info("Hot reload: unloading the plugin");
    TestHarness::Shutdown();
    Coop::CoSave::Detach();
    Coop::Runtime::Stop();

    Hooks::RestorePatches();
    Hooks::RunUnloadCallbacks();
    CoopSkse::HandOffJit(); // Only the patches just restored branched into it.
    Profile::Stop();        // its threads run our code

    // CrashHandler signals the watchdog before we retire the log outputs.
    g_plugin.reset();
    spdlog::info("Hot reload: unloaded");
    // The spdlog free functions borrow the default logger without locking. Keep it
    // stable and detach the file and other destinations under the sink's write lock.
    spdlog::default_logger()->flush();
    s_output->set_sinks({});
    return true;
}
