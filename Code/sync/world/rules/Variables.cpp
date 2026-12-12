#include <algorithm>
#include <bit>
#include <iterator>
#include <world/rules/Variables.h>

namespace Coop
{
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
    static constexpr std::string_view counters[]{
        "PlayerIsVampire", "PlayerIsWerewolf", "PlayerWerewolfShiftBackTime", "VampireFeedReady",
        "VampireDiseaseApply", "DLC1VampireFeedStartTime", "DLC1PlayerVampireShiftBackTime",
        "DLC1WerewolfFeedPoints", "DLC1VampireBloodPoints", "DLC1WerewolfNextPerk", "DLC1VampireNextPerk",
        "DLC1WerewolfTotalPerksEarned", "DLC1VampireTotalPerksEarned", "DLC1VampireLevitateStateGlobal",
        "DLC1ReflexesCount", "DLC1MistformCount", "DLC1BatsCount", "DLC1NightPower", "DLC1BloodMagic",
        "PerkAvoidDeathTimer", "PerkMasterTrader", "PerkGoldenTouch", "PerkDaedricMind", "ImperialLuck",
        "Survival_ExhaustionAttributePenaltyPercent", "Survival_HungerAttributePenaltyPercent",
        "Survival_ColdAttributePenaltyPercent", "Survival_TemperatureLevel"};
    return aBeastPoints || std::ranges::find(counters, aEditorId) != std::end(counters);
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
} // namespace Coop
