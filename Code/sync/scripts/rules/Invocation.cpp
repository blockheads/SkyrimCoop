#include <algorithm>
#include <cmath>
#include <party/rules/Payment.h>
#include <party/rules/Rewards.h>
#include <scripts/rules/Invocation.h>
#include <scripts/rules/Orders.h>
#include <utility>

namespace Coop
{
// Papyrus pools names with the spelling it encountered first.
bool Named(std::string_view aName, std::string_view aExpected)
{
    constexpr auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : static_cast<int>(c); };
    return std::ranges::equal(aName, aExpected, {}, lower, lower);
}

namespace
{
constexpr uint32_t kLocalPlayer = 0x14;

bool CharacterHandle(uint64_t aHandle)
{
    // An alias names its quest. Only forms and active effects name their owner in the low word.
    return (aHandle >> 32) == 0xffff || (aHandle >> 48) == 2;
}

const ScriptMember* Owner(const ScriptView& aView, uint64_t aHandle)
{
    return CharacterHandle(aHandle) ? ScriptPlayer(aView, static_cast<uint32_t>(aHandle)) : nullptr;
}

bool DeathEvent(std::string_view aName)
{
    return Named(aName, "OnDeath") || Named(aName, "OnDying");
}

ScriptCause For(const ScriptView& aView, const ScriptMember* apPlayer, bool aPersonal)
{
    ScriptCause cause{aView.world};
    cause.personal = aPersonal;
    if (apPlayer)
    {
        cause.line.player = apPlayer->player;
        cause.line.character = apPlayer->body;
        if (apPlayer->copy)
            cause.copyForm = apPlayer->copy->form;
    }
    return cause;
}

// A fragment can hold Game.GetPlayer() across a wait. Only a proven, unclaimed old form
// can stand for PlayerRef in party accounting. A number reused by a live actor is ambiguous.
std::optional<uint32_t> PartyReceiver(const ScriptView& aView, const ScriptCause& aCause, uint32_t aSelf)
{
    if (!aCause.departed || !aSelf || aSelf != aCause.copyForm)
        return aSelf;
    if (aCause.world != aView.world || aView.targets.contains(aSelf) || ScriptPlayer(aView, aSelf))
        return {};
    return kLocalPlayer;
}

NativeTask Task(std::string_view aType, std::string_view aName)
{
    if (Named(aType, "Game"))
    {
        if (Named(aName, "GetPlayer"))
            return NativeTask::Player;
        if (Named(aName, "ShowTrainingMenu"))
            return NativeTask::Training;
    }
    if (Named(aType, "Faction") && Named(aName, "CanPayCrimeGold"))
        return NativeTask::FineCheck;
    if (Named(aType, "Actor"))
    {
        if (Named(aName, "HasLOS"))
            return NativeTask::Sight;
        if (Named(aName, "ShowBarterMenu"))
            return NativeTask::Barter;
        if (Named(aName, "ShowGiftMenu"))
            return NativeTask::Gift;
        if (Named(aName, "OpenInventory"))
            return NativeTask::Inventory;
        if (Named(aName, "GetBribeAmount"))
            return NativeTask::Bribe;
        if (Named(aName, "GetGoldAmount"))
            return NativeTask::Count;
    }
    if (Named(aType, "ObjectReference"))
    {
        if (Named(aName, "AddItem"))
            return NativeTask::Add;
        if (Named(aName, "GetDistance"))
            return NativeTask::Distance;
        if (Named(aName, "IsInInterior"))
            return NativeTask::Interior;
        if (Named(aName, "IsInLocation"))
            return NativeTask::Location;
        if (Named(aName, "GetCurrentLocation"))
            return NativeTask::CurrentLocation;
        if (Named(aName, "GetParentCell"))
            return NativeTask::ParentCell;
        if (Named(aName, "GetWorldSpace"))
            return NativeTask::WorldSpace;
        if (Named(aName, "RemoveItem"))
            return NativeTask::Remove;
        if (Named(aName, "GetItemCount") || Named(aName, "GetGoldAmount") || Named(aName, "GetGold"))
            return NativeTask::Count;
    }
    if (Named(aType, "ReferenceAlias") && (Named(aName, "GetReference") || Named(aName, "GetActorReference")))
        return NativeTask::Alias;
    if (Named(aType, "Quest") &&
        (Named(aName, "SetStage") || Named(aName, "SetCurrentStageID") || Named(aName, "Start")))
        return NativeTask::Story;
    if (Named(aType, "Scene") && (Named(aName, "Start") || Named(aName, "ForceStart")))
        return NativeTask::Story;
    if (Named(aType, "Spell") && (Named(aName, "Cast") || Named(aName, "RemoteCast")))
        return NativeTask::Cast;
    return NativeTask::Other;
}
} // namespace

