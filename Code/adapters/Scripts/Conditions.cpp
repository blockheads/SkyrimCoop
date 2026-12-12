#include <Components/TESCondition.h>
#include <Forms/TESActorBase.h>
#include <Forms/TESGlobal.h>
#include <Forms/TESFaction.h>
#include <Functions/Actor.h>
#include <Forms/TESQuest.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <ScopedSet.h>
#include <TES.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Dialogue/Conversations.h>
#include <adapters/Scripts/Dispatch.h>
#include <adapters/Scripts/Filters.h>
#include <adapters/Inventory/PlacedItems.h>
#include <algorithm>
#include <array>
#include <bit>
#include <scripts/DirectTypes.h>

namespace Coop::Native
{
namespace
{
using RunOn = TESConditionItem::RunOn;
thread_local bool s_checking;

TESObjectREFR* Subject(const TESConditionItem& aItem, const ConditionCheckParams& aParams)
{
    switch (aItem.runOn)
    {
    case RunOn::kSubject: return aItem.flags.swapTarget ? aParams.targetRef : aParams.actionRef;
    case RunOn::kTarget: return aItem.flags.swapTarget ? aParams.actionRef : aParams.targetRef;
    case RunOn::kReference: return TESObjectREFR::GetByHandle(aItem.runOnRefHandle);
    case RunOn::kQuestAlias: return aParams.quest ? aParams.quest->GetAliasedRef(aItem.dataId) : nullptr;
    default: return nullptr;
    }
}

uint32_t Argument(const TESConditionItem& aItem)
{
    if (!aItem.params[0] || aItem.flags.usesAliases || aItem.flags.usePackData)
        return 0;
    if (aItem.function == 14 || aItem.function == 277)
        return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(aItem.params[0]));
    if (aItem.function == 47 || aItem.function == 448)
        return static_cast<const TESForm*>(aItem.params[0])->formID;
    return 0;
}

float Read(const Setting& aSetting)
{
    return std::bit_cast<float>(static_cast<uint32_t>(aSetting.data));
}

SpeechCheck Speech(Actor& aNpc, Actor& aActor, const ScriptMember& aMember)
{
    const bool published = aMember.copy && aMember.level;
    return {published ? aMember.speech : aActor.GetActorValue(17),
            static_cast<float>(published ? aMember.level : aActor.GetLevel()),
            aNpc.GetActorValue(17), static_cast<float>(aNpc.GetLevel())};
}

std::optional<float> Intimidate(Actor& aNpc, Actor& aActor, const ScriptMember& aMember)
{
    const auto* base = Cast<TESActorBase>(aNpc.baseForm);
    if (!base)
        return {};
    POINTER_SKYRIMSE(Setting, curve, 370633);
    POINTER_SKYRIMSE(Setting, cowardly, 370636);
    POINTER_SKYRIMSE(Setting, cautious, 370639);
    POINTER_SKYRIMSE(Setting, average, 370642);
    POINTER_SKYRIMSE(Setting, brave, 370645);
    POINTER_SKYRIMSE(Setting, foolhardy, 370648);
    const std::array factors{Read(*cowardly), Read(*cautious), Read(*average), Read(*brave), Read(*foolhardy)};
    const auto check = Speech(aNpc, aActor, aMember);
    float strength = check.Strength(Read(*curve));
    ENGINE_FUNCTION(apply, 23526);
    apply(43, &aActor, &aNpc, &strength);
    const auto confidence = std::min<size_t>(base->aiForm.GetConfidence(), factors.size() - 1);
    return strength >= check.npcLevel * factors[confidence] ? 1.f : 0.f;
}
} // namespace

int32_t Dispatch::Bribe(Actor& aNpc, Actor& aActor, const ScriptMember& aMember)
{
    POINTER_SKYRIMSE(Setting, morality, 370630);
    POINTER_SKYRIMSE(Setting, npcLevel, 370618);
    POINTER_SKYRIMSE(Setting, speech, 370627);
    POINTER_SKYRIMSE(Setting, curve, 370624);
    POINTER_SKYRIMSE(Setting, scale, 370621);
    float price = Speech(aNpc, aActor, aMember).Bribe(aNpc.GetActorValue(3), Read(*morality), Read(*npcLevel),
                                                      Read(*speech), Read(*curve), Read(*scale));
    ENGINE_FUNCTION(apply, 23526);
    apply(46, &aActor, &aNpc, &price);
    return SpeechCheck::Cost(price);
}

