#include <Messages/ScriptMessages.h>
#include <Messages/WorldMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <quests/Quests.h>
#include <quests/rules/Journal.h>

namespace Coop
{
void Quests::Submit(ActorLife aLocal)
{
    for (const auto& [player, event] : m_input->deeds.Drain())
    {
        if (player != aLocal || event.schema.fields.size() > event.values.size())
            continue;
        std::array<StoryReference, 6> refs{};
        for (size_t i = 0; i < event.schema.fields.size(); ++i)
            if (event.schema.fields[i] == StoryField::Handle && event.values[i])
                refs[i] = m_port->Identify(event.values[i]);
        if (const auto deed = DescribeStory(event, player, refs))
            m_session.Send(MessageFrom<StoryEventRequest>(*deed));
    }
}

void Quests::OnNotice(GameLoop, const NotifyMessage& aNotice)
{
    if (!m_port || m_input->host)
        return;
    if (const auto* page = MessageAs<NotifyQuests>(aNotice); page && (m_installed || page->snapshot) && ValidJournal(*page))
    {
        m_installed = true;
        m_pages.push_back(*page);
    }
}

bool Quests::Fill(uint32_t aQuest, const QuestRole& aRole, const CopyView& aView, const QuestObjectHere& aObjects)
{
    RoleTarget local{aRole};
    if (aRole.kind == RoleKind::Unshared)
        return true;
    if (aRole.kind == RoleKind::Actor)
    {
        if (aRole.actor == aView.local)
            local.form = 0x14;
        else
        {
            const auto* actor = Find(aView.actors, aRole.actor.actor);
            if (!actor || !actor->ready || !actor->binding || actor->binding->body != aRole.actor ||
                actor->record.actor.body != aRole.actor)
                return false;
            local.copy = actor->binding;
        }
    }
    else if (aRole.target.birth != ActionId{})
    {
        const auto address = aObjects(aRole.target);
        if (!address)
            return false;
        local.form = address->form;
        local.handle = address->handle;
    }
    else
        local.form = aRole.target.form;
    return m_port->Fill(aQuest, local);
}

void Quests::Apply(const JournalPage& aPage, const CopyView& aView, const QuestObjectHere& aObjects)
{
    std::set<uint32_t> live, opened;
    for (const auto& notice : aPage.notices)
        live.insert(notice.quest);
    for (const auto& record : aPage.records)
    {
        const auto quest = record.form;
        m_waiting.erase(quest);
        if (!m_input->Shared(quest))
            continue;
        const auto before = m_port->Flags(quest);
        if (!before)
            continue;
        opened.insert(quest);
        m_port->Open(quest, BeginJournal(*before, record.flags, live.contains(quest)));
        for (const auto& role : record.roles)
        {
            const bool applied = Fill(quest, role, aView, aObjects);
            // A live copy can be rebuilt under the same life. Recheck only these roles and missing targets.
            if (!applied || role.kind == RoleKind::Actor || role.target.birth != ActionId{})
                m_waiting[quest].push_back(role);
        }
    }
    if (!aPage.history.empty())
        for (const auto& entry : MissingEntries(m_port->History(), aPage.history))
            if (m_input->Shared(entry.quest))
                m_port->Append(entry);
    for (const auto& notice : aPage.notices)
        if (opened.contains(notice.quest))
            m_port->Notice(notice);
    for (const auto& record : aPage.records)
    {
        if (!opened.contains(record.form))
            continue;
        const auto flags = m_port->Flags(record.form);
        if (!flags)
            continue;
        if (!(record.flags & kQuestStarted) && (*flags & kQuestStarted))
            m_port->ClearRoles(record.form);
        m_port->Restore(record, FinishJournal(*flags, record.flags, aPage.snapshot), aPage.snapshot);
    }
}

void Quests::BetweenFrames(GameLoop, const CopyView& aView, const QuestObjectHere& aObjects, uint64_t aNow)
{
    if (!m_port || m_input->host || !m_session.AcceptingInput())
        return;
    Submit(aView.local);
    // A newly cleared role supersedes even a retry already due in this frame.
    for (const auto& page : m_pages)
        for (const auto& record : page.records)
            m_waiting.erase(record.form);
    if (!m_waiting.empty() && aNow >= m_nextRetry)
    {
        m_nextRetry = aNow + 250;
        for (auto& [quest, roles] : m_waiting)
        {
            if (!m_input->Shared(quest))
                roles.clear();
            std::erase_if(roles, [&](const auto& role) {
                return Fill(quest, role, aView, aObjects) && role.kind != RoleKind::Actor &&
                       role.target.birth == ActionId{};
            });
        }
        std::erase_if(m_waiting, [](const auto& entry) { return entry.second.empty(); });
    }
    for (const auto& page : m_pages)
        Apply(page, aView, aObjects);
    m_pages.clear();
}
} // namespace Coop
