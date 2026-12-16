#include <algorithm>
#include <scripts/ScriptCallbacks.h>
#include <core/Lookup.h>
#include <scripts/rules/Dispatch.h>
#include <scripts/rules/Invocation.h>
#include <scripts/rules/Placement.h>
#include <scripts/rules/Waits.h>
#include <utility>

namespace Coop
{
ScriptCallbacks::ScriptCallbacks(ScriptView aView, std::vector<uint32_t> aLearned)
    : m_bodyQuests(aLearned.begin(), aLearned.end())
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
    return Records().Event(*View(), aEvent, aParent, timer);
}

void ScriptCallbacks::Query(uintptr_t aQuery, std::optional<ScriptCause> aParent, uint64_t aSelf,
                            std::span<const uint32_t> aArguments, std::string_view aName)
{
    const auto view = View();
    // The VM can queue a timer or lifecycle event without going through SendEvent.
    if (!aParent)
        aParent = TakeTimer(aSelf, UpdateFor(aName));
    const auto cause = Records().Query(*view, aParent, aSelf, aArguments, aName);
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
        m_stacks.insert_or_assign(aStack, ScriptStack{it->second});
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
    const EndedStack end{aStack};
    for (auto& [_, wait] : m_gifts)
        wait.step = end.Gift(wait);
    std::erase_if(m_stats, [&](const auto& wait) { return end.Forget(wait.stack); });
    std::erase_if(m_returned, [&](const auto& row) { return end.Forget(row.second.stack); });
    if (m_placing.empty())
        return;
    std::erase_if(m_placing, [&](const auto& row) { return end.Forget(row.second); });
    std::erase_if(m_places, [&](const auto& post) { return EndedStack::Withdraw(post, m_placing); });
}

ScriptPost ScriptCallbacks::WaitForPlacement(WaitingStack aStack, ScriptPlace aRequest)
{
    const std::lock_guard lock(m_lock);
    if (m_closed)
        return *m_closed;
    if (!AdmitPlacement(aStack, aRequest.action, m_placing))
        return ScriptPost::Refused;
    aRequest.ticket = ++m_ticket;
    m_placing.emplace(aRequest.ticket, aStack);
    m_places.push_back(aRequest);
    return ScriptPost::Queued;
}

std::vector<ScriptPlace> ScriptCallbacks::DrainPlacements()
{
    const std::lock_guard lock(m_lock);
    return std::exchange(m_places, {});
}

std::optional<WaitingStack> ScriptCallbacks::FinishPlacement(const ScriptPlaced& aReply, ObjectAddress aLocal)
{
    const std::lock_guard lock(m_lock);
    const auto waiting = m_placing.extract(aReply.ticket);
    if (waiting.empty())
        return {};
    if (RememberMarker(aReply, aLocal))
    {
        m_returned.emplace(aReply.ticket, ReturnedMarker{waiting.mapped(), aReply.player, aLocal.form});
        if (TrimMarkers(m_returned.size()))
            m_returned.erase(m_returned.begin());
    }
    return waiting.mapped();
}

bool ScriptCallbacks::DisablePlaced(WaitingStack aStack, uint32_t aForm)
{
    const std::lock_guard lock(m_lock);
    const auto it = std::ranges::find_if(m_returned, [&](const auto& row) {
        return CanDisable(row.second, aStack, aForm);
    });
    if (it == m_returned.end())
        return false;
    m_places.push_back({it->second.player, it->first, {}, PlacementAction::DisableMarker});
    m_returned.erase(it);
    return true;
}

std::map<uint64_t, WaitingStack> ScriptCallbacks::ClosePlacements(ScriptPost aClosed)
{
    const std::lock_guard lock(m_lock);
    if (!m_closed)
        m_closed = aClosed;
    m_places.clear();
    m_returned.clear();
    return std::exchange(m_placing, {});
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
    const auto form = ComparedPlayer(aLeft, aRight);
    if (!form)
        return false;
    const auto cause = Stack(aStack);
    return MatchesPlayer(*View(), cause, *form);
}

