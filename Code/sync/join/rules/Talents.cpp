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
    std::erase_if(aSheet.books, [&](const auto& row) { return local(row.first); });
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

TalentObservation ObserveTalents(const TalentChanges& aIssued, const CharacterSheet& aCurrent, uint32_t aFrames)
{
    // 40682 and 38717 can leave the old entries visible after returning. A long load frame is still one frame.
    constexpr uint32_t kWaitFrames = 120;
    const auto pending = aFrames < kWaitFrames ? TalentStatus::Waiting : TalentStatus::Failed;
    for (const auto id : aIssued.removePerks)
        if (aCurrent.perks.contains(id))
            return {pending, id, "removing perk"};
    for (const auto& [id, rank] : aIssued.setPerks)
    {
        const auto entry = aCurrent.perks.find(id);
        if (entry == aCurrent.perks.end() || entry->second != rank)
            return {pending, id, "setting perk rank for"};
    }
    if (aIssued.removeSpells.empty() && aIssued.addSpells.empty())
        return {};
    const std::set<uint32_t> spells(aCurrent.spells.begin(), aCurrent.spells.end());
    for (const auto id : aIssued.removeSpells)
        if (spells.contains(id))
            return {pending, id, "removing spell"};
    for (const auto id : aIssued.addSpells)
        if (!spells.contains(id))
            return {pending, id, "adding spell"};
    return {};
}

KnowledgeChanges DecideKnowledge(const CharacterSheet& aCurrent, const CharacterSheet& aSelected)
{
    KnowledgeChanges changes;
    const auto replace = []<class T>(const std::map<uint32_t, T>& current, const std::map<uint32_t, T>& selected,
                                     std::map<uint32_t, T>& edits) {
        for (const auto& [id, known] : current)
            if (!selected.contains(id) && known != T{})
                edits.emplace(id, T{});
        for (const auto& [id, known] : selected)
        {
            const auto held = current.find(id);
            if (known != (held == current.end() ? T{} : held->second))
                edits.emplace(id, known);
        }
    };
    replace(aCurrent.ingredients, aSelected.ingredients, changes.ingredients);
    replace(aCurrent.books, aSelected.books, changes.books);
    changes.forgetEnchantments = Difference(aCurrent.enchantments, aSelected.enchantments);
    changes.learnEnchantments = Difference(aSelected.enchantments, aCurrent.enchantments);
    return changes;
}
} // namespace Coop
