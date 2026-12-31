#include <algorithm>
#include <cmath>
#include <scripts/DirectTypes.h>
#include <scripts/rules/Invocation.h>

namespace Coop
{
bool DirectTest::Shared(uint16_t aFunction)
{
    // Relationship rank and all three bounty reads belong to Skyrim's shared player.
    return aFunction == kGetRelationshipRank || aFunction == kGetCrimeGoldViolent ||
           aFunction == kGetCrimeGoldNonviolent || aFunction == kGetCrimeGold;
}

PlayerSwap DirectTest::PlayerStandsIn(uint16_t aFunction, bool aLocalCharacter, bool aSubject, bool aTarget)
{
    // 29924 fills an empty reference parameter with the params' target, the judged character.
    if (!Shared(aFunction) || aLocalCharacter)
        return {};
    return {aSubject, aTarget};
}

Judgement DirectTest::Redirect() const
{
    if (Shared(function))
        return {function};
    // GetPCIsClass, Race, Sex and InFaction have equivalent functions on a reference.
    if (function >= kGetPCIsClass && function <= kGetPCInFaction)
        return {static_cast<uint16_t>(function - kGetPCIsClass + kGetIsClass), true};
    return {function, onPlayer};
}

Judgement DirectTest::Judge(const ScriptView& aView, const ScriptCause& aCause) const
{
    auto result = Redirect();
    const auto* member = Addressed(aView, aCause);
    if (!member || (!onPlayer && !onCharacter))
        return result;
    const bool remote = member->player != aView.local;
    switch (function)
    {
    case kGetIsID:
        if (playerBase)
            result.value = 1.f;
        break;
    case kGetItemCount:
    case kGetGold: {
        const ItemId item = function == kGetGold ? kGold : ItemId{argument};
        if (remote || (!aCause.personal && (item == kGold || watch.quest)))
            if (const auto quantity = ScriptQuantity(aView, aCause, item, watch))
                result.value = static_cast<float>(*quantity);
        break;
    }
    default:
        break;
    }
    return result;
}

std::optional<float> DirectTest::Counter(const ScriptView& aView, const ScriptCause& aCause, uint32_t aForm,
                                         ActorLife aPackage)
{
    if (aView.local != aView.host || aCause.world != aView.world || aCause.departed || !aForm)
        return {};
    const bool named = aCause.line.player != PlayerId{};
    const auto body = named ? aCause.line.character : aPackage;
    if (body == ActorLife{})
        return {};
    for (const auto& member : aView.party)
    {
        if (!member.counters || member.player == aView.local || member.body != body ||
            (named && member.player != aCause.line.player))
            continue;
        if (const auto it = member.counters->find(aForm); it != member.counters->end())
            return it->second;
    }
    return {};
}

bool DirectTest::CanPay(const ScriptView& aView, uint32_t aBounty)
{
    return aView.balances && aView.balances->gold >= aBounty;
}

bool DirectTest::Passes(float aValue, uint8_t aOp, float aComparison)
{
    switch (aOp)
    {
    case 0:
        return aValue == aComparison;
    case 1:
        return aValue != aComparison;
    case 2:
        return aValue > aComparison;
    case 3:
        return aValue >= aComparison;
    case 4:
        return aValue < aComparison;
    case 5:
        return aValue <= aComparison;
    default:
        return false;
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
