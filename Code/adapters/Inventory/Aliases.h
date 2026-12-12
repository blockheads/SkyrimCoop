#pragma once
#include <Values/Holdings.h>
#include <party/OwnershipTypes.h>
#include <span>

struct ExtraDataList;
namespace Coop::Native
{
using AliasSelector = SubjectId (*)(std::span<const AliasFact>);
void SetAliasSelector(AliasSelector aSelect);
// The holder interception can pass through this particular 16059 move without forwarding it again.
[[nodiscard]] bool MovingAlias(uint32_t aSource, uint32_t aTarget, uint32_t aBase);
[[nodiscard]] uint32_t DropAlias(const Quantity& aStack, const DropSite& aSite);
// No aliases (or only the player's returned drop) is an engaged, zero id.
[[nodiscard]] std::optional<SubjectId> ReadAlias(const ExtraDataList& aList);
} // namespace Coop::Native
