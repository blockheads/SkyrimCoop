#include <algorithm>
#include <core/Lookup.h>
#include <quests/QuestInput.h>
#include <utility>

namespace Coop
{
void QuestInput::Changed(uint32_t aQuest)
{
    const std::lock_guard lock(m_lock);
    m_changes.quests.insert(aQuest);
}

void QuestInput::Moved(uint32_t aReference)
{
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

void QuestInput::Personal(uint32_t aQuest)
{
    const std::lock_guard lock(m_lock);
    m_personal.insert(aQuest);
}

bool QuestInput::Shared(uint32_t aQuest) const
{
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
    const auto member = std::ranges::find_if(aView.party, [&](const ScriptMember& entry) {
        if (ticket)
            return entry.player == ticket->player && entry.body == ticket->body && entry.handle == ticket->handle;
        return aVisit.character && aVisit.character == (entry.player == aView.local ? m_localHandle : entry.handle);
    });
    if (member == aView.party.end())
        return {!ticket}; // Never roll a departed guest's event for the host.
    if (ticket && member->player != aView.local && (!member->copy || !member->alive))
        return {};
    if (aVisit.source == StorySource::Arrival)
    {
        if (!ticket && member->player != aView.local)
            return {}; // Its owner's CLOC is authoritative, not movement of a copy.
        std::erase_if(m_locations.occupied, [&](const auto& at) {
            return std::ranges::find(aView.party, at.first, &ScriptMember::player) == aView.party.end();
        });
        if ((!ticket || !ticket->visited) && !m_locations.Enter(member->player, aVisit.location))
            return {};
        // A timed-out native visit resumes the same arrival.
        if (!ticket)
        {
            m_raised[aVisit.id] = {member->player, member->body, member->handle, true};
            return {true};
        }
        ticket->visited = true;
    }
    if (member->player == aView.local)
        return {true};
    return {true, ScriptCause{aView.world, {{}, {}, member->player, member->body}}};
}

void QuestInput::Done(uint32_t aId)
{
    const std::lock_guard lock(m_lock);
    m_raised.erase(aId);
}
} // namespace Coop