const ScriptMember* ScriptView::Member(PlayerId aPlayer) const
{
    const auto it = std::ranges::find(party, aPlayer, &ScriptMember::player);
    return it == party.end() ? nullptr : &*it;
}

const ScriptMember* ScriptPlayer(const ScriptView& aView, uint32_t aForm)
{
    if (aForm == kLocalPlayer)
        return aView.Member(aView.local);
    for (const auto& row : aView.party)
        if (row.copy && row.copy->form == aForm && aForm)
            return &row;
    return nullptr;
}

bool RemoteOwner(const ScriptView& aView, PlayerId aPlayer, ActorLife aBody)
{
    return aView.local == aView.host && aPlayer != aView.local && aPlayer != PlayerId{} && aBody != ActorLife{} &&
           std::ranges::any_of(aView.party, [&](const auto& row) {
               return row.player == aPlayer && row.body == aBody && !row.travelling;
           });
}

bool GiftParticipants(const ScriptView& aView, PlayerId aPlayer, const GiftOffer& aOffer, uint32_t aForm)
{
    if (aView.local != aView.host || aPlayer == PlayerId{} || aOffer.picker == ActorLife{} ||
        aOffer.filter >= 0xff000000 || aOffer.cancelled)
        return false;
    const auto it = aView.targets.find(aForm);
    if (it == aView.targets.end() || it->second == ActorLife{} || it->second != aOffer.provider)
        return false;
    const auto* owner = aView.Member(aPlayer);
    return owner && owner->body == aOffer.picker && owner->alive && !owner->travelling &&
           std::ranges::none_of(aView.party, [&](const auto& p) { return p.body == aOffer.provider; });
}

ScriptCause CurrentDeed(const ScriptView& aView, ScriptCause aCause)
{
    if (aCause.personal || aCause.world != aView.world || aCause.line.player == PlayerId{})
        return aCause;
    // A respawn changes the body. Session retires the player number on leave, even across a host reload.
    if (const auto* member = aView.Member(aCause.line.player))
    {
        aCause.line.character = member->body;
        if (member->copy)
            aCause.copyForm = member->copy->form;
        return aCause;
    }
    aCause.departed = aCause.line.player;
    aCause.line.player = {};
    aCause.line.character = {};
    return aCause;
}

const ScriptMember* Addressed(const ScriptView& aView, const ScriptCause& aCause)
{
    if (aCause.world != aView.world)
        return nullptr;
    const ScriptMember* fallback{};
    for (const auto& member : aView.party)
    {
        if (member.player == aCause.line.player)
            return !aCause.personal || member.body == aCause.line.character ? &member : nullptr;
        if (member.alive && (!fallback || member.player == aView.host))
            fallback = &member;
    }
    return aCause.personal ? nullptr : fallback;
}

const ScriptMember* ScriptView::Directed(const ScriptCause& aCause, std::span<const ScriptRange> aRanges) const
{
    if (world != aCause.world)
        return nullptr;
    const ScriptMember* best{};
    std::optional<float> nearest;
    for (const auto& member : party)
    {
        const auto it = std::ranges::find(aRanges, member.player, &ScriptRange::player);
        if (!member.alive || it == aRanges.end())
            continue;
        if (member.player == aCause.line.player && (!aCause.personal || member.body == aCause.line.character))
            return &member;
        if (aCause.personal || member.travelling)
            continue;
        if (!best || (!nearest && member.player == host))
            best = &member;
        if (it->squared && std::isfinite(*it->squared) && *it->squared >= 0 && (!nearest || *it->squared < *nearest))
        {
            best = &member;
            nearest = it->squared;
        }
    }
    return best;
}

ScriptCause MarkSetup(ScriptCause aCause, std::string_view aName)
{
    if (!aCause.story && (Named(aName, "OnInit") || Named(aName, "OnPlayerLoadGame") || Named(aName, "OnGameReload")))
        aCause.setup = true;
    return aCause;
}

UpdateEvent UpdateFor(std::string_view aName)
{
    if (Named(aName, "OnUpdate"))
        return UpdateEvent::RealTime;
    return Named(aName, "OnUpdateGameTime") ? UpdateEvent::GameTime : UpdateEvent::None;
}

