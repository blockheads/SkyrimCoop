#include <join/SaveWrittenEvent.h>
#include <join/SaveService.h>
#include <core/MainLoopTasks.h>
#include <SaveLoadManager.h>
#include <core/World.h>

#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <Functions/Core.h>
#include <Functions/SaveLoad.h>

// Every save goes through BGSSaveLoadManager::Save_Impl (35727): menu and console saves (device 2),
// quicksaves (4), the engine's autosaves (3, 5). Its callers ignore the result (docs/re/systems/save-game.md).
namespace
{
struct SaveImpl : Hooks::Detour<35727>
{
    static bool Hook(BGSSaveLoadManager* apManager, int32_t aDevice, uint32_t aOutputStats, const char* apName)
    {
        auto* pSaves = entt::locator<World>::has_value() ? World::Get().ctx().find<SaveService>() : nullptr;
        if (pSaves && !pSaves->OnSaveRequested(aDevice == 3 || aDevice == 5))
            return false;
        if (pSaves && aDevice == 2)
        {
            const bool cNamed = apName != nullptr;
            const std::string cName = apName ? apName : "";
            // Console::RunQueuedCommands runs after the VM job starts. Device 2 must save between frames.
            return MainLoopTasks::RunOrQueue([aDevice, aOutputStats, cNamed, cName] {
                const auto* pCurrentSaves = entt::locator<World>::has_value() ? World::Get().ctx().find<SaveService>() : nullptr;
                auto* pManager = BGSSaveLoadManager::Get();
                return pCurrentSaves && pCurrentSaves->MaySave() && pManager &&
                       Real(pManager, aDevice, aOutputStats, cNamed ? cName.c_str() : nullptr);
            });
        }
        return Real(apManager, aDevice, aOutputStats, apName);
    }
};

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
        Hooks::Install<SaveImpl>();
        Hooks::Install<WriteSaveFile>();
    });
} // namespace
