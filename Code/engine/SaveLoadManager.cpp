#include <SaveLoadManager.h>

#include <ReferenceStates.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <Interface/UI.h>
#include <TES.h>
#include <join/SaveService.h>
#include <VersionDb.h>
#include <core/World.h>
#include <HookSwitch.h>
#include <Functions/References.h>
#include <Functions/SaveLoad.h>

namespace
{
// CommonLibSSE-NG Load_Impl (35728): menu and console loads. Quickload queues its own request.
struct LoadImpl : Hooks::Detour<35728>
{
    static bool Hook(BGSSaveLoadManager* apManager, const char* apName, int32_t aDevice, uint32_t aOutputStats, bool aCheckForMods)
    {
        auto* pSaves = entt::locator<World>::has_value() ? World::Get().ctx().find<SaveService>() : nullptr;
        if (pSaves && !pSaves->OnLoadRequested(apName ? apName : ""))
        {
            // The journal has already started its loading fade; refusing must release both menus.
            if (auto* pQueue = UIMessageQueue::Get())
            {
                pQueue->AddMessage("Fader Menu", UIMessage::kForceHide, nullptr);
                pQueue->AddMessage("Journal Menu", UIMessage::kForceHide, nullptr);
            }
            return false;
        }
        return Real(apManager, apName, aDevice, aOutputStats, aCheckForMods);
    }

    // Skyrim's own load, past this hook: the party already agreed to it (BGSSaveLoadManager::Load, JoinBridge).
    static bool Plain(BGSSaveLoadManager* apManager, const char* apName, int32_t aDevice, uint32_t aOutputStats, bool aCheckForMods)
    {
        return Real(apManager, apName, aDevice, aOutputStats, aCheckForMods);
    }
};

// QuickSaveLoadHandler queues 0xD0000400 through 35769; 35772 inlines the load instead of calling 35728.
struct QueueSaveLoad : Hooks::Detour<35769>
{
    static void Hook(BGSSaveLoadManager* apManager, uint32_t aEvent)
    {
        if (aEvent == 0xD0000400)
        {
            auto* pSaves = entt::locator<World>::has_value() ? World::Get().ctx().find<SaveService>() : nullptr;
            if (pSaves && !pSaves->OnLoadRequested(apManager->QuickSaveName()))
                return;
        }
        Real(apManager, aEvent);
    }
};

// PrepareForLoad (35779), called only by Thread::LoadGame_HookTarget (35600): every load (menu, quickload, Continue,
// the party's) forgets the states remembered from the save before it.
struct PrepareForLoad : Hooks::Detour<35779>
{
    static uint64_t Hook(BGSSaveLoadManager* apManager, uint32_t aRequest)
    {
        ReferenceStates::ForgetDeferred();
        return Real(apManager, aRequest);
    }
};

Hooks::Initializer s_loadHook([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<LoadImpl>();
    Hooks::Install<QueueSaveLoad>();
    Hooks::Install<PrepareForLoad>();
});
} // namespace

BGSSaveLoadManager* BGSSaveLoadManager::Get() noexcept
{
    POINTER_SKYRIMSE(BGSSaveLoadManager*, s_singleton, 403340);
    return *s_singleton.Get();
}

bool BGSSaveLoadManager::Save(const char* apName) noexcept
{
    ENGINE_FUNCTION(s_save, 35727);
    return s_save(this, 2, 0, apName);
}

bool BGSSaveLoadManager::Load(const char* apName) noexcept
{
    // Only JoinBridge calls this: the party already authorized the transfer, so bypass the player-load hook.
    return ::LoadImpl::Plain(this, apName, -1, 0, true);
}

std::filesystem::path BGSSaveLoadManager::SaveFilePath(const char* apName) noexcept
{
    // The utility singleton (GetWin32SaveDataSystemUtility 109278); its vfunc 2 joins the save folder and the name.
    ENGINE_FUNCTION(s_getUtility, 109278);
    ENGINE_FUNCTION(s_preparePath, 109357);
    char path[0x104]{};
    void* pUtility = s_getUtility();
    if (!pUtility || s_preparePath(pUtility, apName, path, false, false) != 0)
        return {};
    return path;
}

bool BGSSaveLoadManager::IsGameModded() noexcept
{
    // TESDataHandler 441528 with the player's flag, as MakeSaveName (35749) asks it.
    ENGINE_FUNCTION(s_isGameModded, 441528);
    ModManager* pData = ModManager::Get();
    return pData && s_isGameModded(pData, true);
}

void BGSSaveLoadManager::SetCurrentCharacter(uint32_t aCharacterId, bool aModded) noexcept
{
    // The engine's {id, modded} pair (CommonLibSSE-NG currentCharacterID, currentCharacterModded).
    ENGINE_FUNCTION(s_setCurrent, 35751);
    const uint32_t cPair[2]{aCharacterId, aModded ? 1u : 0u};
    s_setCurrent(this, cPair);
}

std::string BGSSaveLoadManager::QuickSaveName() noexcept
{
    ENGINE_FUNCTION(s_entry, 35789);
    const SaveEntry* cpEntry = s_entry(this, &currentCharacterId);
    const char* cpName = cpEntry ? cpEntry->lastQuicksave.AsAscii() : nullptr;
    return cpName ? cpName : "";
}
