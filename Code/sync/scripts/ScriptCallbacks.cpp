#include <algorithm>
#include <scripts/ScriptCallbacks.h>
#include <scripts/rules/Body.h>
#include <scripts/rules/Invocation.h>
#include <scripts/rules/Orders.h>
#include <utility>

namespace Coop
{
ScriptCallbacks::ScriptCallbacks(ScriptView aView)
{
    Publish(std::move(aView));
}

std::shared_ptr<const ScriptView> ScriptCallbacks::View() const
{
    return m_view.load();
}

void ScriptCallbacks::Publish(ScriptView aView)
{
    const auto previous = View();
    const bool changed = !previous || previous->balances != aView.balances || previous->party != aView.party;
    m_view.store(std::make_shared<const ScriptView>(std::move(aView)));
    if (changed)
        Changed();
}

std::optional<ScriptCause> ScriptCallbacks::TakeTimer(uint64_t aHandle, UpdateEvent aEvent)
{
    if (aEvent == UpdateEvent::None)
        return {};
    const std::lock_guard lock(m_lock);
    const auto it = m_timers.find({aHandle, aEvent});
    if (it == m_timers.end())
        return {};
    auto cause = it->second.cause;
    cause.timer = true;
    if (it->second.once)
        m_timers.erase(it);
    return cause;
}

std::optional<ScriptCause> ScriptCallbacks::Event(ScriptEvent aEvent, std::optional<ScriptCause> aParent)
{
    // One delivery can fan out to multiple queries for the same handle.
    const auto timer = TakeTimer(aEvent.handle, UpdateFor(aEvent.name));
    if (BodyQuest(aEvent.handle))
    {
        // Synthetic inventory changes on the host are for the story aliases only.
        if (aEvent.fromPlugin && aParent && !aParent->personal)
            return {};
        return LocalScript(*View(), aEvent.name);
    }
    // The wearer is available only after the VM packs the event's arguments.
    if ((aEvent.handle >> 32) == 0xffff && ScriptMethod{{}, aEvent.name}.Equipment())
        return ScriptCause{View()->world};
    return DeliverScript(*View(), aEvent, aParent, timer);
}

void ScriptCallbacks::Query(uintptr_t aQuery, std::optional<ScriptCause> aParent, uint64_t aSelf,
                            std::span<const uint32_t> aArguments, std::string_view aName)
{
    const auto view = View();
    uint32_t actor{};
    for (const auto form : aArguments)
        if (ScriptPlayer(*view, form))
        {
            actor = form;
            break;
        }
    // The VM can queue a timer or lifecycle event without going through SendEvent.
    if (!aParent)
        aParent = TakeTimer(aSelf, UpdateFor(aName));
    const bool local = BodyQuest(aSelf) || Named(aName, "OnPlayerLoadGame") ||
                       (ScriptMethod{{}, aName}.Equipment() && !aArguments.empty() && aArguments.front() == 0x14);
    const auto cause = local ? LocalScript(*view, aName)
                             : MarkSetup(Invocation(*view, aParent, aSelf, actor), aName);
    std::lock_guard lock(m_lock);
    m_queries.insert_or_assign(aQuery, cause);
}

void ScriptCallbacks::Discard(uintptr_t aQuery)
{
    std::lock_guard lock(m_lock);
    m_queries.erase(aQuery);
}

void ScriptCallbacks::Start(uintptr_t aQuery, uintptr_t aStack)
{
    std::lock_guard lock(m_lock);
    if (const auto it = m_queries.find(aQuery); it != m_queries.end())
    {
        m_stacks.insert_or_assign(aStack, StackState{it->second});
        m_queries.erase(it);
    }
    else
        m_stacks.erase(aStack);
}

void ScriptCallbacks::End(uintptr_t aStack)
{
    sight.End(aStack);
    std::lock_guard lock(m_lock);
    m_stacks.erase(aStack);
}

std::optional<ScriptCause> ScriptCallbacks::Stack(uintptr_t aStack) const
{
    std::lock_guard lock(m_lock);
    const auto it = m_stacks.find(aStack);
    if (it != m_stacks.end())
        return it->second.cause;
    return {};
}

bool ScriptCallbacks::SamePlayer(uintptr_t aStack, uint32_t aLeft, uint32_t aRight) const
{
    constexpr uint32_t playerRef = 0x14;
    if (aLeft != playerRef && aRight != playerRef)
        return false;
    const auto cause = Stack(aStack);
    const auto view = View();
    const auto* actor = cause ? Addressed(*view, *cause) : nullptr;
    return actor && actor->copy && actor->copy->form == (aLeft == playerRef ? aRight : aLeft);
}

ScriptInvocation ScriptCallbacks::Native(uintptr_t aStack, uint64_t aCaller, uint32_t aQuest) const
{
    const auto view = View();
    bool owned{};
    {
        const std::lock_guard lock(m_lock);
        owned = aQuest && OwnsQuest(aQuest);
        const auto it = m_stacks.find(aStack);
        if (it != m_stacks.end() && it->second.cause.personal)
            return {view, it->second.cause, it->second.seller, owned};
        if (OwnsQuest(aCaller))
            return {view, LocalScript(*view, {}), {}, owned};
        if (it != m_stacks.end())
            return {view, it->second.cause, it->second.seller, owned};
    }
    // A loaded stack has no saved ancestry. Its actual effect or player can still identify the owner.
    auto cause = Invocation(*view, {}, aCaller, 0);
    cause.untracked = true;
    return {view, cause, {}, owned};
}

void ScriptCallbacks::RememberSeller(uintptr_t aStack, PlayerId aSeller)
{
    std::lock_guard lock(m_lock);
    if (const auto it = m_stacks.find(aStack); it != m_stacks.end())
        it->second.seller = aSeller;
}

const ScriptMember* ScriptCallbacks::Character(const ScriptView& aView, const ScriptCause& aCause)
{
    return Addressed(aView, aCause);
}

void ScriptCallbacks::Registered(uint64_t aHandle, TimerChange change, const ScriptCause& aCause)
{
    if (!aHandle || change.action == Registration::None)
        return;
    const auto key = std::pair{aHandle, change.event};
    std::lock_guard lock(m_lock);
    if (change.action == Registration::Stop)
        m_timers.erase(key);
    else
        m_timers.insert_or_assign(key, Timer{aCause, change.action == Registration::Once});
}

void ScriptCallbacks::Queue(uintptr_t aFunctor, std::optional<DelayedScript> aJob)
{
    std::lock_guard lock(m_lock);
    if (aJob)
        m_jobs.insert_or_assign(aFunctor, *aJob);
    else
        m_jobs.erase(aFunctor);
}

std::optional<DelayedScript> ScriptCallbacks::Run(uintptr_t aFunctor, uint32_t aStack)
{
    std::lock_guard lock(m_lock);
    const auto job = m_jobs.extract(aFunctor);
    if (job && job.mapped().stack == aStack)
        return job.mapped();
    return {};
}

void ScriptCallbacks::CompleteItem(const DelayedScript& aJob, ScriptItemRun aRun)
{
    const auto action = CompletedItem(*View(), aJob, aRun);
    if (!action)
        return;
    std::lock_guard lock(m_lock);
    m_pending.push_back(*action);
}

void ScriptCallbacks::Dress(const NativePlan& aPlan)
{
    const auto view = View();
    if (!aPlan.items || aPlan.items->operation != ScriptOp::Dress || view->local != view->host ||
        aPlan.cause.world != view->world)
        return;
    std::lock_guard lock(m_lock);
    m_pending.push_back(*aPlan.items);
}

void ScriptCallbacks::Removed(const ScriptCause& aCause, ItemId aItem, uint32_t aCount, WatchedItem aWatch)
{
    const auto view = View();
    const auto* actor = Addressed(*view, aCause);
    if (view->local != view->host || view->world != aCause.world || !aCount || aItem == ItemId{})
        return;
    const auto op = aCause.personal ? ScriptOp::Personal : ScriptOp::Price;
    const bool party = op == ScriptOp::Price && PartyCost(aItem, aWatch);
    const bool stale = aCause.line.player != PlayerId{} &&
                       (!actor || actor->player != aCause.line.player || actor->body != aCause.line.character);
    if (!party && (!actor || aCause.departed || stale))
        return;
    const auto player = party ? aCause.line.player : actor->player;
    const auto body = party ? aCause.line.character : actor->body;
    std::lock_guard lock(m_lock);
    m_pending.push_back({op, player, body, {}, aItem, aCount, aWatch});
}

void ScriptCallbacks::Open(const ScriptCause& aCause, NativeTask aTask, uint32_t aTarget)
{
    const auto view = View();
    const auto* actor = Addressed(*view, aCause);
    const auto target = view->targets.find(aTarget);
    if (view->local != view->host || !actor || target == view->targets.end())
        return;
    const auto op = aTask == NativeTask::Training    ? ScriptOp::Training
                    : aTask == NativeTask::Inventory ? ScriptOp::Inventory
                                                     : ScriptOp::Barter;
    std::lock_guard lock(m_lock);
    m_pending.push_back({op, actor->player, actor->body, target->second});
}

uint32_t ScriptCallbacks::Race(ActorLife aOwner, uint32_t aBeast, uint32_t aCurrent, uint32_t aRequested)
{
    const std::lock_guard lock(m_lock);
    return m_shift.Race(aOwner, aBeast, aCurrent, aRequested);
}

void ScriptCallbacks::StartedQuest(uint32_t aQuest, bool aPersonal)
{
    if (!aQuest || aQuest >= 0xff000000)
        return;
    std::lock_guard lock(m_lock);
    if (aPersonal)
        m_bodyQuests.insert(aQuest);
    else
        m_bodyQuests.erase(aQuest);
}

std::vector<uint32_t> ScriptCallbacks::BodyQuests() const
{
    std::vector<uint32_t> ids{kVampireQuest, kWerewolfQuest};
    const std::lock_guard lock(m_lock);
    for (const auto quest : m_bodyQuests)
        if (quest != kVampireQuest && quest != kWerewolfQuest)
            ids.push_back(quest);
    return ids;
}

bool ScriptCallbacks::BodyQuest(uint64_t aHandle) const
{
    const std::lock_guard lock(m_lock);
    return OwnsQuest(aHandle);
}

bool ScriptCallbacks::OwnsQuest(uint64_t aHandle) const
{
    // A form or alias contains the owning quest in the low word. An effect contains its actor.
    if (!aHandle || (aHandle >> 48))
        return false;
    const auto quest = static_cast<uint32_t>(aHandle);
    if (quest == kVampireQuest || quest == kWerewolfQuest)
        return true;
    return m_bodyQuests.contains(quest);
}

bool ScriptCallbacks::InvokeBody(const ScriptCause& aCause, const BodyMethod& aMethod)
{
    if (!ValidMethod(aMethod) || !BodyQuest(aMethod.quest))
        return true; // No remote work. Leave an unsupported call to its local VM.
    const auto view = View();
    bool here{};
    for (const auto& member : view->party)
        if (ReceivesBody(*view, member, aCause, aMethod))
        {
            if (member.player == view->local)
                here = true;
            else
            {
                std::lock_guard lock(m_lock);
                m_bodies.push_back({member.body, aMethod});
            }
        }
    return here;
}

std::vector<BodyCall> ScriptCallbacks::DrainBodies()
{
    std::lock_guard lock(m_lock);
    return std::exchange(m_bodies, {});
}

void ScriptCallbacks::RequestStage(const ScriptCause& aCause, uint32_t aOrigin, uint32_t aQuest, uint32_t aStage)
{
    const auto view = View();
    if (!aOrigin || !aQuest || aQuest >= 0xff000000 || aStage >= UINT16_MAX || !aCause.personal ||
        aCause.setup || aCause.departed || view->host == view->local || aCause.line.player != view->local ||
        !Addressed(*view, aCause))
        return;
    ScriptAction order{ScriptOp::Stage, view->local, aCause.line.character};
    order.stage = {aOrigin, aQuest, static_cast<uint16_t>(aStage)};
    const std::lock_guard lock(m_lock);
    if (OwnsQuest(aOrigin) && !OwnsQuest(aQuest))
        m_pending.push_back(order);
}

void ScriptCallbacks::Granted(ScriptGrant aGrant)
{
    std::lock_guard lock(m_lock);
    m_grants.push_back(std::move(aGrant));
}

std::vector<ScriptGrant> ScriptCallbacks::DrainGrants()
{
    std::lock_guard lock(m_lock);
    return std::exchange(m_grants, {});
}

bool ScriptCallbacks::PaymentPending() const
{
    // A pending menu or a VM job that has not run is not a completed native deduction.
    std::lock_guard lock(m_lock);
    return !m_grants.empty() ||
           std::ranges::any_of(m_pending, [](const ScriptAction& action) { return action.count != 0; });
}

std::vector<ScriptAction> ScriptCallbacks::Drain()
{
    std::lock_guard lock(m_lock);
    return std::exchange(m_pending, {});
}
} // namespace Coop