ScriptInvocation ScriptCallbacks::Native(uintptr_t aStack, uint64_t aCaller, uint32_t aQuest) const
{
    const auto view = View();
    ScriptOrigin origin;
    {
        const std::lock_guard lock(m_lock);
        origin = Records().Native(*view, Find(m_stacks, aStack), aCaller, aQuest);
    }
    return {view, origin.stack.cause, origin.stack.seller, origin.owned};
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
    Post(CompletedItem(*View(), aJob, aRun));
}

void ScriptCallbacks::Post(std::optional<ScriptAction> aAction)
{
    if (!aAction)
        return;
    const std::lock_guard lock(m_lock);
    m_pending.push_back(*aAction);
}

void ScriptCallbacks::Dress(const NativePlan& aPlan)
{
    Post(CompletedDress(*View(), aPlan));
}

void ScriptCallbacks::Removed(const ScriptCause& aCause, ItemId aItem, uint32_t aCount, WatchedItem aWatch)
{
    Post(RemovedItem(*View(), aCause, aItem, aCount, aWatch));
}

void ScriptCallbacks::Open(const ScriptCause& aCause, NativeTask aTask, uint32_t aTarget)
{
    Post(OpenMenu(*View(), aCause, aTask, aTarget));
}

uint32_t ScriptCallbacks::Race(ActorLife aOwner, uint32_t aBeast, uint32_t aCurrent, uint32_t aRequested)
{
    const std::lock_guard lock(m_lock);
    return m_shift.Race(aOwner, aBeast, aCurrent, aRequested);
}

ScriptStatus ScriptCallbacks::PersonalStatus() const
{
    ScriptStatus status;
    status.refusedFields = refusedFields.load(std::memory_order_relaxed);
    status.learned.assign(m_bodyQuests.begin(), m_bodyQuests.end());
    for (size_t i = 0; i < m_dropped.size(); ++i)
        status.dropped[i] = m_dropped[i].load(std::memory_order_relaxed);
    return status;
}

std::vector<uint32_t> ScriptCallbacks::BodyQuests() const
{
    std::vector<uint32_t> ids{kVampireQuest, kWerewolfQuest};
    ids.insert(ids.end(), m_bodyQuests.begin(), m_bodyQuests.end());
    return ids;
}

bool ScriptCallbacks::BodyQuest(uint64_t aHandle) const
{
    return Records().Personal(aHandle);
}

void ScriptCallbacks::Dropped(BodyDrop aReason)
{
    static_assert(kBodyDropNames.size() <= 32);
    const auto index = static_cast<size_t>(aReason);
    if (!m_dropped[index].fetch_add(1, std::memory_order_relaxed))
        m_warnings.fetch_or(1u << index, std::memory_order_relaxed);
}

uint32_t ScriptCallbacks::TakeWarnings()
{
    return m_warnings.load(std::memory_order_relaxed) ? m_warnings.exchange(0) : 0;
}

bool ScriptCallbacks::InvokeBody(const ScriptCause& aCause, const BodyMethod& aMethod, std::optional<BodyDrop> aProblem)
{
    const auto plan = Records().Invoke(*View(), aCause, aMethod, aProblem);
    for (const auto reason : plan.drops)
        Dropped(reason);
    for (const auto body : plan.send)
    {
        const std::lock_guard lock(m_lock);
        m_bodies.push_back({body, aMethod});
    }
    return plan.local;
}

std::vector<BodyCall> ScriptCallbacks::DrainBodies()
{
    std::lock_guard lock(m_lock);
    return std::exchange(m_bodies, {});
}

void ScriptCallbacks::RequestStage(const ScriptCause& aCause, uint32_t aOrigin, uint32_t aQuest, uint32_t aStage)
{
    Post(Records().RequestStage(*View(), aCause, aOrigin, aQuest, aStage));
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

ScriptWaits ScriptCallbacks::Waiting() const
{
    return {!m_placing.empty(), !m_places.empty(), !m_stats.empty(), !m_grants.empty(), !m_gifts.empty(), m_pending};
}

bool ScriptCallbacks::SavePending() const
{
    const bool sightPending = sight.Waiting();
    const std::lock_guard lock(m_lock);
    return SaveScripts(Waiting(), sightPending, false, 0).pending;
}

std::vector<ScriptAction> ScriptCallbacks::Drain()
{
    std::lock_guard lock(m_lock);
    return std::exchange(m_pending, {});
}
} // namespace Coop
