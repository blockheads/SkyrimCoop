#include <algorithm>
#include <cmath>
#include <functional>
#include <join/rules/Personal.h>
#include <join/rules/PortableForm.h>
#include <utility>

namespace Coop::Personal
{
namespace
{
bool PluginForm(uint32_t aForm)
{
    return aForm && aForm < 0xff000000;
}

bool Portable(const StackKey& aStack)
{
    constexpr ItemId limit{0xff000000};
    return aStack.WellFormed() && (aStack.base < limit || aStack.base == kBrewed) && aStack.owner < limit &&
           aStack.enchantment < limit && (aStack.poison < limit || aStack.poison == kBrewed) &&
           std::ranges::all_of(aStack.effects, [](const StackEffect& aEffect) { return aEffect.effect < limit; });
}

bool PortableFavorite(const Favorite& aItem)
{
    return Portable(aItem.stack) && aItem.key >= -1 && aItem.key < 8;
}

bool PortableEffect(const TimedEffect& aEffect)
{
    return PluginForm(aEffect.spell) && aEffect.index != UINT8_MAX && Running(aEffect.elapsed, aEffect.duration, false);
}

bool PortableCooldown(const std::pair<const uint32_t, float>& aPower)
{
    return PluginForm(aPower.first) && std::isfinite(aPower.second) && aPower.second >= 0;
}

bool ValidHunger(const VampireState& aVampire)
{
    if (!aVampire.stage)
        return aVampire == VampireState{};
    return aVampire.stage <= 4 && aVampire.cureRace < 0xff000000 && aVampire.days >= 0 && aVampire.days <= 3;
}

bool ValidDamage(float aDamage)
{
    return std::isfinite(aDamage) && aDamage <= 0;
}
} // namespace

std::optional<VampireState> Hunger(int32_t aStage, uint32_t aRace, float aDay, float aLast)
{
    if (!aStage)
        return VampireState{};
    if (aStage < 1 || aStage > 4 || !std::isfinite(aDay) || !std::isfinite(aLast))
        return {};
    // PlayerVampireQuestScript tests the elapsed time against one, two and three days.
    const VampireState result{static_cast<uint8_t>(aStage), aRace, std::clamp(aDay - aLast, 0.f, 3.f)};
    if (!ValidHunger(result))
        return {};
    return result;
}

FeedClock Feeding(const VampireState& aVampire, float aDay)
{
    if (!aVampire.stage)
        return {};
    return {aDay - aVampire.days, aVampire.stage < 4 ? 12.f : 0.f};
}

bool Running(float aElapsed, float aDuration, bool aDispelled)
{
    return !aDispelled && std::isfinite(aDuration) && aElapsed >= 0 && aElapsed < aDuration;
}

bool CanCarry(uint32_t aArchetype, uint32_t aCastType, uint32_t aDelivery)
{
    // Recasting invokes start scripts and may transform the actor, equip an item or summon another actor.
    // Keep self-applied stat modifiers and visual flags. Check every effect in the spell, including expired ones.
    constexpr uint32_t value = 0, dual = 5, invisible = 11, light = 12, nightEye = 14, peak = 34;
    constexpr uint32_t fireAndForget = 1, self = 0;
    return aCastType == fireAndForget && aDelivery == self &&
           (aArchetype == value || aArchetype == dual || aArchetype == invisible || aArchetype == light ||
            aArchetype == nightEye || aArchetype == peak);
}

bool FinishCast(uint32_t aCast, uint32_t aCurrent)
{
    return PluginForm(aCast) && aCurrent == aCast;
}

std::optional<PersonalState> Capture(PersonalState aSeen)
{
    std::erase_if(aSeen.favorites, std::not_fn(PortableFavorite));
    std::erase_if(aSeen.effects, std::not_fn(PortableEffect));
    std::erase_if(aSeen.cooldowns, std::not_fn(PortableCooldown));
    for (auto* slot : {&aSeen.leftSpell, &aSeen.rightSpell, &aSeen.voice})
        if (!PluginForm(*slot))
            *slot = 0;
    if (!Valid(aSeen))
        return {};
    return aSeen;
}

bool Valid(const PersonalState& aState)
{
    if (aState.favorites.size() > UINT16_MAX || aState.effects.size() > UINT16_MAX ||
        aState.cooldowns.size() > UINT16_MAX || !std::ranges::all_of(aState.damage, ValidDamage))
        return false;
    if (!std::ranges::all_of(aState.favorites, PortableFavorite) ||
        !std::ranges::all_of(aState.effects, PortableEffect) ||
        !std::ranges::all_of(aState.cooldowns, PortableCooldown))
        return false;
    for (const auto form : {aState.leftSpell, aState.rightSpell, aState.voice})
        if (form && !PluginForm(form))
            return false;
    if (!ValidHunger(aState.vampire) || aState.counters.size() > kMaxPersonalCounters)
        return false;
    for (const auto& [id, value] : aState.counters)
        if (!PluginForm(id) || (id >= 0x35 && id <= 0x3a) || !std::isfinite(value))
            return false;
    for (const auto& [type, bytes] : aState.globals)
    {
        std::vector<uint32_t> forms;
        if (!PortableForm::InspectGlobal(type, bytes, forms))
            return false;
    }
    return true;
}

PersonalState Advance(PersonalState aState, float aPlayedSeconds)
{
    if (!std::isfinite(aPlayedSeconds) || aPlayedSeconds <= 0)
        return aState;
    for (auto& effect : aState.effects)
        effect.elapsed += aPlayedSeconds;
    std::erase_if(aState.effects, [](const TimedEffect& aEffect) { return aEffect.elapsed >= aEffect.duration; });
    for (auto& [spell, seconds] : aState.cooldowns)
        seconds -= aPlayedSeconds;
    std::erase_if(aState.cooldowns, [](const auto& aPower) { return aPower.second <= 0; });
    return aState;
}

std::optional<Restore> Plan(const PersonalState& aState, const Bag& aBag, const std::array<uint32_t, 3>& aHeld)
{
    if (!Valid(aState))
        return {};
    Restore plan;
    const std::array wanted{aState.leftSpell, aState.rightSpell, aState.voice};
    for (uint32_t slot = 0; slot < wanted.size(); ++slot)
        if (aHeld[slot] && aHeld[slot] != wanted[slot])
            plan.selections.push_back({slot, 0});
    for (uint32_t slot = 0; slot < wanted.size(); ++slot)
        if (wanted[slot] && aHeld[slot] != wanted[slot])
            plan.selections.push_back({slot, wanted[slot]});

    for (const auto& item : aState.favorites)
        if (const auto found = aBag.find(item.stack); found != aBag.end() && found->second > 0)
            plan.favorites.push_back(item);

    // One cast creates every effect of that spell. Preserve the character's first-cast order.
    for (const auto& effect : aState.effects)
    {
        auto& elapsed = plan.elapsed[effect.spell];
        if (elapsed.empty())
            plan.casts.push_back(effect.spell);
        elapsed.emplace(effect.index, effect.elapsed);
    }
    return plan;
}

std::optional<float> Resume(const std::map<uint8_t, float>& aElapsed, uint8_t aIndex, float aDuration)
{
    const auto found = aElapsed.find(aIndex);
    if (found == aElapsed.end() || !Running(found->second, aDuration, false))
        return {};
    return found->second;
}

std::optional<Adjustments> AfterEffects(const PersonalState& aState, const std::array<float, 3>& aDamage,
                                        bool aFirstPerson)
{
    Adjustments result;
    for (size_t i = 0; i < aDamage.size(); ++i)
    {
        if (!ValidDamage(aState.damage[i]) || !std::isfinite(aDamage[i]))
            return {};
        result.damage[i] = aState.damage[i] - aDamage[i];
        if (!std::isfinite(result.damage[i]))
            return {};
    }
    if (aFirstPerson != aState.firstPerson)
        result.firstPerson = aState.firstPerson;
    return result;
}
} // namespace Coop::Personal
