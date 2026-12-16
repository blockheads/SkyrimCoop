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
        if (!SubmitDeed(aLocal, player, event))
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
    if (!m_port)
        return;
    if (const auto* page = MessageAs<NotifyQuests>(aNotice); page && AcceptJournal(m_input->host, m_installed, *page))
    {
        m_installed = true;
        m_pages.push_back(*page);
    }
}

std::optional<LocatedRole> Quests::Locate(uint32_t aQuest, AliasPlan aPlan, const QuestObjectHere& aObjects)
{
    if (aPlan.step == AliasLookup::Missing)
        return {};
    if (aPlan.step == AliasLookup::Object)
    {
        const auto address = aObjects(aPlan.target.role.target);
        if (!address)
            return {};
        aPlan.target.form = address->form;
        aPlan.target.handle = address->handle;
    }
    return m_port->Locate(aQuest, aPlan.target);
}

void Quests::Show(uint32_t aQuest, std::span<const QuestRole> aRoles, const CopyView& aView,
                  const QuestObjectHere& aObjects, bool aRetry, bool aStopped)
{
    const auto previous = m_input->Roles(aQuest);
    auto shown = RetryAliases(aRetry, aRoles) ? previous : ShownRoles{};
    std::vector<QuestRole> waiting;
    for (const auto& role : aRoles)
    {
        const auto plan = LookupRole(role, aView.local, Find(aView.actors, role.actor.actor));
        if (plan.step == AliasLookup::Skip)
            continue;
        const auto change = ShowRole(role, Locate(aQuest, plan, aObjects));
        shown[role.slot] = change.address;
        if (change.promote)
        {
            const auto handle = change.address.handle;
            m_promoted[handle] = HoldAlias(Find(m_promoted, handle), aQuest);
        }
        if (change.retry)
            waiting.push_back(role);
    }
    if (aRetry || !waiting.empty())
        m_waiting[aQuest] = std::move(waiting);
    // HUDMenu's normal target refresh reads the new slots, even for an already listed objective.
    if (!UpdateAliases(aRetry, shown, previous))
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
        if (!ReleaseAlias(entry.second))
            return false;
        m_port->Release(entry.second.owner, entry.first);
        return true;
    });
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
        const bool shared = m_input->Shared(quest);
        const auto before = shared ? m_port->Flags(quest) : std::nullopt;
        if (const auto plan = OpenJournal(shared, before, record.flags, live.contains(quest)))
        {
            opened.insert(quest);
            m_port->Open(quest, plan->start);
            Show(quest, record.roles, aView, aObjects, false, plan->stopped);
        }
    }
    if (!aPage.history.empty())
        for (const auto& entry : MissingEntries(m_port->History(), aPage.history))
            if (m_input->Shared(entry.quest))
                m_port->Append(entry);
    for (const auto& notice : aPage.notices)
        if (JournalOpened(opened, notice.quest))
            m_port->Notice(notice);
    for (const auto& record : aPage.records)
    {
        if (!JournalOpened(opened, record.form))
            continue;
        if (const auto notice = RestoreJournal(m_port->Flags(record.form), record.flags, aPage.snapshot))
            m_port->Restore(record, *notice, aPage.snapshot);
    }
}

void Quests::BetweenFrames(GameLoop, const CopyView& aView, const QuestObjectHere& aObjects, uint64_t aNow)
{
    if (!m_port || m_input->host || !m_session.AcceptingInput())
        return;
    Submit(aView.local);
    // A newly cleared role supersedes even a retry already due in this frame.
    const auto plan = CheckAliases(m_waiting, m_pages, aNow, m_nextRetry);
    for (const auto form : plan.superseded)
        m_waiting.erase(form);
    if (plan.next)
    {
        m_nextRetry = *plan.next;
        for (auto& [quest, roles] : m_waiting)
            Show(quest, RetryRoles(m_input->Shared(quest), roles), aView, aObjects, true);
        std::erase_if(m_waiting, [](const auto& entry) { return entry.second.empty(); });
    }
    for (const auto& page : m_pages)
        Apply(page, aView, aObjects);
    m_pages.clear();
}
} // namespace Coop
