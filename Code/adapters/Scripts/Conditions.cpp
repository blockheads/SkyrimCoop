#include <Forms/TESActorBase.h>
#include <Forms/TESFaction.h>
#include <Forms/TESGlobal.h>
#include <Functions/Actor.h>
#include <Misc/BGSStoryEvent.h>
#include <RTTI.h>
#include <ScopedSet.h>
#include <TES.h>
#include <TimeManager.h>
#include <adapters/Dialogue/Conversations.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Scripts/ConditionItem.h>
#include <adapters/Scripts/Dispatch.h>
#include <adapters/Scripts/Filters.h>
#include <adapters/Scripts/Players.h>
#include <adapters/World/GlobalForms.h>
#include <algorithm>
#include <array>
#include <bit>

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

// Whom a condition is asked for: the spoken line, else the running script, or a story event's player.
std::optional<ScriptCause> AskedFor(const ScriptView& aView, const ConditionCheckParams& aParams)
{
    if (const auto* line = ActiveLine())
        return ScriptCause{aView.world, line->line, line->stage};
    const auto* script = ActiveScript();
    if (aParams.questStartEvent && (!script || script->line.player == PlayerId{}))
        if (auto event = StoryPlayer(aView, *aParams.questStartEvent))
            return event;
    return script ? std::optional{*script} : std::nullopt;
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

// One condition Skyrim evaluates while a party plays, and whom it is asked for.
struct Dispatch::ItemCheck
{
    Dispatch& dispatch;
    ScriptCallbacks& calls;
    const ScriptView& view;
    const TESConditionItem* item{};
    ConditionCheckParams& params;
    Engine::SignatureOf<29924>* real{};
    std::optional<ScriptCause> asked; // By a line, a script or a story event.
    ScriptCause cause = asked.value_or(ScriptCause{view.world});

    [[nodiscard]] std::optional<float> Count(const TESGlobal* apGlobal) const;
    [[nodiscard]] std::optional<float> CoversFine(TESObjectREFR* apGuard, PlayerCharacter& aPlayer) const;
    [[nodiscard]] std::optional<float> Persuades(TESObjectREFR* apNpc, Actor& aSpeaker) const;
    [[nodiscard]] Judgement Judge(PlayerCharacter& aPlayer, Actor& aCharacter) const;
    [[nodiscard]] bool Passes(float aValue) const
    {
        return DirectTest::Passes(aValue, item->flags.opCode, item->Operand());
    }
    [[nodiscard]] std::optional<bool> Nearby(SpatialQuestion aQuestion);
    [[nodiscard]] std::optional<bool> ForCharacter();
    [[nodiscard]] std::optional<bool> Answer();
};

// A guest's own count in a global, where the host's world holds another number.
std::optional<float> Dispatch::ItemCheck::Count(const TESGlobal* apGlobal) const
{
    if (!apGlobal || apGlobal->formType != FormType::Global || apGlobal->IsConstant() || apGlobal->IsDeleted() ||
        apGlobal->IsTemporary() || TimeData::IsCalendarGlobal(apGlobal->formID))
        return {};
    // A package can already be running on a registered guest without a VM or topic on the stack.
    ActorLife package{};
    if (!asked && params.packageDataList)
        if (const auto* ref = Subject(*item, params); ref && ref->formType == Actor::Type)
            if (const auto key = dispatch.m_actors.Key(static_cast<const Actor*>(ref)); key && key->world == view.world)
                package = key->body;
    const auto count = DirectTest::Counter(view, cause, apGlobal->formID, package);
    return count && !PointPool(*apGlobal) ? count : std::nullopt; // Older sheets carried the shared perk points.
}

std::optional<float> Dispatch::ItemCheck::CoversFine(TESObjectREFR* apGuard, PlayerCharacter& aPlayer) const
{
    const auto* guard = Cast<Actor>(apGuard);
    if (!guard || !view.balances || !item->PlainParams())
        return {};
    auto* faction = item->params[0] ? static_cast<TESFaction*>(item->params[0]) : guard->GetCrimeFaction();
    ENGINE_FUNCTION(bounty, 40641);
    return DirectTest::CanPay(view, bounty(&aPlayer, faction)) ? 1.f : 0.f;
}

// A bribe or a threat, by the speaker's own speech and the party's gold.
std::optional<float> Dispatch::ItemCheck::Persuades(TESObjectREFR* apNpc, Actor& aSpeaker) const
{
    auto* npc = item->runOn == RunOn::kSubject && !item->flags.swapTarget ? Cast<Actor>(apNpc) : nullptr;
    if (!npc)
        return {};
    if (item->function == kGetIntimidateSuccess)
        return Intimidate(*npc, aSpeaker);
    const auto price = static_cast<float>(Bribe(*npc, aSpeaker));
    if (item->function == kGetBribeAmount)
        return price;
    const auto gold = DirectTest{kGetGold, true}.Judge(view, cause).value;
    return gold ? std::optional{*gold >= price ? 1.f : 0.f} : std::nullopt;
}

// The number this mod knows better than Skyrim, or how to ask Skyrim about this character.
Judgement Dispatch::ItemCheck::Judge(PlayerCharacter& aPlayer, Actor& aCharacter) const
{
    auto* subject = Subject(*item, params);
    DirectTest test{item->function, subject == &aPlayer, subject == &aCharacter, AsksForPlayer(*item)};
    auto* wanted =
        item->function == kGetItemCount && item->PlainParams() ? static_cast<TESForm*>(item->params[0]) : nullptr;
    if (wanted && (test.onPlayer || test.onCharacter) && ItemBase(wanted))
    {
        test.argument = wanted->formID;
        test.watch = PlayerFilter(params.quest ? params.quest->formID : cause.line.quest, wanted);
    }
    auto result = test.Judge(view, cause);
    if (item->function == kCanPayCrimeGold)
        result.value = CoversFine(subject, aPlayer);
    else if (item->function >= kGetBribeAmount && item->function <= kGetIntimidateSuccess)
        result.value = Persuades(subject, aCharacter);
    return result;
}

std::optional<bool> Dispatch::ItemCheck::Nearby(SpatialQuestion aQuestion)
{
    if (SpatialQuestion::Solo(view))
        return {};
    const auto* direct = SpatialQuestion::Party(cause) ? nullptr : calls.Character(view, cause);
    if (!direct && cause.personal)
        return false;
    return dispatch.Spatial(*item, params, real, aQuestion, calls, view, direct ? direct->body : ActorLife{});
}

std::optional<bool> Dispatch::ItemCheck::ForCharacter()
{
    const auto* member = calls.Character(view, cause);
    auto* player = PlayerCharacter::Get();
    if (!member || !player)
        return false;
    const auto* line = ActiveLine();
    const MemberActor known(dispatch.m_actors, view, member);
    auto* character = line ? line->character : known.Get();
    if (!Plays(dispatch.m_actors, view, *member, character))
        return false;
    const auto result = Judge(*player, *character);
    if (result.value)
        return Passes(*result.value);

    const auto theirs = AskOf(*item, result, *player, *character);
    const ScopedSet<TESObjectREFR*> source(params.actionRef, params.actionRef == player ? character : params.actionRef);
    const ScopedSet<TESObjectREFR*> target(params.targetRef, params.targetRef == player ? character : params.targetRef);
    return real(&theirs, params);
}

// None where Skyrim's own answer is right.
std::optional<bool> Dispatch::ItemCheck::Answer()
{
    if (DirectTest::Shared(item->function))
        return SharedRead(*item, params, real);
    if (item->function == kGetGlobalValue && item->PlainParams())
    {
        const auto count = Count(static_cast<const TESGlobal*>(item->params[0]));
        return count ? std::optional{Passes(*count)} : std::nullopt;
    }
    if (const auto question = SpatialQuestion::Condition(item->function); question.test != SpatialTest::None)
        return Nearby(question);
    return asked ? ForCharacter() : std::nullopt;
}

std::optional<bool> Dispatch::Evaluate(const TESConditionItem* apItem, ConditionCheckParams& aParams,
                                       Engine::SignatureOf<29924>* apReal)
{
    if (s_checking || !apItem)
        return {};
    if (DirectTest::Shared(apItem->function) && !apItem->flags.global)
        return SharedRead(*apItem, aParams, apReal);
    // Every condition in the game comes through here. Leave early where nothing of a player's can be read.
    const bool counts = (apItem->function == kGetGlobalValue || apItem->flags.global) && aParams.packageDataList;
    if (!ActiveLine() && !ActiveScript() && !aParams.questStartEvent && !counts &&
        SpatialQuestion::Condition(apItem->function).test == SpatialTest::None)
        return {};
    const auto calls = Active();
    if (!calls)
        return {};
    const auto view = calls->View();
    if (view->local != view->host || view->party.empty())
        return {};

    ItemCheck check{*this, *calls, *view, apItem, aParams, apReal, AskedFor(*view, aParams)};
    const ScopedSet checking(s_checking, true);
    // A private global may be the comparison operand of any test. Give 29924 a local constant.
    const auto operand = apItem->flags.global ? check.Count(apItem->comparison.global) : std::nullopt;
    if (!operand)
        return check.Answer();
    auto compared = *apItem;
    compared.flags.global = false;
    compared.comparison.value = *operand;
    check.item = &compared;
    const auto answer = check.Answer();
    return answer ? *answer : apReal(&compared, aParams);
}
} // namespace Coop::Native
