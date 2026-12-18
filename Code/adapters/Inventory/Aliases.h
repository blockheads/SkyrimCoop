#pragma once
#include <Values/Holdings.h>
#include <party/OwnershipTypes.h>
#include <span>

struct BGSBaseAlias;
struct ExtraDataList;
struct TESObjectREFR;
namespace Coop::Native
{
using AliasSelector = SubjectId (*)(std::span<const AliasFact>);
void SetAliasSelector(AliasSelector aSelect);
[[nodiscard]] uint32_t DropAlias(const Quantity& aStack, const DropSite& aSite);
// No aliases (or only the player's returned drop) is an engaged, zero id.
[[nodiscard]] std::optional<SubjectId> ReadAlias(const ExtraDataList& aList);
// Between frames only. Adds a displayed role's alias to a lying item's list and runs nothing else of the fill.
void BindItem(TESObjectREFR& aItem, BGSBaseAlias& aAlias);
// The item BindItem gave this alias to. This game's quest has an empty slot for it.
[[nodiscard]] TESObjectREFR* BoundItem(SubjectId aAlias);
} // namespace Coop::Native
