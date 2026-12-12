#include <algorithm>
#include <core/Lookup.h>
#include <quests/QuestInput.h>
#include <scripts/ScriptCallbacks.h>
#include <utility>

namespace Coop
{
void QuestInput::Changed(uint32_t aQuest)
{
    const std::lock_guard lock(m_lock);
    m_changes.quests.insert(aQuest);
}

void QuestInput::Watch(std::set<uint32_t> aForms)
{
    m_watched.store(std::make_shared<const std::set<uint32_t>>(std::move(aForms)));
}

void QuestInput::Moved(uint32_t aReference)
{
    const auto watched = m_watched.load();
    if (!watched || !watched->contains(aReference))
        return;
    const std::lock_guard lock(m_lock);
    m_changes.moved.insert(aReference);
}

void QuestInput::Notice(JournalNotice aNotice)
{
    const std::lock_guard lock(m_lock);
    m_changes.notices.push_back(aNotice);
    m_changes.quests.insert(aNotice.quest);
}

JournalChanges QuestInput::Drain()
{
    const std::lock_guard lock(m_lock);
    return std::exchange(m_changes, {});
}

std::optional<RoleAddress> QuestInput::Role(uint32_t aQuest, uint32_t aSlot) const
{
    if (scripts && scripts->BodyQuest(aQuest))
        return {};
    const std::lock_guard lock(m_lock);
    if (m_personal.contains(aQuest))
        return {};
    if (m_stopped.contains(aQuest))
        return RoleAddress{};
    if (const auto* roles = Find(m_shown, aQuest))
        if (const auto* role = Find(*roles, aSlot))
            return *role;
    return {};
}

ShownRoles QuestInput::Roles(uint32_t aQuest) const
{
    const std::lock_guard lock(m_lock);
    if (const auto* roles = Find(m_shown, aQuest))
        return *roles;
    return {};
}

void QuestInput::Show(uint32_t aQuest, ShownRoles aRoles, bool aStopped)
{
    const std::lock_guard lock(m_lock);
    if (aStopped)
        m_stopped.insert(aQuest);
    else
        m_stopped.erase(aQuest);
    if (aRoles.empty())
        m_shown.erase(aQuest);
    else
        m_shown[aQuest].swap(aRoles);
}

void QuestInput::Personal(uint32_t aQuest)
{
    const std::lock_guard lock(m_lock);
    m_personal.insert(aQuest);
}

bool QuestInput::Shared(uint32_t aQuest) const
{
    if (scripts && scripts->BodyQuest(aQuest))
        return false;
    const std::lock_guard lock(m_lock);
    return !m_personal.contains(aQuest);
}

void QuestInput::LocalHandle(uint32_t aHandle)
{
    const std::lock_guard lock(m_lock);
    m_localHandle = aHandle;
}

void QuestInput::Raised(uint32_t aId, const ScriptMember& aPlayer)
{
    const std::lock_guard lock(m_lock);
    m_raised[aId] = {aPlayer.player, aPlayer.body, aPlayer.handle};
}

StoryChoice QuestInput::Begin(StoryVisit aVisit, const ScriptView& aView)
{
    if (!host)
        return {};
    const std::lock_guard lock(m_lock);
    auto* ticket = Find(m_raised, aVisit.id);
    const auto choice = DecideVisit(aView, aVisit, m_localHandle, ticket);
    if (!choice.process || aVisit.source != StorySource::Arrival || (ticket && ticket->visited))
        return choice;
    // A non-player's location change is ordinary world work.
    if (!ticket && (!m_localHandle || aVisit.character != m_localHandle))
        return choice;
    std::erase_if(m_locations.occupied, [&](const auto& at) {
        return std::ranges::find(aView.party, at.first, &ScriptMember::player) == aView.party.end();
    });
    if (!m_locations.Enter(ticket ? ticket->player : aView.local, aVisit.location))
        return {};
    if (!ticket)
    {
        const auto local = std::ranges::find(aView.party, aView.local, &ScriptMember::player);
        if (local != aView.party.end())
            m_raised[aVisit.id] = {local->player, local->body, local->handle, true};
    }
    else
        ticket->visited = true;
    return choice;
}

void QuestInput::Done(uint32_t aId)
{
    const std::lock_guard lock(m_lock);
    m_raised.erase(aId);
}
} // namespace Coop
