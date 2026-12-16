#include <core/Lookup.h>
#include <quests/QuestInput.h>
#include <quests/rules/Journal.h>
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
    const bool shared = Shared(aQuest);
    const std::lock_guard lock(m_lock);
    const auto* roles = Find(m_shown, aQuest);
    return ReadRole(shared, m_stopped.contains(aQuest), roles ? Find(*roles, aSlot) : nullptr);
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

bool QuestInput::Shared(uint32_t aQuest) const
{
    return SharedJournal(personalQuest ? std::optional{personalQuest(aQuest)} : std::nullopt);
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
    const std::lock_guard lock(m_lock);
    auto plan = BeginVisit(host, &aView, aVisit, m_localHandle, Find(m_raised, aVisit.id), m_locations);
    if (plan.locations)
        m_locations = std::move(*plan.locations);
    if (plan.remember)
        m_raised[aVisit.id] = *plan.remember;
    return plan.choice;
}

void QuestInput::Done(uint32_t aId)
{
    const std::lock_guard lock(m_lock);
    m_raised.erase(aId);
}
} // namespace Coop
