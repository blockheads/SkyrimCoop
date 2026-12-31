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

std::optional<LocatedRole> Quests::Locate(uint32_t aQuest, const QuestRole& aRole, const CopyView& aView,
                                           const QuestObjectHere& aObjects)
{
    RoleTarget local{aRole};
    if (aRole.kind == RoleKind::Actor)
    {
        if (aRole.actor == aView.local)
            local.form = kPlayerRef;
        else
        {
            const auto* actor = Find(aView.actors, aRole.actor.actor);
            if (!actor || !actor->ready || !actor->binding || actor->binding->body != aRole.actor ||
                actor->record.actor.body != aRole.actor)
                return {};
            local.copy = actor->binding;
        }
    }
    else if (aRole.target.birth != ActionId{} && !NamesDrop(aRole.target))
    {
        const auto address = aObjects(aRole.target);
        if (!address)
            return {};
        local.form = address->form;
        local.handle = address->handle;
    }
    else
        local.form = aRole.target.form;
    return m_port->Locate(aQuest, local);
}

void Quests::Show(uint32_t aQuest, const std::vector<QuestRole>& aRoles, const CopyView& aView,
                  const QuestObjectHere& aObjects, bool aRetry, bool aStopped)
{
    const auto previous = m_input->Roles(aQuest);
    auto shown = aRetry && !aRoles.empty() ? previous : ShownRoles{};
    std::vector<QuestRole> waiting;
    for (const auto& role : aRoles)
    {
        if (role.kind == RoleKind::Unshared)
            continue;
        const auto target = Locate(aQuest, role, aView, aObjects);
        // Hide the previous life even while its replacement is missing.
        shown[role.slot] = target ? target->address : RoleAddress{};
        if (target && target->promoted)
            m_promoted.try_emplace(target->address.handle, Promotion{aQuest});
        if (target && NewlyFilled(role, target->address, Find(previous, role.slot)))
            m_port->Bind(aQuest, role.slot, target->address.handle);
        if (!target || role.kind == RoleKind::Actor || role.target.birth != ActionId{})
            waiting.push_back(role);
    }
    if (aRetry || !waiting.empty())
        m_waiting[aQuest] = std::move(waiting);
    // HUDMenu's normal target refresh reads the new slots, even for an already listed objective.
    if (aRetry && shown == previous)
        return;
    m_input->Show(aQuest, shown, aStopped);

    // Once loaded, other quests see an already persistent form. Keep its original owner until
    // the last slot in the last quest lets go. Never release persistence inherited from the save.
    if (m_promoted.empty())
        return;
    for (const auto& [slot, role] : previous)
        if (auto* held = Find(m_promoted, role.handle))
            held->quests.erase(aQuest);
    for (const auto& [slot, role] : shown)
        if (auto* held = Find(m_promoted, role.handle))
            held->quests.insert(aQuest);
    std::erase_if(m_promoted, [&](const auto& entry) {
        if (!entry.second.quests.empty())
            return false;
        m_port->Release(entry.second.owner, entry.first);
        return true;
    });
}

void Quests::Apply(const JournalPage& aPage, const CopyView& aView, const QuestObjectHere& aObjects)
{
    std::set<uint32_t> live, opened, started;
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
        if (record.text.instance && m_port->Word(quest, record.text))
            started.insert(quest);
        Show(quest, record.roles, aView, aObjects, false, !(record.flags & kQuestStarted));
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
        m_port->Restore(record, FinishJournal(*flags, record.flags, aPage.snapshot), aPage.snapshot,
                        started.contains(record.form));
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
            if (m_input->Shared(quest))
                Show(quest, roles, aView, aObjects, true);
            else
                Show(quest, {}, aView, aObjects, true);
        }
        std::erase_if(m_waiting, [](const auto& entry) { return entry.second.empty(); });
    }
    for (const auto& page : m_pages)
        Apply(page, aView, aObjects);
    m_pages.clear();
}
} // namespace Coop
