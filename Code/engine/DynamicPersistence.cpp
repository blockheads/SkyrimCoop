#include <DynamicPersistence.h>

#include <VersionDb.h>
#include <Functions/SaveLoad.h>

BGSDynamicPersistenceManager* BGSDynamicPersistenceManager::Get() noexcept
{
    POINTER_SKYRIMSE(BGSDynamicPersistenceManager*, s_manager, 400326);
    return *s_manager.Get();
}

bool BGSDynamicPersistenceManager::Promote(TESObjectREFR* apRef, TESForm* apOwner) noexcept
{
    ENGINE_FUNCTION(s_promote, 15330);
    return s_promote(this, apRef, apOwner);
}

bool BGSDynamicPersistenceManager::Demote(TESObjectREFR* apRef, TESForm* apOwner) noexcept
{
    ENGINE_FUNCTION(s_demote, 15331);
    return s_demote(this, apRef, apOwner, true);
}
