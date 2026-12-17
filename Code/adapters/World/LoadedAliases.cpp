#include <ExtraData/ExtraAliasInstanceArray.h>
#include <ExtraData/ExtraDataList.h>
#include <SaveLoad.h>
#include <adapters/World/LoadedAliases.h>
#include <common/AliasArrayWalks.h>
#include <new>
#include <type_traits>

namespace Coop::Native
{
namespace
{
using WalkFrame = AliasArrayWalks<ExtraAliasInstanceArray, ExtraDataList>::Frame;
static_assert(sizeof(WalkFrame) <= kAliasWalkBytes && alignof(WalkFrame) <= alignof(void*));
static_assert(std::is_trivially_destructible_v<WalkFrame>);

thread_local AliasArrayWalks<ExtraAliasInstanceArray, ExtraDataList> s_walks;

ExtraAliasInstanceArray* Aliases(const ExtraDataList& aList)
{
    return static_cast<ExtraAliasInstanceArray*>(aList.GetByTypeUnlocked(ExtraDataType::AliasInstanceArray));
}
} // namespace

// 12728 reads the count and unlocks the array after removing its final stale
// entry. Finish the deferred part of 12047 only once that reader has returned.
void BeginAliases(ExtraAliasInstanceArray* apArray, void* apSlot)
{
    s_walks.Begin(*new (apSlot) WalkFrame{}, apArray);
}

void EndAliases(ExtraAliasInstanceArray* apArray, void* apSlot)
{
    auto* frame = std::launder(static_cast<WalkFrame*>(apSlot));
    auto* list = s_walks.End(*frame);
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
