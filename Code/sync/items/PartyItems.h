#pragma once

#include <Structs/Inventory.h>

#include <cstdint>
#include <string>
#include <string_view>

// Party items (docs/re/systems/inventory-changes.md, "Party items"): a stack a quest alias holds is the party's, held by
// the host's player and mirrored on every other player as "[Q] <name>"; a key or the story's gift is copied, every
// player getting its own. Pure rules, checked by UnitTests.
namespace PartyItems
{
inline constexpr std::string_view cTag = "[Q] ";
inline constexpr uint8_t cKeyFormType = 45; // KEYM (FormType::KeyMaster)
inline constexpr uint32_t cGold = 0xF;       // Gold001: the party's purse holds it (party-purse.md), never a party item

// A stack the party owns: tagged, or a quest item (its holder's, tagged in place unless an alias names it).
[[nodiscard]] inline bool IsParty(const Inventory::Entry& acItem) noexcept
{
    return acItem.IsQuestItem || acItem.ExtraName.starts_with(cTag);
}

// What an item arriving in a player's inventory is: the finder's own, copied to every player (a key, the story's gift),
// or the party's (a stack a quest alias holds). Gold is the purse's.
enum class Arrival : uint8_t
{
    Own,
    Copy,
    Party
};
[[nodiscard]] inline Arrival KindOf(uint32_t aFormId, uint8_t aFormType, bool aQuestItem, bool aStoryGiven, bool aAliasHeld) noexcept
{
    if (aFormId == cGold)
        return Arrival::Own;
    if (aQuestItem || aAliasHeld)
        return Arrival::Party;
    return aFormType == cKeyFormType || aStoryGiven ? Arrival::Copy : Arrival::Own;
}
[[nodiscard]] inline bool ArrivesAsParty(uint32_t aFormId, uint8_t aFormType, bool aQuestItem, bool aStoryGiven, bool aAliasHeld) noexcept
{
    return KindOf(aFormId, aFormType, aQuestItem, aStoryGiven, aAliasHeld) == Arrival::Party;
}

// The name a party copy came from: its tag taken off (the form's own name: empty).
[[nodiscard]] inline std::string Untagged(std::string_view aTagged, std::string_view aFormName = {})
{
    if (!aTagged.starts_with(cTag))
        return std::string(aTagged);
    const std::string_view cName = aTagged.substr(cTag.size());
    return cName == aFormName ? std::string() : std::string(cName);
}

// A carried stack is that party item: the same base, name ("[Q] <name>") and improvements (tempering, enchantment), not
// what each copy's own use changes (charge, poison); for a party quest item, also the engine's quest stack (its
// alias's name), which only its holder carries.
[[nodiscard]] inline bool SameStack(const Inventory::Entry& acParty, const Inventory::Entry& acStack) noexcept
{
    if (acParty.BaseId != acStack.BaseId)
        return false;
    if (acStack.IsQuestItem)
        return acParty.IsQuestItem;
    return acStack.ExtraName == acParty.ExtraName && acStack.ExtraHealth == acParty.ExtraHealth &&
           acStack.IsSameEnchantment(acParty) && acStack.ExtraEnchantCharge == acParty.ExtraEnchantCharge;
}

// Its name as a party copy: "[Q] " in front of the custom name, else of the form's name.
[[nodiscard]] inline std::string Tagged(std::string_view aCustomName, std::string_view aFormName)
{
    const std::string_view cName = aCustomName.empty() ? aFormName : aCustomName;
    return cName.starts_with(cTag) ? std::string(cName) : std::string(cTag) + std::string(cName);
}
// An alias's stack the tag goes on: unnamed, or with the custom name the tag carries; never one tagged already.
[[nodiscard]] inline bool TagsAliasStack(std::string_view aName, std::string_view aTagged)
{
    return aName.empty() || (!aName.starts_with(cTag) && Tagged(aName, {}) == aTagged);
}
} // namespace PartyItems
