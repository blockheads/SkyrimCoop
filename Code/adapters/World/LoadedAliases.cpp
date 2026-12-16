#include <ExtraData/ExtraAliasInstanceArray.h>
#include <ExtraData/ExtraDataList.h>
#include <SaveLoad.h>
#include <adapters/World/LoadedAliases.h>
#include <common/AliasArrayWalks.h>

namespace Coop::Native
{
namespace
{
thread_local AliasArrayWalks<ExtraAliasInstanceArray, ExtraDataList> s_walks;

ExtraAliasInstanceArray* Aliases(const ExtraDataList& aList)
{
    return static_cast<ExtraAliasInstanceArray*>(aList.GetByTypeUnlocked(ExtraDataType::AliasInstanceArray));
}
} // namespace

// 12728 reads the count and unlocks the array after removing its final stale
// entry. Finish the deferred part of 12047 only once that reader has returned.
void FinishAliases(ExtraAliasInstanceArray* apArray, void* apReference, Engine::SignatureOf<12728>* apFinish)
{
    auto* list = s_walks.Visit(apArray, [&] { apFinish(apArray, apReference); });
    if (!list)
        return;
    const BSWriteLockGuard guard(list->lock);
    if (Aliases(*list) != apArray || apArray->aliases.length)
        return;
    const auto* save = BGSSaveLoadGame::Get();
    if (!save || !(save->globalFlags & BGSSaveLoadGame::kSaveGameLoading))
        list->RemoveByType(ExtraDataType::AliasInstanceArray);
}

bool RemoveLoadedAlias(ExtraDataList* apList, void* apAlias)
{
    if (!apList || !s_walks.Active())
        return false;
    const BSWriteLockGuard guard(apList->lock);
    auto* array = Aliases(*apList);
    if (!array || !s_walks.Defer(array, apList))
        return false;
    ENGINE_FUNCTION(remove, 12719);
    remove(array, apAlias);
    return true;
}
} // namespace Coop::Native
