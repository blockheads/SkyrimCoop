#pragma once

#include <cstdint>

struct TESForm;

// OnItemAdded / OnItemRemoved for this game's player's quest aliases, raised for another player's item change
// (docs/re/systems/inventory-changes.md, "A guest's items heard by the player's aliases").
namespace ItemEvents
{
// Each alias with an inventory filter that matches aItem hears it, run for aCause (rule 2); unfiltered aliases never do.
void RaiseOnPlayerAliases(TESForm* apItem, int32_t aCount, uint32_t aCause) noexcept;
} // namespace ItemEvents
