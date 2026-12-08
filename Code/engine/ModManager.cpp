#include <TES.h>
#include <WorldCalls.h>

#include <Actor.h>
#include <SaveLoad.h>
#include <TESObjectREFR.h>

#include <atomic>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <VersionDb.h>
#include <HookSwitch.h>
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

namespace
{
thread_local bool t_explosionPlaces = false;

// Explosion::Initialize (43830, vfunc 0xA2): places its BGSExplosion +0xB8 object (a hazard) through 13723.
struct ExplosionInitialize : Hooks::Detour<43830>
{
    static void Hook(void* apExplosion)
    {
        const ScopedSet cScope(t_explosionPlaces, true);
        Real(apExplosion);
    }
};

std::atomic<void (*)(uint32_t)> s_createdWatcher{nullptr};

struct SpawnNewREFR : Hooks::Detour<13723>
{
    static uint32_t& Hook(ModManager* apThis, uint32_t& aRefHandleOut, TESForm* apBaseForm, NiPoint3* apPosition, NiPoint3* apRotation, TESObjectCELL* apParentCell, TESWorldSpace* apWorldSpace, Actor* apActor, uintptr_t a9, uintptr_t a10, char aForcePersist, char a12)
    {
        uint32_t& handle = Real(apThis, aRefHandleOut, apBaseForm, apPosition, apRotation, apParentCell, apWorldSpace, apActor, a9, a10, aForcePersist, a12);
        const BGSSaveLoadGame* pSaveLoad = BGSSaveLoadGame::Get();
        if (const auto cWatcher = s_createdWatcher.load(std::memory_order_acquire); cWatcher && pSaveLoad && !pSaveLoad->IsSavingOrLoading())
            if (const TESObjectREFR* pRef = TESObjectREFR::GetByHandle(handle))
                cWatcher(pRef->formID);
        return handle;
    }

    // Skyrim's own spawn, past this hook: not reported as created (ModManager::CreateReference).
    static uint32_t& Plain(ModManager* apThis, uint32_t& aRefHandleOut, TESForm* apBaseForm, NiPoint3* apPosition, NiPoint3* apRotation, TESObjectCELL* apParentCell, TESWorldSpace* apWorldSpace, Actor* apActor, uintptr_t a9, uintptr_t a10, char aForcePersist, char a12)
    {
        return Real(apThis, aRefHandleOut, apBaseForm, apPosition, apRotation, apParentCell, apWorldSpace, apActor, a9, a10, aForcePersist, a12);
    }
};

Hooks::Initializer s_tesHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<SpawnNewREFR>();
        Hooks::Install<ExplosionInitialize>();
    });
} // namespace

uint32_t WorldCalls::CreateReference(ModManager& aManager, TESBoundObject* apBase, const NiPoint3& acPosition, const NiPoint3& acRotation,
                                     TESObjectCELL* apCell, TESWorldSpace* apWorldSpace) noexcept
{
    uint32_t handle = 0;
    NiPoint3 position = acPosition;
    NiPoint3 rotation = acRotation;
    uint32_t noRoom = 0;
    ::SpawnNewREFR::Plain(&aManager, handle, apBase, &position, &rotation, apCell, apWorldSpace, nullptr, 0, reinterpret_cast<uintptr_t>(&noRoom), static_cast<char>(0), static_cast<char>(1));
    return handle;
}

uint32_t WorldCalls::Place(ModManager& aManager, TESBoundObject* apBase, const NiPoint3& acPosition, const NiPoint3& acRotation,
                           TESObjectCELL* apCell, TESWorldSpace* apWorldSpace) noexcept
{
    uint32_t handle = 0;
    NiPoint3 position = acPosition;
    NiPoint3 rotation = acRotation;
    uint32_t noRoom = 0;
    ::SpawnNewREFR::Hook(&aManager, handle, apBase, &position, &rotation, apCell, apWorldSpace, nullptr, 0, reinterpret_cast<uintptr_t>(&noRoom), static_cast<char>(0), static_cast<char>(1));
    return handle;
}

bool WorldCalls::ExplosionPlaces() noexcept
{
    return t_explosionPlaces;
}

void WorldCalls::WatchCreated(void (*apWatcher)(uint32_t aFormId)) noexcept
{
    s_createdWatcher.store(apWatcher, std::memory_order_release);
}

uint32_t WorldCalls::Spawn(ModManager& aManager, NiPoint3& aPosition, NiPoint3& aRotation, TESObjectCELL* apParentCell, TESWorldSpace* apWorldSpace,
                           Actor* apCharacter) noexcept
{
    uint32_t refrHandle = 0;

    ::SpawnNewREFR::Plain(&aManager, refrHandle, apCharacter->baseForm, &aPosition, &aRotation, apParentCell, apWorldSpace, apCharacter, 0, 0, static_cast<char>(0), static_cast<char>(1));

    return refrHandle;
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