bool Dispatch::Condition(const TESConditionItem* apItem, ConditionCheckParams& aParams, Engine::SignatureOf<29924>* apReal)
{
    const auto* line = ActiveLine();
    const auto* script = ActiveScript();
    // Keep unrelated AI/package work and shared relationship rank in Skyrim.
    if ((!line && !script) || s_checking || !apItem || apItem->function == 403)
        return apReal(apItem, aParams);
    const auto calls = Active();
    if (!calls)
        return apReal(apItem, aParams);
    const auto view = calls->View();
    if (view->local != view->host)
        return apReal(apItem, aParams);
    const auto cause = line ? ScriptCause{view->world, line->line, line->stage} : *script;
    const auto* member = calls->Character(*view, cause);
    if (!member)
        return false;
    const ScopedSet checking(s_checking, true);
    auto* player = PlayerCharacter::Get();
    const auto held = !line && member->copy && member->handle ?
                          Reference(member->handle, nullptr, member->copy->form) : Reference{};
    auto* actor = line ? line->character : member->player == view->local ? player : held.Get();
    if (!actor || !player || (member->player != view->local && (!member->copy || m_actors.Key(actor) != member->copy)))
        return false;

    auto* subject = Subject(*apItem, aParams);
    DirectTest test{apItem->function, subject == player, subject == actor,
                          apItem->function == 72 && apItem->params[0] && apItem->params[0] == TESForm::GetById(7),
                          Argument(*apItem)};
    if (test.function == 47 && test.argument && (test.onPlayer || test.onCharacter))
    {
        auto* item = static_cast<TESForm*>(apItem->params[0]);
        if (!ItemBase(item))
            test.argument = 0;
        else
            test.watch = PlayerFilter(aParams.quest ? aParams.quest->formID : cause.line.quest, item);
    }
    auto result = test.Judge(*view, cause);
    if (test.function == 497 && view->balances && !apItem->flags.usesAliases && !apItem->flags.usePackData)
    {
        if (auto* actorRef = Cast<Actor>(subject))
        {
            auto* faction = apItem->params[0] ? static_cast<TESFaction*>(apItem->params[0]) : actorRef->GetCrimeFaction();
            ENGINE_FUNCTION(bounty, 40641);
            result.value = DirectTest::CanPay(*view, bounty(player, faction)) ? 1.f : 0.f;
        }
    }
    if (test.function >= 653 && test.function <= 655 && apItem->runOn == RunOn::kSubject && !apItem->flags.swapTarget)
    {
        if (auto* npc = Cast<Actor>(subject))
        {
            if (test.function == 655)
                result.value = Intimidate(*npc, *actor, *member);
            else
            {
                const auto price = Bribe(*npc, *actor, *member);
                if (test.function == 653)
                    result.value = static_cast<float>(price);
                else if (const auto gold = DirectTest{48, true}.Judge(*view, cause).value)
                    result.value = *gold >= static_cast<float>(price) ? 1.f : 0.f;
            }
        }
    }
    if (result.value)
    {
        const auto& comparison = apItem->comparison;
        const float expected = apItem->flags.global ? (comparison.global ? comparison.global->f : 0.f) : comparison.value;
        return DirectTest::Passes(*result.value, apItem->flags.opCode, expected);
    }

    TESConditionItem item = *apItem;
    item.function = result.function;
    if (result.runOnCharacter)
    {
        item.runOn = RunOn::kReference;
        item.runOnRefHandle = actor->GetHandle().handle.iBits;
    }
    if (!item.flags.usesAliases && !item.flags.usePackData)
        for (auto& param : item.params)
            if (param == player)
                param = actor;
    const ScopedSet<TESObjectREFR*> source(aParams.actionRef, aParams.actionRef == player ? actor : aParams.actionRef);
    const ScopedSet<TESObjectREFR*> target(aParams.targetRef, aParams.targetRef == player ? actor : aParams.targetRef);
    return apReal(&item, aParams);
}
} // namespace Coop::Native
