#include <Components/TESCondition.h>
#include <Forms/TESActorBase.h>
#include <Forms/TESFaction.h>
#include <Forms/TESGlobal.h>
#include <Forms/TESQuest.h>
#include <Functions/Actor.h>
#include <Misc/BGSStoryEvent.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <ScopedSet.h>
#include <TES.h>
#include <TimeManager.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Dialogue/Conversations.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Scripts/Dispatch.h>
#include <adapters/Scripts/Filters.h>
#include <adapters/World/GlobalForms.h>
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

// A shared read judged for another player's character reads Skyrim's player (DirectTest::PlayerStandsIn).
std::optional<bool> SharedRead(const TESConditionItem& aItem, const ConditionCheckParams& aParams,
                               Engine::SignatureOf<29924>* apReal)
{
    const auto* line = ActiveLine();
    TESObjectREFR* character = line ? line->character : nullptr;
    TESObjectREFR* player = PlayerCharacter::Get();
    if (!character || !player)
        return {};
    const auto swap = DirectTest::PlayerStandsIn(aItem.function, character == player, aParams.actionRef == character,
                                                 aParams.targetRef == character);
    if (swap == PlayerSwap{})
        return {};
    auto params = aParams;
    if (swap.subject)
        params.actionRef = player;
    if (swap.target)
        params.targetRef = player;
    const ScopedSet checking(s_checking, true);
    return apReal(&aItem, params);
}

TESObjectREFR* Subject(const TESConditionItem& aItem, const ConditionCheckParams& aParams)
{
    switch (aItem.runOn)
    {
    case RunOn::kSubject:
        return aItem.flags.swapTarget ? aParams.targetRef : aParams.actionRef;
    case RunOn::kTarget:
        return aItem.flags.swapTarget ? aParams.actionRef : aParams.targetRef;
    case RunOn::kReference:
        return TESObjectREFR::GetByHandle(aItem.runOnRefHandle);
    case RunOn::kQuestAlias:
        return aParams.quest ? aParams.quest->GetAliasedRef(aItem.dataId) : nullptr;
    default:
        return nullptr;
    }
}

std::optional<ScriptCause> StoryPlayer(const ScriptView& aView, const BGSStoryEvent& aEvent)
{
    const auto* manager = BGSStoryEventManager::Get();
    auto* local = PlayerCharacter::Get();
    if (!manager || !local || !manager->registeredEvents.data || aEvent.index >= manager->registeredEvents.length)
        return {};
    const auto* members = manager->registeredEvents[aEvent.index].members;
    std::array<uint32_t, 6> refs{};
    if (!members || !members->data || members->length > refs.size())
        return {};
    for (uint32_t i = 0; i < members->length; ++i)
        if ((*members)[i].type == 0) // 32330 widens reference handles and integers alike.
            refs[i] = static_cast<uint32_t>(aEvent.members[i]);
    return SpatialQuestion::Event(aView, local->GetHandle().handle.iBits, refs);
}

uint32_t Argument(const TESConditionItem& aItem)
{
    if (!aItem.params[0] || aItem.flags.usesAliases || aItem.flags.usePackData)
        return 0;
    if (aItem.function == 47)
        return static_cast<const TESForm*>(aItem.params[0])->formID;
    return 0;
}

float SettingValue(const Setting& aSetting)
{
    return std::bit_cast<float>(static_cast<uint32_t>(aSetting.data));
}

SpeechCheck Speech(const Actor& aNpc, const Actor& aActor)
{
    // 37498–37500 read the process player internally, even with a different subject.
    // Use the same copied actor that Skyrim's ordinary skill and perk queries inspect.
    return {aActor.GetActorValue(17), static_cast<float>(aActor.GetLevel()), aNpc.GetActorValue(17),
            static_cast<float>(aNpc.GetLevel())};
}

std::optional<float> Intimidate(Actor& aNpc, Actor& aActor)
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
    const std::array factors{SettingValue(*cowardly), SettingValue(*cautious), SettingValue(*average), SettingValue(*brave), SettingValue(*foolhardy)};
    const auto check = Speech(aNpc, aActor);
    float strength = check.Strength(SettingValue(*curve));
    ENGINE_FUNCTION(apply, 23526);
    apply(43, &aActor, &aNpc, &strength);
    const auto confidence = std::min<size_t>(base->aiForm.GetConfidence(), factors.size() - 1);
    return strength >= check.npcLevel * factors[confidence] ? 1.f : 0.f;
}
} // namespace

int32_t Dispatch::Bribe(Actor& aNpc, Actor& aActor)
{
    POINTER_SKYRIMSE(Setting, morality, 370630);
    POINTER_SKYRIMSE(Setting, npcLevel, 370618);
    POINTER_SKYRIMSE(Setting, speech, 370627);
    POINTER_SKYRIMSE(Setting, curve, 370624);
    POINTER_SKYRIMSE(Setting, scale, 370621);
    float price =
        Speech(aNpc, aActor)
            .Bribe(aNpc.GetActorValue(3), SettingValue(*morality), SettingValue(*npcLevel), SettingValue(*speech), SettingValue(*curve), SettingValue(*scale));
    ENGINE_FUNCTION(apply, 23526);
    apply(46, &aActor, &aNpc, &price);
    return SpeechCheck::Cost(price);
}

