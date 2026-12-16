#include <Values/CharacterSheet.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <iterator>
#include <world/rules/Variables.h>

namespace Coop
{
bool CounterIds::Learn(uint32_t aForm)
{
    if (forms.contains(aForm))
        return false;
    if (forms.size() >= kMaxPersonalCounters)
    {
        overflow = true;
        return false;
    }
    forms.insert(aForm);
    return true;
}

void CounterIds::Seed(std::span<const uint32_t> aDefaults, const std::map<uint32_t, float>& aSaved,
                      std::span<const uint32_t> aShared)
{
    // Solo callbacks may precede identification of the loaded character. Preserve the record first.
    std::set<uint32_t> early;
    early.swap(forms);
    for (const auto form : aDefaults)
        static_cast<void>(Learn(form));
    for (const auto& [form, _] : aSaved)
        static_cast<void>(Learn(form));
    for (const auto form : early)
        static_cast<void>(Learn(form));
    // Old character records included both shared perk pools.
    for (const auto form : aShared)
        forms.erase(form);
}

bool GlobalReading::Mutable() const
{
    return form && form < 0xff000000 && !constant && !calendar;
}

bool GlobalReading::Shared() const
{
    return Mutable() && !personal;
}

bool GlobalReading::Progress(bool aKnown, float aBefore) const
{
    return Mutable() && (aKnown ? Changed(aBefore) : personal);
}

bool GlobalReading::Changed(float aPrevious) const
{
    return std::bit_cast<uint32_t>(value) != std::bit_cast<uint32_t>(aPrevious);
}

bool GlobalReading::CharacterCounter(std::string_view aEditorId, bool aBeastPoints)
{
    // Seed a first join from an existing save even when no personal script has run yet.
    // Exact GLOB editor IDs. Story milestones and merchant investments can have very similar names.
    static constexpr auto counters = std::to_array<std::string_view>({
        "PlayerIsVampire", "PlayerIsWerewolf", "PlayerWerewolfShiftBackTime", "VampireFeedReady",
        "VampireDiseaseApply", "DLC1VampireFeedStartTime", "DLC1PlayerVampireShiftBackTime",
        "DLC1WerewolfFeedPoints", "DLC1VampireBloodPoints", "DLC1WerewolfNextPerk", "DLC1VampireNextPerk",
        "DLC1WerewolfTotalPerksEarned", "DLC1VampireTotalPerksEarned", "DLC1VampireLevitateStateGlobal",
        "DLC1ReflexesCount", "DLC1MistformCount", "DLC1BatsCount", "DLC1NightPower", "DLC1BloodMagic",
        "PerkAvoidDeathTimer", "PerkMasterTrader", "PerkGoldenTouch", "PerkDaedricMind", "ImperialLuck",
        "Survival_ExhaustionAttributePenaltyPercent", "Survival_HungerAttributePenaltyPercent",
        "Survival_ColdAttributePenaltyPercent", "Survival_TemperatureLevel"});
    return !aBeastPoints && std::ranges::find(counters, aEditorId) != std::end(counters);
}

std::optional<float> BeastTotal(const GlobalReading& aPool, float aDelta)
{
    if (!aPool.beastPoints || !aPool.Shared() || !std::isfinite(aDelta) || std::trunc(aDelta) != aDelta ||
        std::abs(aDelta) > 255.f)
        return {};
    const float total = aPool.value + aDelta;
    // Require an exact whole-point change. A stale second spend cannot take the pool below zero.
    if (!std::isfinite(total) || total < 0 || total - aPool.value != aDelta)
        return {};
    return total;
}

std::optional<uint16_t> GlobalTarget(std::span<const uint8_t> aCode, uint32_t aOpcode, uint32_t aOffset, bool aSkip,
                                     bool aScan)
{
    // 23329, set G followed by a signed one-based reference index.
    if (aSkip || aScan || aOpcode != 0x15 || aOffset > aCode.size() || aCode.size() - aOffset < 3 ||
        aCode[aOffset] != 'G')
        return {};
    const auto index = static_cast<uint16_t>(aCode[aOffset + 1] | (aCode[aOffset + 2] << 8));
    return index && index <= INT16_MAX ? std::optional{index} : std::nullopt;
}

bool PersonalGlobal(uint32_t aForm, bool aTable, std::span<const uint32_t> aDefaults, bool aKnown)
{
    return !aTable || aKnown || std::ranges::find(aDefaults, aForm) != aDefaults.end();
}

bool RestorableCounters(std::span<const uint32_t> aDefaults, const std::map<uint32_t, float>& aSaved)
{
    return aSaved.size() <= kMaxPersonalCounters &&
           std::ranges::all_of(aDefaults, [&](uint32_t aId) { return aSaved.contains(aId); });
}

CounterRestore RestoreCounter(const GlobalReading& aRead, float aValue)
{
    if (!aRead.Mutable() || !std::isfinite(aValue))
        return CounterRestore::Reject;
    return aRead.beastPoints ? CounterRestore::PreservePool : CounterRestore::Write;
}

GlobalEffect ObserveGlobal(uint32_t aForm, bool aPlaying, bool aScriptPersonal, bool aSoloWriter,
                           bool aPointPool, float aBefore, float aValue)
{
    const bool personal = aPlaying ? aScriptPersonal : aSoloWriter;
    if (!aPlaying && !personal)
        return {};
    if (aPointPool)
    {
        if (aPlaying && aValue != aBefore)
            return {.write = GlobalWrite{aForm, false, personal ? aValue - aBefore : 0.f}};
        return {};
    }
    return {.observe = true,
            .personal = personal,
            .write = aPlaying ? std::optional{GlobalWrite{aForm, personal}} : std::nullopt};
}

GlobalAction RouteGlobal(const GlobalWrite& aWrite, bool aHost, bool aKnown)
{
    if (aWrite.personal)
        return GlobalAction::Personal;
    if (!aHost && aWrite.beastDelta != 0)
        return GlobalAction::Points;
    return aHost || aKnown ? GlobalAction::Refresh : GlobalAction::Ignore;
}

bool AcceptBeastPoints(PlayerId aSender, const ActorFacts& aActor, const BeastPointChange& aChange)
{
    return aActor.player && aActor.alive && aActor.owner == aSender && aActor.body == aChange.player &&
           aChange.form && aChange.form < 0xff000000;
}

PointEdit ApplyBeastPoints(const std::optional<GlobalReading>& aPool, float aDelta)
{
    if (!aPool || !aPool->beastPoints || !aPool->Shared())
        return {};
    // A refused last-point spend must also repair the guest's prediction.
    return {true, BeastTotal(*aPool, aDelta)};
}

bool ReadSharedGlobal(uint32_t aForm, bool aPersonal, bool aHost)
{
    return !aPersonal && (aHost || aForm != 0);
}

bool SeedGlobal(const GlobalReading& aValue, bool aPersonal)
{
    return aValue.Shared() && !aPersonal;
}

bool ReconcileGlobal(const std::optional<GlobalReading>& aValue, const float* apRecorded, bool aHost)
{
    return aValue && aValue->Shared() && (apRecorded ? aValue->Changed(*apRecorded) : aHost);
}

bool SendWorldChange(PlayerId aHere, PlayerId aPlayer, bool aJoining)
{
    return aPlayer != aHere && !aJoining;
}
} // namespace Coop
