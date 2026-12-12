#include <join/SaveWrittenEvent.h>
#include <core/MainLoopTasks.h>
#include <SaveLoadManager.h>
#include <core/World.h>

#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <Functions/Core.h>

namespace
{
// BSWin32SaveDataSystemUtility's write of a save's file (109353, vfunc 0x68): on the main thread for a menu save, on
// the save thread for a quicksave or autosave. When it returns the .ess is in place under the save's name.
struct WriteSaveFile : Hooks::Detour<109353>
{
    static void* Hook(void* apUtility, BGSSaveLoadFile** appFile, void* apRequest)
    {
        // Read first: the engine frees the file once it is written.
        std::string name = appFile && *appFile && (*appFile)->fileName ? (*appFile)->fileName : "";
        void* pResult = Real(apUtility, appFile, apRequest);
        if (!name.empty())
            MainLoopTasks::Queue([cName = std::move(name)] {
                if (entt::locator<World>::has_value())
                    World::Post(SaveWrittenEvent{cName});
            });
        return pResult;
    }
};

Hooks::Initializer s_saveGameHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<WriteSaveFile>();
    });
} // namespace
