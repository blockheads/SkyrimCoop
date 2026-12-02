#pragma once

#include <Structs/Inventory.h>

#include <cstdint>
#include <string>
#include <string_view>

// Party items (docs/design/party-items.md): keys, quest items and the story's rewards, every player carrying a copy
// named "[P] <name>". Pure rules, checked by UnitTests.
namespace PartyItems
{
inline constexpr std::string_view cTag = "[P] ";
inline constexpr uint8_t cKeyFormType = 45; // KEYM (FormType::KeyMaster)
inline constexpr uint32_t cGold = 0xF;       // Gold001: each player's own, income shared (HostPartyItems), never a party item

// A stack the party owns: tagged, or a quest item (its holder's, tagged in place unless an alias names it).
[[nodiscard]] inline bool IsParty(const Inventory::Entry& acItem) noexcept
{
    return acItem.IsQuestItem || acItem.ExtraName.starts_with(cTag);
}

// A stack a player's character record keeps (docs/re/systems/save-game.md, "As built"): not the world's (a party
// stack, a quest item or a key). Gold is each player's own.
[[nodiscard]] inline bool OwnItem(const Inventory::Entry& acItem, uint8_t aFormType) noexcept
{
    return !IsParty(acItem) && aFormType != cKeyFormType;
}

// An item arriving in a player's inventory is the party's: a key, a stack a quest alias holds (a quest object or not),
// or the story's (a quest's script). Gold is the purse's.
[[nodiscard]] inline bool ArrivesAsParty(uint32_t aFormId, uint8_t aFormType, bool aQuestItem, bool aStoryGiven, bool aAliasHeld) noexcept
{
    return aFormId != cGold && (aFormType == cKeyFormType || aQuestItem || aStoryGiven || aAliasHeld);
}

// The name a party copy came from: its tag taken off (the form's own name: empty).
[[nodiscard]] inline std::string Untagged(std::string_view aTagged, std::string_view aFormName = {})
{
    if (!aTagged.starts_with(cTag))
        return std::string(aTagged);
    const std::string_view cName = aTagged.substr(cTag.size());
    return cName == aFormName ? std::string() : std::string(cName);
}

// A carried stack is that party item: the same base, name ("[P] <name>") and improvements (tempering, enchantment), not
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

// Its name as a party copy: "[P] " in front of the custom name, else of the form's name.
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
