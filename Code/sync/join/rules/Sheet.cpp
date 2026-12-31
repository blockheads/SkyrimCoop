#include <algorithm>
#include <cmath>
#include <core/rules/Number.h>
#include <core/rules/Text.h>
#include <join/rules/Personal.h>
#include <join/rules/Sheet.h>
#include <ranges>

namespace Coop
{
namespace
{
bool ValidLooks(const CharacterSheet& aSheet)
{
    return !aSheet.name.empty() && ValidText(aSheet.name, 255) && !aSheet.base.empty() &&
           aSheet.base.size() <= (1U << 20) && Nonnegative(aSheet.weight) && aSheet.weight <= 100 &&
           aSheet.tints.size() <= 256 && std::ranges::all_of(aSheet.tints, [](const Tints::Entry& aTint) {
               return std::isfinite(aTint.Alpha) && ValidText(aTint.Name);
           });
}

// Actor values by index: skills 6 to 23, health, magicka and stamina 24 to 26, carry weight 32, dragon souls 133.
bool ValidNumbers(const CharacterSheet& aSheet)
{
    return aSheet.level && Nonnegative(aSheet.experience) && Nonnegative(aSheet.threshold) &&
           std::ranges::all_of(aSheet.skills,
                               [](const Skill& aSkill) {
                                   return Nonnegative(aSkill.level) && Nonnegative(aSkill.experience) &&
                                          Nonnegative(aSkill.threshold);
                               }) &&
           std::ranges::all_of(aSheet.values,
                               [](const auto& aRow) {
                                   const auto [id, amount] = aRow;
                                   return ((id >= 6 && id <= 26) || id == 32 || id == 133) && std::isfinite(amount);
                               }) &&
           std::ranges::all_of(aSheet.permanent, [](const auto& aRow) {
               const auto [id, amount] = aRow;
               return ((id >= 24 && id <= 26) || id == 32) && std::isfinite(amount);
           });
}

bool ValidKnowledge(const CharacterSheet& aSheet)
{
    const auto known = [](const auto& aForms) { return std::ranges::all_of(aForms, IsFileForm<uint32_t>); };
    return known(aSheet.spells) && known(aSheet.words) && known(aSheet.enchantments) &&
           known(std::views::keys(aSheet.perks)) && known(std::views::keys(aSheet.ingredients)) &&
           known(std::views::keys(aSheet.books)) && aSheet.books.size() <= UINT16_MAX &&
           std::ranges::all_of(std::views::values(aSheet.books),
                               [](const BookKnowledge& aBook) { return aBook.read || aBook.teachesSkill; });
}
} // namespace

bool ValidSheet(const CharacterSheet& aSheet)
{
    return ValidLooks(aSheet) && ValidNumbers(aSheet) && ValidKnowledge(aSheet) && Personal::Valid(aSheet.personal);
}
} // namespace Coop
