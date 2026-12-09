// A loaded reference's stale quest aliases: the engine frees the alias array it is still walking when the last one
// goes (docs/re/systems/form-state.md, "A stale alias on a loaded reference").
#include <BSCore/LockOrder.h>
#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <SaveLoad.h>

#include <ExtraData/AliasArrayWalks.h>
#include <ExtraData/ExtraAliasInstanceArray.h>
#include <ExtraData/ExtraDataList.h>
#include <Functions/References.h>

namespace
{
thread_local AliasArrayWalks<ExtraDataList> s_walks;

bool SaveLoading() noexcept
{
    const BGSSaveLoadGame* pSaveLoad = BGSSaveLoadGame::Get();
    return pSaveLoad && (pSaveLoad->globalFlags & BGSSaveLoadGame::kSaveGameLoading);
}

// ExtraAliasInstanceArray::FinishLoadGame (12728): clears each alias whose quest no longer holds the reference.
struct FinishLoadGame : Hooks::Detour<12728>
{
    static void Hook(ExtraAliasInstanceArray* apArray, void* apReference)
    {
        s_walks.Begin();
        Real(apArray, apReference);
        // The removal 12047 skipped, as it makes it: under the list's lock, unless a save is loading.
        for (ExtraDataList* pList : s_walks.End())
        {
            const BSWriteLockGuard _(pList->lock);
            const auto* pLeft = static_cast<const ExtraAliasInstanceArray*>(pList->GetByType(ExtraDataType::AliasInstanceArray));
            if (pLeft && !pLeft->aliases.length && !SaveLoading())
                pList->RemoveByType(ExtraDataType::AliasInstanceArray);
        }
    }
};

// ExtraDataList::RemoveAliasInstance (12047): 12719 on the list's array, then frees the array if emptied.
struct RemoveAliasInstance : Hooks::Detour<12047>
{
    static void Hook(ExtraDataList* apList, void* apAlias)
    {
        if (!apList || !s_walks.Defers(apList))
            return Real(apList, apAlias);
        ENGINE_FUNCTION(s_removeFromArray, 12719);
        const BSWriteLockGuard _(apList->lock);
        if (auto* pArray = static_cast<ExtraAliasInstanceArray*>(apList->GetByType(ExtraDataType::AliasInstanceArray)))
            s_removeFromArray(pArray, apAlias);
    }
};

Hooks::Initializer s_aliasInstanceHooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<FinishLoadGame>();
    Hooks::Install<RemoveAliasInstance>();
    // The engine's own lock order (list > array, as 12047 takes them).
    LockOrder::IgnoreFrames(Hooks::EntryOf<FinishLoadGame>());
    LockOrder::IgnoreFrames(Hooks::EntryOf<RemoveAliasInstance>());
});
} // namespace