TimerChange RegistrationFor(std::string_view aName)
{
    if (Named(aName, "RegisterForSingleUpdate"))
        return {UpdateEvent::RealTime, Registration::Once};
    if (Named(aName, "RegisterForUpdate"))
        return {UpdateEvent::RealTime, Registration::Repeat};
    if (Named(aName, "UnregisterForUpdate"))
        return {UpdateEvent::RealTime, Registration::Stop};
    if (Named(aName, "RegisterForSingleUpdateGameTime"))
        return {UpdateEvent::GameTime, Registration::Once};
    if (Named(aName, "RegisterForUpdateGameTime"))
        return {UpdateEvent::GameTime, Registration::Repeat};
    if (Named(aName, "UnregisterForUpdateGameTime"))
        return {UpdateEvent::GameTime, Registration::Stop};
    return {};
}

bool ScriptEvent::PersonalFrame() const
{
    return (CharacterHandle(handle) && static_cast<uint32_t>(handle) == kLocalPlayer) ||
           Named(name, "OnPlayerLoadGame");
}

bool ScriptEvent::Plugin(uintptr_t aSender, uintptr_t aBegin, uintptr_t aEnd)
{
    return aSender && aBegin && aEnd > aBegin && (aSender < aBegin || aSender >= aEnd);
}

std::optional<ScriptCause> DeliverScript(const ScriptView& aView, ScriptEvent aEvent,
                                         std::optional<ScriptCause> aParent, std::optional<ScriptCause> aTimer)
{
    const auto* owner = Owner(aView, aEvent.handle);
    if (owner && owner->player != aView.local)
        return {}; // A copy's personal effect runs on its owner's game.
    if (aTimer)
        return aTimer;
    // Moving or enabling a box can deliver a new contact inside another player's call.
    // The contact argument supplied to the VM query determines who actually crossed it.
    if (!owner && (Named(aEvent.name, "OnTriggerEnter") || Named(aEvent.name, "OnTriggerLeave") ||
                   Named(aEvent.name, "OnTrigger")))
    {
        if (aView.local != aView.host)
            return {};
        return ScriptCause{aView.world};
    }
    // Our own synthetic alias event also originates outside Skyrim. Preserve its explicit world doer.
    if (aEvent.fromPlugin && aParent)
        return aParent;
    if (owner || aEvent.fromPlugin || Named(aEvent.name, "OnPlayerLoadGame"))
        return For(aView, ScriptPlayer(aView, kLocalPlayer), true);
    if (aView.local != aView.host)
        return {};
    auto cause = aParent.value_or(ScriptCause{aView.world});
    cause.personal = false;
    cause.awaitingKiller = !aParent && DeathEvent(aEvent.name);
    return MarkSetup(cause, aEvent.name);
}

ScriptCause Invocation(const ScriptView& aView, std::optional<ScriptCause> aParent, uint64_t aSelf, uint32_t aArgument,
                       std::string_view aName)
{
    // A nested PlayerRef argument must not assign the departed parent's deed to the host.
    if (aParent && (aParent->line.player != PlayerId{} || aParent->departed))
        return CurrentDeed(aView, *aParent);
    if (const auto* owner = Owner(aView, aSelf))
        return For(aView, owner, true);
    if (const auto* actor = ScriptPlayer(aView, aArgument))
    {
        auto result = For(aView, actor, false);
        // The killer remains PlayerRef even when the death shares its screen. A direct query has no SendEvent.
        result.story = aParent ? aParent->story || aParent->awaitingKiller : DeathEvent(aName);
        result.setup = aParent && aParent->setup;
        return result;
    }
    if (aParent)
        aParent->awaitingKiller = false;
    return aParent.value_or(ScriptCause{aView.world});
}

std::optional<int32_t> ScriptQuantity(const ScriptView& aView, const ScriptCause& aCause, ItemId aItem,
                                      WatchedItem aWatch)
{
    const auto* actor = Addressed(aView, aCause);
    if (!actor || !aView.balances || aItem == ItemId{})
        return {};
    const ScriptPayment payment(aItem, aWatch);
    const auto context = payment.For(aCause.personal ? Operation::Personal : Operation::WorldScript);
    if (QuantitySource(context, aItem) == Source::Party)
    {
        if (aItem == kGold)
            return static_cast<int32_t>(std::min<int64_t>(INT32_MAX, aView.balances->gold));
        const auto found = aView.balances->spendable.find(aItem);
        return found == aView.balances->spendable.end()
                   ? 0
                   : static_cast<int32_t>(std::min<int64_t>(INT32_MAX, found->second));
    }
    const auto person = aView.balances->bags.find(actor->player);
    if (person == aView.balances->bags.end())
        return {};
    const auto item = person->second.find(aItem);
    return item == person->second.end() ? 0 : static_cast<int32_t>(std::min<int64_t>(INT32_MAX, item->second));
}

