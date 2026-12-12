#pragma once
#include <Values/ScriptActions.h>

struct TESForm;

namespace Coop::Native
{
[[nodiscard]] WatchedItem PlayerFilter(uint32_t aQuest, TESForm* apItem);
void NotifyPlayerAliases(ItemId aItem, int32_t aChange);
} // namespace Coop::Native
