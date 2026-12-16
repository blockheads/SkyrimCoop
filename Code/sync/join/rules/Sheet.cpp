#include <algorithm>
#include <cmath>
#include <join/rules/Personal.h>
#include <join/rules/Sheet.h>

namespace Coop
{
namespace
{
bool PluginForm(uint32_t aId)
{
    return aId && (aId >> 24) != 0xff;
}

bool Nonnegative(float aNumber)
{
    return std::isfinite(aNumber) && aNumber >= 0;
}
} // namespace

bool ValidSheet(const CharacterSheet& aSheet)
{
    if (!aSheet.level || aSheet.name.empty() || aSheet.name.size() > 255 ||
        aSheet.name.find('\0') != std::string::npos || aSheet.base.empty() || aSheet.base.size() > (1U << 20) ||
        !Nonnegative(aSheet.weight) || aSheet.weight > 100 || !Nonnegative(aSheet.experience) ||
        !Nonnegative(aSheet.threshold) || aSheet.tints.size() > 256)
        return false;
    for (const auto& tint : aSheet.tints)
        if (!std::isfinite(tint.Alpha) || tint.Name.find('\0') != std::string::npos)
            return false;
    for (const auto& skill : aSheet.skills)
        if (!Nonnegative(skill.level) || !Nonnegative(skill.experience) || !Nonnegative(skill.threshold))
            return false;
    for (const auto& [id, amount] : aSheet.values)
        if (!((id >= 6 && id <= 26) || id == 32 || id == 133) || !std::isfinite(amount))
            return false;
    for (const auto& [id, amount] : aSheet.permanent)
        if (!((id >= 24 && id <= 26) || id == 32) || !std::isfinite(amount))
            return false;
    for (const auto& [form, rank] : aSheet.perks)
        if (!PluginForm(form))
            return false;
    if (aSheet.books.size() > UINT16_MAX)
        return false;
    for (const auto& [form, book] : aSheet.books)
        if (!PluginForm(form) || (!book.read && !book.teachesSkill))
            return false;
    for (const auto& [form, knowledge] : aSheet.ingredients)
        if (!PluginForm(form))
            return false;
    return std::ranges::all_of(aSheet.spells, PluginForm) && std::ranges::all_of(aSheet.words, PluginForm) &&
           std::ranges::all_of(aSheet.enchantments, PluginForm) && Personal::Valid(aSheet.personal);
}
} // namespace Coop
