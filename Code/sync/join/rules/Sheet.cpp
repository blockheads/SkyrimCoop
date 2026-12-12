#include <algorithm>
#include <cmath>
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

bool ValidPersonalState(const PersonalState& aState)
{
    for (const auto& item : aState.favorites)
        if (!item.stack.WellFormed() || item.key < -1 || item.key >= 8)
            return false;
    for (const auto& effect : aState.effects)
        if (!PluginForm(effect.spell) || !Nonnegative(effect.elapsed) || !Nonnegative(effect.duration) ||
            effect.elapsed >= effect.duration)
            return false;
    for (const auto& [spell, seconds] : aState.cooldowns)
        if (!PluginForm(spell) || !Nonnegative(seconds))
            return false;
    for (const auto& [id, bytes] : aState.globals)
        if ((id != 0 && id != 109 && id != 110) || bytes.size() > (1U << 20))
            return false;
    for (const auto spell : {aState.leftSpell, aState.rightSpell, aState.voice})
        if (spell && !PluginForm(spell))
            return false;
    return std::ranges::all_of(aState.damage, [](float aDamage) { return std::isfinite(aDamage) && aDamage <= 0; });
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
    for (const auto& [form, knowledge] : aSheet.ingredients)
        if (!PluginForm(form))
            return false;
    return std::ranges::all_of(aSheet.spells, PluginForm) && std::ranges::all_of(aSheet.words, PluginForm) &&
           std::ranges::all_of(aSheet.enchantments, PluginForm) && ValidPersonalState(aSheet.personal);
}
} // namespace Coop
