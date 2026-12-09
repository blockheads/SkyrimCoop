#include <SaveLoadManager.h>

#include <Interface/UI.h>
#include <TES.h>
#include <VersionDb.h>
#include <Functions/References.h>
#include <Functions/SaveLoad.h>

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

void BGSSaveLoadManager::ClearSaveList() noexcept
{
    // 35746: frees saveGameList's entries and marks the list unbuilt (+0x118).
    ENGINE_FUNCTION(s_clear, 35746);
    s_clear(this, &saveGameList);
}