NativeKind::NativeKind(std::string_view aType, std::string_view aName)
    : task(Task(aType, aName)), timer(RegistrationFor(aName)), utility(Named(aType, "Utility")),
      gold(task == NativeTask::Count && !Named(aName, "GetItemCount"))
{
    if (Named(aType, "Game"))
        for (const auto& native : kStatNatives)
            if (Named(aName, native.name))
                stat = native.kind;
    if (Named(aType, "Weather"))
    {
        if (Named(aName, "SetActive"))
            weather = WeatherAction::Set;
        else if (Named(aName, "ForceActive"))
            weather = WeatherAction::Force;
        else if (Named(aName, "ReleaseOverride"))
            weather = WeatherAction::Release;
    }
    if (Named(aType, "ObjectReference"))
    {
        disable = Named(aName, "Disable") || Named(aName, "DisableNoWait");
    }
    race = Named(aType, "Actor") && Named(aName, "SetRace");
    stage = Named(aType, "Quest") && Named(aName, "SetCurrentStageID");
    relationship =
        Named(aType, "Actor") && (Named(aName, "GetRelationshipRank") || Named(aName, "SetRelationshipRank"));
    if (relationship && Named(aName, "SetRelationshipRank"))
        award = Award::Relationship;
    for (const auto& native : kRewardNatives)
        if (Named(aType, native.type) && Named(aName, native.function))
        {
            award = native.kind;
            method = Named(aType, "Actor");
            break;
        }
    if (task == NativeTask::Cast)
        target = Named(aName, "RemoteCast") ? 2 : 1;
}

ScriptInvocation::ScriptInvocation(std::shared_ptr<const ScriptView> aView, ScriptCause aCause, PlayerId aSeller,
                                   bool aBodyQuest)
    : view(std::move(aView)), cause(CurrentDeed(*view, aCause)), seller(aSeller), bodyQuest(aBodyQuest)
{
}

AwardPlan ScriptInvocation::PlanAward(RewardSource aSource, StoryReward aReward) const
{
    if (view->local != view->host || cause.world != view->world || cause.personal || aSource.body ||
        aSource.equipment || !ValidAward(aReward))
        return {};
    const auto receiver = PartyReceiver(*view, cause, aSource.self);
    if (!receiver)
        return {.runNative = false};
    const auto* target = ScriptPlayer(*view, *receiver);
    if (!target)
        return {}; // A real NPC's progression belongs to that NPC.

    // Ungrien's TIF__00036A32 calls FavorDialogueScript.Persuade, which advances the
    // speaker's own Speech (papyrus-guest-scripts.md). A topic fragment itself grants to all.
    if (aReward.kind == Award::AdvanceSkill && Named(aReward.name, "Speechcraft") &&
        Named(aSource.script, "FavorDialogueScript") && Named(aSource.function, "Persuade"))
    {
        if (cause.departed)
            return {.runNative = false};
        const auto* picker = Addressed(*view, cause);
        if (!picker || picker->player == view->local || picker->player != cause.line.player ||
            (aSource.self != kLocalPlayer && picker != target))
            return {};
        return {.runNative = false, .grant = ScriptGrant{std::move(aReward), picker->player, picker->body}};
    }
    return {.grant = ScriptGrant{std::move(aReward)}};
}

std::optional<NpcMove> ScriptInvocation::MoveCopy(const ActorKey& aCopy, uint32_t aMarker,
                                                  std::array<float, 3> aOffset, bool aRotate,
                                                  std::optional<ActorKey> aTarget) const
{
    if (!view || view->host == view->local || aCopy.world != view->world || !cause.personal || cause.setup ||
        cause.world != view->world || cause.line.player != view->local || !aMarker)
        return {};
    const auto* owner = ScriptPlayer(*view, kLocalPlayer);
    if (!owner || owner->body != cause.line.character || aCopy.body == owner->body)
        return {};
    if (aMarker == kLocalPlayer)
        return NpcMove{owner->body, aCopy.body, 0, aOffset, aRotate, owner->body};
    if (aTarget)
    {
        if (aTarget->world != view->world || aTarget->form != aMarker || aTarget->body == aCopy.body)
            return {};
        return NpcMove{owner->body, aCopy.body, 0, aOffset, aRotate, aTarget->body};
    }
    if (aMarker >= 0xff000000)
        return {};
    return NpcMove{owner->body, aCopy.body, aMarker, aOffset, aRotate};
}

