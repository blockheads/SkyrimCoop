#include <algorithm>
#include <bit>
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

bool ValidField(const ScriptField& aField)
{
    const auto name = [](const std::string& text) {
        return !text.empty() && text.size() <= 128 && text.find('\0') == std::string::npos;
    };
    if (!name(aField.script) || !name(aField.name))
        return false;
    switch (aField.kind)
    {
    case FieldKind::Boolean: return aField.bits <= 1;
    case FieldKind::Integer: return true;
    case FieldKind::Float:
    case FieldKind::ElapsedDays: return std::isfinite(std::bit_cast<float>(aField.bits));
    case FieldKind::Race: return aField.bits < 0xff000000;
    default: return false;
    }
}

bool SameSlot(const ScriptField& aLeft, const ScriptField& aRight)
{
    return aLeft.script == aRight.script && aLeft.name == aRight.name;
}

bool ValidQuest(const std::pair<const uint32_t, PersonalQuest>& aQuest)
{
    const auto& [id, quest] = aQuest;
    if (!PluginForm(id) || quest.fields.size() > kMaxScriptFields ||
        (!quest.clocksKnown && (quest.real.ticks || quest.game.ticks)) ||
        (quest.real.once && !quest.real.ticks) || (quest.game.once && !quest.game.ticks) ||
        quest.real.ticks > 86400000 || quest.game.ticks > INT32_MAX)
        return false;
    for (auto it = quest.fields.begin(); it != quest.fields.end(); ++it)
        if (!ValidField(*it) || std::any_of(quest.fields.begin(), it, [&](const auto& field) {
                return SameSlot(*it, field);
            }))
            return false;
    return true;
}
} // namespace

bool ValidDamage(float aDamage)
{
    return std::isfinite(aDamage) && aDamage <= 0;
}

ScriptTimer Timer(UpdateTicks aEntry, uint32_t aNow)
{
    if (!aEntry.once)
        return {aEntry.interval, false};
    const uint32_t left = aEntry.due - aNow;
    return {left == 0 || left > INT32_MAX ? 1u : left, true};
}

bool StoreField(ScriptField& aField, float aDay, std::string_view aDeclaredBy)
{
    // The VM gives no unit for a float. Check the declaring class even for an inherited property.
    const auto type = aDeclaredBy.empty() ? std::string_view(aField.script) : aDeclaredBy;
    const bool days = type == "playervampirequestscript" && aField.name == "::lastfeedtime_var";
    const bool hours = type == "survival_needbase" && aField.name == "::lasttimeingamehours_var";
    if (aField.kind == FieldKind::Float && (days || hours))
    {
        aField.kind = FieldKind::ElapsedDays;
        const float stamp = std::bit_cast<float>(aField.bits);
        aField.bits = std::bit_cast<uint32_t>(aDay - (hours ? stamp / 24.f : stamp));
    }
    return ValidField(aField);
}

std::optional<uint32_t> LoadField(const ScriptField& aSaved, const ScriptField& aHere, float aDay)
{
    if (!SameSlot(aHere, aSaved) || aSaved.kind != aHere.kind || !ValidField(aSaved))
        return {};
    if (aSaved.kind != FieldKind::ElapsedDays)
        return aSaved.bits;
    float local = aDay - std::bit_cast<float>(aSaved.bits);
    if (aHere.name == "::lasttimeingamehours_var")
        local *= 24.f;
    if (!std::isfinite(local))
        return {};
    return std::bit_cast<uint32_t>(local);
}

bool StoreQuest(QuestStates& aStates, uint32_t aId, PersonalQuest&& aQuest)
{
    if (aStates.size() >= kMaxPersonalQuests)
        return false;
    const auto [it, added] = aStates.try_emplace(aId, std::move(aQuest));
    if (!added)
        return false;
    if (ValidQuest(*it))
        return true;
    aStates.erase(it);
    return false;
}

