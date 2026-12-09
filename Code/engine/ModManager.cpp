#include <TES.h>

#include <Actor.h>
#include <SaveLoad.h>
#include <TESObjectREFR.h>

#include <atomic>
#include <VersionDb.h>
#include <ScopedSet.h>
#include <Functions/References.h>

ModManager* ModManager::Get() noexcept
{
    POINTER_SKYRIMSE(ModManager*, modManager, 400269);

    return *modManager.Get();
}

uint32_t Mod::GetFormId(uint32_t aBaseId) const noexcept
{
    if (IsLite())
    {
        aBaseId &= 0xFFF;
        aBaseId |= 0xFE000000;
        aBaseId |= uint32_t(liteId) << 12;
    }
    else
    {
        aBaseId &= 0xFFFFFF;
        aBaseId |= uint32_t(standardId) << 24;
    }

    return aBaseId;
}

Mod* ModManager::GetByName(const char* acpName) const noexcept
{
    auto pEntry = &mods.entry;

    while (pEntry && pEntry->data)
    {
        if (_stricmp(acpName, pEntry->data->filename) == 0)
            return pEntry->data;

        pEntry = pEntry->next;
    }

    return nullptr;
}
