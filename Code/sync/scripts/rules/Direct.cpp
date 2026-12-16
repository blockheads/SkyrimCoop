#include <algorithm>
#include <cmath>
#include <scripts/DirectTypes.h>
#include <scripts/rules/Invocation.h>

namespace Coop
{
bool ConditionInput::Counter() const
{
    return function == 74 || global;
}

bool ConditionInput::Inspect(SpatialTest aTest) const
{
    if (DirectTest::Shared(function) && !global)
        return false;
    return line || script || event || aTest != SpatialTest::None || (Counter() && package);
}

ConditionProbe ConditionInput::Probe(const ScriptView& aView) const
{
    if (aView.local != aView.host || aView.party.empty())
        return ConditionProbe::Original;
    if (!line && (!script || script->line.player == PlayerId{}) && event)
        return ConditionProbe::Story;
    return ConditionProbe::Evaluate;
}

ConditionPlan ConditionInput::Direct(const ScriptView& aView, SpatialTest aTest, std::optional<ScriptCause> aLine,
                                      std::optional<ScriptCause> aEvent) const
{
    ConditionPlan plan;
    plan.cause = aLine.value_or(aEvent.value_or(script ? *script : ScriptCause{aView.world}));
    const bool attributed = aLine || script || aEvent;
    plan.package = !attributed && package && Counter();
    if (aTest != SpatialTest::None)
    {
        if (SpatialQuestion::Solo(aView))
            return plan;
        if (!SpatialQuestion::Party(plan.cause))
            plan.member = Addressed(aView, plan.cause);
        plan.route = !plan.member && plan.cause.personal ? ConditionRoute::Fail : ConditionRoute::Spatial;
    }
    else if (attributed)
    {
        plan.member = Addressed(aView, plan.cause);
        plan.route = plan.member ? ConditionRoute::Character : ConditionRoute::Fail;
        if (plan.member)
            plan.subject = aLine ? ConditionSubject::Topic
                          : plan.member->player == aView.local ? ConditionSubject::Player : ConditionSubject::Copy;
    }
    return plan;
}

bool ConditionPlan::Bound(PlayerId aLocal, bool aPlayer, bool aActor, std::optional<ActorKey> aKey) const
{
    return member && aPlayer && aActor && (member->player == aLocal || (member->copy && aKey == member->copy));
}

std::optional<float> CounterGlobal::Read(const ScriptView& aView, const ScriptCause& aCause,
                                         std::optional<ActorKey> aPackage) const
{
    if (constant || deleted || temporary || calendar)
        return {};
    const auto body = aPackage && aPackage->world == aView.world ? aPackage->body : ActorLife{};
    return DirectTest::Counter(aView, aCause, form, body);
}

std::optional<float> CounterGlobal::Personal(std::optional<float> aValue, bool aPointPool)
{
    // Older sheets carried the shared available perk points.
    return aPointPool ? std::nullopt : aValue;
}

std::optional<float> DirectTest::Bribe(const ScriptView& aView, const ScriptCause& aCause, int32_t aPrice) const
{
    const auto price = static_cast<float>(aPrice);
    if (function == 653)
        return price;
    if (function == 654)
        if (const auto gold = DirectTest{48, true}.Judge(aView, aCause).value)
            return *gold >= price ? 1.f : 0.f;
    return {};
}

bool DirectTest::Shared(uint16_t aFunction)
{
    // Relationship rank and all three bounty reads belong to Skyrim's shared player.
    return aFunction == 403 || aFunction == 375 || aFunction == 376 || aFunction == 459;
}

Judgement DirectTest::Redirect() const
{
    if (Shared(function))
        return {function};
    // GetPCIsClass, Race, Sex and InFaction have equivalent functions on a reference.
    if (function >= 129 && function <= 132)
        return {static_cast<uint16_t>(function - 129 + 68), true};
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

float SpeechCheck::Intimidate(float aStrength, size_t aConfidence, const std::array<float, 5>& aFactors) const
{
    const auto index = std::min(aConfidence, aFactors.size() - 1);
    return aStrength >= npcLevel * aFactors[index] ? 1.f : 0.f;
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