std::optional<bool> Dispatch::Evaluate(const TESConditionItem* apItem, ConditionCheckParams& aParams,
                                       Engine::SignatureOf<29924>* apReal)
{
    const auto* line = ActiveLine();
    const auto* script = ActiveScript();
    if (s_checking || !apItem)
        return {};
    if (DirectTest::Shared(apItem->function) && !apItem->flags.global)
        return SharedRead(*apItem, aParams, apReal);
    const auto question = SpatialQuestion::Condition(apItem->function);
    const bool checksCounter = apItem->function == 74 || apItem->flags.global;
    if (!line && !script && !aParams.questStartEvent && question.test == SpatialTest::None &&
        !(checksCounter && aParams.packageDataList))
        return {};
    const auto calls = Active();
    if (!calls)
        return {};
    const auto view = calls->View();
    if (view->local != view->host || view->party.empty())
        return {};
    const auto event = !line && (!script || script->line.player == PlayerId{}) && aParams.questStartEvent
                           ? StoryPlayer(*view, *aParams.questStartEvent)
                           : std::optional<ScriptCause>{};
    const auto cause = line ? ScriptCause{view->world, line->line, line->stage}
                            : event.value_or(script ? *script : ScriptCause{view->world});
    const ScopedSet checking(s_checking, true);
    std::optional<TESConditionItem> compared;
    const auto passthrough = [&] -> std::optional<bool> {
        if (compared)
            return apReal(apItem, aParams);
        return {};
    };
    if (checksCounter)
    {
        // A package can already be running on a registered guest without a VM or topic on the stack.
        ActorLife package{};
        if (!line && !script && !event && aParams.packageDataList)
        {
            auto* ref = Subject(*apItem, aParams);
            if (ref && ref->formType == Actor::Type)
                if (const auto key = m_actors.Key(static_cast<Actor*>(ref)); key && key->world == view->world)
                    package = key->body;
        }
        const auto value = [&](const TESGlobal* global) -> std::optional<float> {
            if (!global || global->formType != FormType::Global || global->IsConstant() || global->IsDeleted() ||
                global->IsTemporary() || TimeData::IsCalendarGlobal(global->formID))
                return {};
            const auto counter = DirectTest::Counter(*view, cause, global->formID, package);
            if (counter && PointPool(*global)) // Older sheets carried the shared available perk points.
                return {};
            return counter;
        };
        // A private global may be the comparison operand of any test. Give 29924 a local constant.
        if (apItem->flags.global)
            if (const auto rhs = value(apItem->comparison.global))
            {
                compared = *apItem;
                compared->flags.global = false;
                compared->comparison.value = *rhs;
                apItem = &*compared;
            }
        if (DirectTest::Shared(apItem->function))
        {
            if (const auto read = SharedRead(*apItem, aParams, apReal))
                return read;
            return passthrough();
        }
        if (apItem->function == 74 && !apItem->flags.usesAliases && !apItem->flags.usePackData)
        {
            if (const auto lhs = value(static_cast<const TESGlobal*>(apItem->params[0])))
            {
                const auto& rhs = apItem->comparison;
                return DirectTest::Passes(*lhs, apItem->flags.opCode,
                                          apItem->flags.global ? (rhs.global ? rhs.global->f : 0.f) : rhs.value);
            }
            return passthrough();
        }
    }
    if (question.test != SpatialTest::None)
    {
        if (SpatialQuestion::Solo(*view))
            return passthrough();
        const auto* direct = SpatialQuestion::Party(cause) ? nullptr : calls->Character(*view, cause);
        if (!direct && cause.personal)
            return false;
        return Spatial(*apItem, aParams, apReal, question, *calls, *view, direct ? direct->body : ActorLife{});
    }
    if (!line && !script && !event)
        return passthrough();
    const auto* member = calls->Character(*view, cause);
    if (!member)
        return false;
    auto* player = PlayerCharacter::Get();
    const auto held =
        !line && member->copy && member->handle ? Reference(member->handle, nullptr, member->copy->form) : Reference{};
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
            auto* faction =
                apItem->params[0] ? static_cast<TESFaction*>(apItem->params[0]) : actorRef->GetCrimeFaction();
            ENGINE_FUNCTION(bounty, 40641);
            result.value = DirectTest::CanPay(*view, bounty(player, faction)) ? 1.f : 0.f;
        }
    }
    if (test.function >= 653 && test.function <= 655 && apItem->runOn == RunOn::kSubject && !apItem->flags.swapTarget)
    {
        if (auto* npc = Cast<Actor>(subject))
        {
            if (test.function == 655)
                result.value = Intimidate(*npc, *actor);
            else
            {
                const auto price = Bribe(*npc, *actor);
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
        const float expected =
            apItem->flags.global ? (comparison.global ? comparison.global->f : 0.f) : comparison.value;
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
