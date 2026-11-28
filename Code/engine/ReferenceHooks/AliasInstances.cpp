// A loaded reference's stale quest aliases: the engine frees the alias array it is still walking when the last one
// goes (docs/re/systems/form-state.md, "A stale alias on a loaded reference").
#include <BSCore/LockOrder.h>
#include <HookSwitch.h>
#include <SaveLoad.h>

#include <ExtraData/AliasArrayWalks.h>
#include <ExtraData/ExtraAliasInstanceArray.h>
#include <ExtraData/ExtraDataList.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <VersionDb.h>

namespace
{
thread_local AliasArrayWalks<ExtraDataList> s_walks;

// ExtraAliasInstanceArray::FinishLoadGame (12728): clears each alias whose quest no longer holds the reference.
using TFinishLoadGame = void(ExtraAliasInstanceArray*, void* apReference);
TFinishLoadGame* RealFinishLoadGame = nullptr;

// ExtraDataList::RemoveAliasInstance (12047): 12719 on the list's array, then frees the array if emptied.
using TRemoveAliasInstance = void(ExtraDataList*, void* apAlias);
TRemoveAliasInstance* RealRemoveAliasInstance = nullptr;

bool SaveLoading() noexcept
{
    const BGSSaveLoadGame* pSaveLoad = BGSSaveLoadGame::Get();
    return pSaveLoad && (pSaveLoad->globalFlags & BGSSaveLoadGame::kSaveGameLoading);
}

void HookFinishLoadGame(ExtraAliasInstanceArray* apArray, void* apReference)
{
    s_walks.Begin();
    RealFinishLoadGame(apArray, apReference);
    // The removal 12047 skipped, as it makes it: under the list's lock, unless a save is loading.
    for (ExtraDataList* pList : s_walks.End())
    {
        BSWriteLockGuard _(pList->lock);
        const auto* pLeft = static_cast<const ExtraAliasInstanceArray*>(pList->GetByType(ExtraDataType::AliasInstanceArray));
        if (pLeft && !pLeft->aliases.length && !SaveLoading())
            pList->RemoveByType(ExtraDataType::AliasInstanceArray);
    }
}

void HookRemoveAliasInstance(ExtraDataList* apList, void* apAlias)
{
    if (!apList || !s_walks.Defers(apList))
        return RealRemoveAliasInstance(apList, apAlias);
    using TRemoveFromArray = void(ExtraAliasInstanceArray*, void*);
    POINTER_SKYRIMSE(TRemoveFromArray, s_removeFromArray, 12719);
    BSWriteLockGuard _(apList->lock);
    if (auto* pArray = static_cast<ExtraAliasInstanceArray*>(apList->GetByType(ExtraDataType::AliasInstanceArray)))
        s_removeFromArray(pArray, apAlias);
}

Hooks::Initializer s_aliasInstanceHooks([] {
    const HookGate cGate(__FILE__);
    HOOK_ID(12728, &RealFinishLoadGame, HookFinishLoadGame);
    HOOK_ID(12047, &RealRemoveAliasInstance, HookRemoveAliasInstance);
    // The engine's own lock order (list > array, as 12047 takes them).
    LockOrder::IgnoreFrames(reinterpret_cast<const void*>(&HookFinishLoadGame));
    LockOrder::IgnoreFrames(reinterpret_cast<const void*>(&HookRemoveAliasInstance));
});
} // namespace
