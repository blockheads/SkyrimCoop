#include <algorithm>
#include <cmath>
#include <scripts/DirectTypes.h>
#include <scripts/rules/Invocation.h>

namespace Coop
{
Judgement DirectTest::Judge(const ScriptView& aView, const ScriptCause& aCause) const
{
    // GetPCIsClass, Race, Sex and InFaction have equivalent functions on a reference.
    if (function >= 129 && function <= 132)
        return {static_cast<uint16_t>(function - 129 + 68), true};
    Judgement result{function, onPlayer};
    const auto* member = Addressed(aView, aCause);
    if (!member || (!onPlayer && !onCharacter))
        return result;
    const bool remote = member->player != aView.local;
    switch (function)
    {
    case 72: // GetIsID(Player)
        if (playerBase)
            result.value = 1.f;
        break;
    case 47: // GetItemCount
    case 48: // GetGold
    {
        const ItemId item = function == 48 ? kGold : ItemId{argument};
        if (remote || (!aCause.personal && (item == kGold || watch.quest)))
            if (const auto quantity = ScriptQuantity(aView, aCause, item, watch))
                result.value = static_cast<float>(*quantity);
        break;
    }
    case 14: // GetActorValue(Speechcraft)
    case 277: // GetBaseActorValue
        if (remote && member->level && argument == 17)
            result.value = member->speech;
        break;
    case 80: // GetLevel
        if (remote && member->level)
            result.value = static_cast<float>(member->level);
        break;
    case 448: // HasPerk
        if (remote && member->level && argument)
            result.value = member->perks.contains(argument) ? 1.f : 0.f;
        break;
    default: break;
    }
    return result;
}

bool DirectTest::CanPay(const ScriptView& aView, uint32_t aBounty)
{
    return aView.balances && aView.balances->gold >= aBounty;
}

bool DirectTest::Passes(float aValue, uint8_t aOp, float aComparison)
{
    switch (aOp)
    {
    case 0: return aValue == aComparison;
    case 1: return aValue != aComparison;
    case 2: return aValue > aComparison;
    case 3: return aValue >= aComparison;
    case 4: return aValue < aComparison;
    case 5: return aValue <= aComparison;
    default: return false;
    }
}

float SpeechCheck::Strength(float aCurve) const
{
    return std::pow(std::max((speech - npcSpeech) * 0.01f, -1.f) + 1.f, aCurve) * level;
}

float SpeechCheck::Bribe(float aMorality, float aMoralityMult, float aNpcMult, float aSpeechMult, float aCurve,
                         float aScale) const
{
    const float base = npcLevel * aNpcMult + level - (speech - npcSpeech - 100.f) * aSpeechMult;
    return std::pow(base, aCurve) * (aScale * (aMorality * aMoralityMult + 1.f));
}

int32_t SpeechCheck::Cost(float aAmount)
{
    if (!std::isfinite(aAmount) || aAmount >= static_cast<float>(INT32_MAX))
        return INT32_MAX;
    return static_cast<int32_t>(std::max(0.f, aAmount));
}
} // namespace Coop
