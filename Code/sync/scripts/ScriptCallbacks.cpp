#include <algorithm>
#include <scripts/ScriptCallbacks.h>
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

std::optional<ScriptCause> ScriptCallbacks::Event(ScriptEvent aEvent, std::optional<ScriptCause> aParent)
{
    std::optional<ScriptCause> timer;
    const auto event = UpdateFor(aEvent.name);
    if (event != UpdateEvent::None)
    {
        // One delivery can fan out to multiple queries for the same handle.
        std::lock_guard lock(m_lock);
        const auto it = m_timers.find({aEvent.handle, event});
        if (it != m_timers.end())
        {
            timer = it->second.cause;
            timer->timer = true;
            if (it->second.once)
                m_timers.erase(it);
        }
    }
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
    // A direct VM query (notably OnInit) need not pass through SendEvent.
    const auto cause = MarkSetup(Invocation(*view, aParent, aSelf, actor), aName);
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

ScriptInvocation ScriptCallbacks::Native(uintptr_t aStack, uint64_t aCaller) const
{
    const auto view = View();
    {
        std::lock_guard lock(m_lock);
        if (const auto it = m_stacks.find(aStack); it != m_stacks.end())
            return {view, it->second.cause, it->second.seller};
    }
    // A loaded stack has no saved ancestry. Its actual effect or player can still identify the owner.
    return {view, Invocation(*view, {}, aCaller, 0)};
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

void ScriptCallbacks::StartedQuest(uint32_t aQuest, bool aPersonal)
{
    std::lock_guard lock(m_lock);
    if (aPersonal)
        m_bodyQuests.insert(aQuest);
    else
        m_bodyQuests.erase(aQuest);
}

bool ScriptCallbacks::BodyQuest(uint32_t aQuest) const
{
    std::lock_guard lock(m_lock);
    return m_bodyQuests.contains(aQuest);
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
