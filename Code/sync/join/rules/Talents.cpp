#include <algorithm>
#include <cstddef>
#include <join/rules/Sheet.h>
#include <join/rules/Talents.h>
#include <set>

namespace Coop
{
namespace
{
std::vector<uint32_t> Difference(std::span<const uint32_t> aLeft, std::span<const uint32_t> aRight)
{
    std::set<uint32_t> ids(aLeft.begin(), aLeft.end());
    for (const auto id : aRight)
        ids.erase(id);
    return {ids.begin(), ids.end()};
}
} // namespace

std::optional<CharacterSheet> CaptureTalents(CharacterSheet aSheet)
{
    const auto local = [](uint32_t id) { return !id || id >= 0xff000000; };
    std::erase_if(aSheet.perks, [&](const auto& row) { return local(row.first); });
    std::erase_if(aSheet.spells, local);
    std::erase_if(aSheet.words, local);
    std::erase_if(aSheet.ingredients, [&](const auto& row) { return local(row.first); });
    std::erase_if(aSheet.enchantments, local);
    if (!CanApplyTalents(aSheet))
        return {};
    return aSheet;
}

bool CanApplyTalents(const CharacterSheet& aSheet)
{
    // ValidSheet bounds the keys. Each skill, the four permanent values and the current soul count must be present.
    constexpr std::size_t permanent = 4;
    if (!ValidSheet(aSheet) || aSheet.permanent.size() != permanent ||
        aSheet.values.size() != aSheet.skills.size() + permanent + 1)
        return false;
    if (aSheet.perks.size() > UINT16_MAX || aSheet.spells.size() > UINT16_MAX || aSheet.words.size() > UINT16_MAX ||
        aSheet.ingredients.size() > UINT16_MAX || aSheet.enchantments.size() > UINT16_MAX ||
        aSheet.personal.favorites.size() > UINT16_MAX || aSheet.personal.effects.size() > UINT16_MAX ||
        aSheet.personal.cooldowns.size() > UINT16_MAX)
        return false;
    for (const auto& tint : aSheet.tints)
        if (tint.Name.size() > UINT16_MAX)
            return false;
    for (const auto& [id, rank] : aSheet.perks)
        if (!rank) // 40681 treats zero as a request to advance a rank.
            return false;
    for (const auto& [id, ingredient] : aSheet.ingredients)
        if (ingredient.effects > 0xf)
            return false;
    return true;
}

std::vector<uint32_t> MissingShouts(std::span<const uint32_t> aParty, std::span<const uint32_t> aBase)
{
    return Difference(aParty, aBase);
}

TalentChanges DecideTalents(const CharacterSheet& aCurrent, const CharacterSheet& aSelected,
                            std::span<const uint32_t> aLearnedWords)
{
    TalentChanges changes;
    // 40682 queues removal. 40681 updates a different rank in place but appends a duplicate at the same rank.
    for (const auto& [id, rank] : aCurrent.perks)
        if (!aSelected.perks.contains(id))
            changes.removePerks.push_back(id);
    for (const auto& [id, rank] : aSelected.perks)
    {
        const auto held = aCurrent.perks.find(id);
        if (held == aCurrent.perks.end() || held->second != rank)
            changes.setPerks.emplace(id, rank);
    }
    changes.removeSpells = Difference(aCurrent.spells, aSelected.spells);
    changes.addSpells = Difference(aSelected.spells, aCurrent.spells);

    // A purchased unlock travels only where the party has learned that particular word.
    const std::set<uint32_t> learned(aLearnedWords.begin(), aLearnedWords.end());
    std::vector<uint32_t> unlocked;
    for (const auto id : aSelected.words)
        if (learned.contains(id))
            unlocked.push_back(id);
    changes.lockWords = Difference(aCurrent.words, unlocked);
    changes.unlockWords = Difference(unlocked, aCurrent.words);
    return changes;
}

KnowledgeChanges DecideKnowledge(const CharacterSheet& aCurrent, const CharacterSheet& aSelected)
{
    KnowledgeChanges changes;
    for (const auto& [id, known] : aCurrent.ingredients)
        if (!aSelected.ingredients.contains(id) && known != IngredientKnowledge{})
            changes.ingredients.emplace(id, IngredientKnowledge{});
    for (const auto& [id, known] : aSelected.ingredients)
    {
        const auto held = aCurrent.ingredients.find(id);
        if (known != (held == aCurrent.ingredients.end() ? IngredientKnowledge{} : held->second))
            changes.ingredients.emplace(id, known);
    }
    changes.forgetEnchantments = Difference(aCurrent.enchantments, aSelected.enchantments);
    changes.learnEnchantments = Difference(aSelected.enchantments, aCurrent.enchantments);
    return changes;
}
} // namespace Coop
