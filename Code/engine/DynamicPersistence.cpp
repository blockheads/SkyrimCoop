#include <DynamicPersistence.h>

#include <VersionDb.h>

BGSDynamicPersistenceManager* BGSDynamicPersistenceManager::Get() noexcept
{
    POINTER_SKYRIMSE(BGSDynamicPersistenceManager*, s_manager, 400326);
    return *s_manager.Get();
}

bool BGSDynamicPersistenceManager::Promote(TESObjectREFR* apRef, TESForm* apOwner) noexcept
{
    using TPromote = bool(BGSDynamicPersistenceManager*, TESObjectREFR*, TESForm*);
    POINTER_SKYRIMSE(TPromote, s_promote, 15330);
    return s_promote(this, apRef, apOwner);
}

bool BGSDynamicPersistenceManager::Demote(TESObjectREFR* apRef, TESForm* apOwner) noexcept
{
    using TDemote = bool(BGSDynamicPersistenceManager*, TESObjectREFR*, TESForm*, bool);
    POINTER_SKYRIMSE(TDemote, s_demote, 15331);
    return s_demote(this, apRef, apOwner, true);
}
