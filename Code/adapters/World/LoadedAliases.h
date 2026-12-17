#pragma once
#include <Functions/References.h>
#include <cstddef>

namespace Coop::Native
{
inline constexpr size_t kAliasWalkBytes = sizeof(void*) * 3;
void BeginAliases(ExtraAliasInstanceArray* apArray, void* apSlot);
void EndAliases(ExtraAliasInstanceArray* apArray, void* apSlot);
bool RemoveLoadedAlias(ExtraDataList* apList, void* apAlias);
} // namespace Coop::Native