FieldResult ApplyScriptFields(QuestStates* apStates, const ScriptUpdates& aUpdates, bool aPresent, bool aSettled)
{
    using enum FieldResult;
    if (!aPresent || aUpdates.empty() || aUpdates.size() > kMaxPersonalQuests)
        return Invalid;
    for (auto it = aUpdates.begin(); it != aUpdates.end(); ++it)
    {
        if (!PluginForm(it->quest) || it->fields.empty() || it->fields.size() > kMaxScriptFields ||
            std::any_of(aUpdates.begin(), it, [&](const auto& old) { return old.quest == it->quest; }))
            return Invalid;
        for (auto row = it->fields.begin(); row != it->fields.end(); ++row)
            if (row->kind == FieldKind::ElapsedDays || !ValidField(*row) ||
                std::any_of(it->fields.begin(), row, [&](const auto& old) { return SameSlot(old, *row); }))
                return Invalid;
    }

    if (!apStates || !aSettled)
        return NeedSheet;
    std::vector<std::pair<uint32_t*, uint32_t>> writes;
    for (const auto& update : aUpdates)
    {
        const auto quest = apStates->find(update.quest);
        if (quest == apStates->end())
            return NeedSheet;
        auto& fields = quest->second.fields;
        for (const auto& row : update.fields)
        {
            const auto slot = std::ranges::find_if(fields, [&](const auto& field) { return SameSlot(field, row); });
            if (slot == fields.end() || slot->kind != row.kind)
                return NeedSheet;
            if (slot->bits != row.bits)
                writes.emplace_back(&slot->bits, row.bits);
        }
    }
    for (const auto& [slot, bits] : writes)
        *slot = bits;
    return writes.empty() ? Unchanged : Updated;
}

uint32_t UnmatchedRows(const PersonalQuest& aSaved, const PersonalQuest& aHere)
{
    uint32_t missing{};
    for (const auto& saved : aSaved.fields)
        if (std::ranges::none_of(aHere.fields, [&](const auto& here) {
                return SameSlot(saved, here) && saved.kind == here.kind;
            }))
            ++missing;
    return missing;
}

std::optional<std::vector<uint32_t>> LoadFields(const PersonalQuest& aSaved, const PersonalQuest& aHere, float aDay)
{
    if (aSaved.fields.size() != aHere.fields.size() || aHere.fields.size() > kMaxScriptFields)
        return {};
    std::array<bool, kMaxScriptFields> used{};
    std::vector<uint32_t> result;
    result.reserve(aHere.fields.size());
    for (const auto& field : aHere.fields)
    {
        const auto it = std::ranges::find_if(aSaved.fields, [&](const ScriptField& row) { return SameSlot(field, row); });
        if (it == aSaved.fields.end() || std::exchange(used[static_cast<size_t>(it - aSaved.fields.begin())], true))
            return {};
        const auto bits = LoadField(*it, field, aDay);
        if (!bits)
            return {};
        result.push_back(*bits);
    }
    return result;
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

bool CarrySpell(std::span<const SpellEffect> aEffects)
{
    // A recast starts the entire spell, including effects without a remaining timer.
    return !aEffects.empty() && std::ranges::all_of(aEffects, [](const SpellEffect& aEffect) {
        return CanCarry(aEffect.archetype, aEffect.castType, aEffect.delivery);
    });
}

bool FinishCast(uint32_t aCast, uint32_t aCurrent)
{
    return PluginForm(aCast) && aCurrent == aCast;
}

std::optional<PersonalState> Capture(PersonalState aSeen)
{
    std::erase_if(aSeen.scripts, std::not_fn(ValidQuest));
    while (aSeen.scripts.size() > kMaxPersonalQuests)
        aSeen.scripts.erase(std::prev(aSeen.scripts.end()));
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
    if (aState.scripts.size() > kMaxPersonalQuests || !std::ranges::all_of(aState.scripts, ValidQuest) ||
        aState.counters.size() > kMaxPersonalCounters)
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
    plan.effects = {EffectStep::Validate, EffectStep::Dispel, EffectStep::Recast, EffectStep::Timers};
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