NativePlan ScriptInvocation::Plan(const NativeCall& aCall, std::span<const ScriptRange> aPlayers) const
{
    const auto& party = *view;
    NativePlan plan{aCall.kind.task, cause};
    if (plan.task == NativeTask::Story && cause.personal && aCall.bodyQuest)
        plan.task = NativeTask::Other;
    if (plan.task == NativeTask::Story)
    {
        plan.cause.personal = false;
        plan.cause.story = true;
        plan.cause.setup = false;
    }
    const auto* actor = Addressed(party, cause);
    plan.remote = !actor || actor->player != party.local;
    // 54759 keys both directions by NPC base. A copy has a temporary base.
    if (aCall.kind.relationship && aCall.self && aCall.form && party.local == party.host)
    {
        const bool first = ScriptPlayer(party, aCall.self) != nullptr;
        const bool second = ScriptPlayer(party, aCall.form) != nullptr;
        if (first != second)
        {
            plan.rankPlayer = first ? aCall.self : aCall.form;
            plan.rankOther = first ? aCall.form : aCall.self;
            plan.remote = false;
        }
    }
    plan.targetPlayer =
        plan.task == NativeTask::Cast &&
        (aCall.target == kLocalPlayer || (aCall.target && actor && actor->copy && actor->copy->form == aCall.target));
    if (aCall.kind.weather && party.local != party.host)
    {
        // The host owns the sky. A guest may forward only a native reached by its own live effect.
        plan.suppress = true;
        if (cause.personal && actor && actor->alive && actor->player == party.local)
            plan.weather =
                WeatherSpell{actor->body, aCall.self, *aCall.kind.weather, aCall.overrideWeather, aCall.accelerate};
        return plan;
    }
    // Do not turn a loaded polling stack into a tight loop by completing Utility.Wait immediately.
    plan.suppress =
        (party.local != party.host && !plan.cause.personal && !aCall.kind.utility) || (cause.personal && !actor);
    const bool menu =
        plan.task == NativeTask::Barter || plan.task == NativeTask::Inventory || plan.task == NativeTask::Training;
    if (plan.task == NativeTask::Add || plan.task == NativeTask::Dress || plan.task == NativeTask::Count ||
        plan.task == NativeTask::Remove)
    {
        const auto receiver = PartyReceiver(party, cause, aCall.self);
        if (!receiver)
        {
            plan.suppress = true;
            return plan;
        }
        if (*receiver == aCall.self)
            return PlanScriptItems(party, aCall, actor, plan, seller);

        auto restored = aCall;
        restored.self = *receiver;
        plan = PlanScriptItems(party, restored, actor, plan, seller);
        if (plan.debit || (plan.task == NativeTask::Add && plan.items))
            plan.itemPlayer = aCall.self;
        return plan;
    }
    // Only the host's script can offer an NPC's inventory. Both pickers return the
    // value actually transferred, never GiftMenu's speculative selection total.
    if (plan.task == NativeTask::Gift)
    {
        const bool owned = cause.line.player != PlayerId{};
        const auto* picker = owned ? actor : party.Directed(cause, aPlayers);
        if (party.local != party.host || cause.departed || !picker || !picker->alive || picker->travelling ||
            (owned && picker->player != cause.line.player))
            plan.suppress = true;
        else if (!owned)
        {
            plan.cause.line.player = picker->player;
            plan.cause.line.character = picker->body;
            plan.remote = picker->player != party.local;
        }
        return plan;
    }
    if (cause.departed && (menu || aCall.kind.stat != StatKind::None))
    {
        plan.suppress = true;
        return plan;
    }
    if (aCall.kind.stat != StatKind::None)
    {
        plan.remote = cause.line.player != PlayerId{} && cause.line.player != party.local;
        plan.suppress = plan.suppress || cause.world != party.world ||
                        (plan.remote && !RemoteOwner(party, cause.line.player, cause.line.character));
        return plan;
    }
    // The remote picker opens the container directly. The host must first apply OpenInventory's gate.
    if (plan.remote && plan.task == NativeTask::Inventory && !aCall.teammate && !aCall.forceInventory)
        plan.suppress = true;
    plan.open = menu && plan.remote && !plan.suppress;
    return plan;
}
} // namespace Coop
