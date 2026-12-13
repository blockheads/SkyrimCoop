#include <Messages/ScriptMessages.h>
#include <Messages/WorldMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <quests/HostQuests.h>
#include <quests/rules/Journal.h>

namespace Coop
{
namespace
{
ActorLife ActorFor(const ScriptView& aView, uint32_t aForm)
{
    if (const auto* actor = Find(aView.targets, aForm))
        return *actor;
    for (const auto& member : aView.party)
        if (member.copy && member.copy->form == aForm)
            return member.body;
    return {};
}
} // namespace

void HostQuests::Request(GameLoop, PlayerId aSender, const ActorFacts& aPlayer, const StoryDeed& aDeed,
                         uint64_t aNow)
{
    if (aSender != m_here && OwnsDeed(aSender, aPlayer, aDeed))
        m_deeds.push_back({aSender, aDeed, aNow});
}

void HostQuests::Raise(QuestPort& aPort, QuestInput& aInput, const ScriptView& aView, const CopyView& aActors,
                       uint64_t aNow)
{
    // A fresh seat can report arrival before its first copy has finished building.
    std::erase_if(m_deeds, [&](const Pending& pending) {
        const auto& deed = pending.deed;
        const auto who = std::ranges::find(aView.party, pending.sender, &ScriptMember::player);
        if (who == aView.party.end() || who->body != deed.player || !who->alive)
            return true;
        const auto* actor = Find(aActors.actors, deed.player.actor);
        if (!who->copy || !who->handle || !actor || !actor->ready || actor->binding != who->copy)
            return aNow - pending.since >= 5000;
        if (const auto schema = aPort.Schema(deed.type); schema && FitsStory(*schema, deed))
            if (const auto id = aPort.Raise(deed, *who->copy))
                aInput.Raised(*id, *who);
        return true;
    });
}

void HostQuests::Track(uint32_t aQuest, const std::set<uint32_t>& aReferences)
{
    if (const auto* previous = Find(m_roles, aQuest))
    {
        if (*previous == aReferences)
            return;
        for (const auto form : *previous)
        {
            auto& quests = m_watched.at(form);
            quests.erase(aQuest);
            if (quests.empty())
            {
                m_watched.erase(form);
                m_watchChanged = true;
            }
        }
        m_roles.erase(aQuest);
    }
    if (!aReferences.empty())
    {
        m_roles.emplace(aQuest, aReferences);
        for (const auto form : aReferences)
        {
            auto& quests = m_watched[form];
            if (quests.empty())
                m_watchChanged = true;
            quests.insert(aQuest);
        }
    }
}

void HostQuests::WriteSnapshot(PlayerId aPlayer, uint64_t aSaved)
{
    if (aPlayer != m_here)
        m_joining[aPlayer] = aSaved;
}

void HostQuests::SendSnapshots(QuestPort& aPort, const QuestInput& aInput)
{
    for (const auto& [player, saved] : m_joining)
    {
        JournalPage page{true};
        std::set<uint32_t> history;
        for (const auto& [form, row] : m_current)
        {
            const auto copy = CatchUp(row.record, row.changed, saved);
            if (copy == JournalCopy::None || !aInput.Shared(form))
                continue;
            if (copy == JournalCopy::WithLog)
                history.insert(form);
            page.records.push_back(row.record);
            if (page.records.size() == 64)
            {
                m_out.SendTo(player, MessageFrom<NotifyQuests>(page));
                page.records.clear();
            }
        }
        // Keep the full occurrence count only for a changed quest. Guest history includes its saved prefix.
        if (!history.empty())
            for (const auto& entry : aPort.History())
                if (history.contains(entry.quest))
                    page.history.push_back(entry);
        // An empty world still opens the live stream.
        m_out.SendTo(player, MessageFrom<NotifyQuests>(page));
    }
    m_joining.clear();
}

void HostQuests::BetweenFrames(GameLoop, QuestPort& aPort, QuestInput& aInput, const ScriptView& aView,
                               const CopyView& aActors, const QuestObjectId& aObjects, uint64_t aNow)
{
    aInput.LocalHandle(aPort.PlayerHandle());
    Raise(aPort, aInput, aView, aActors, aNow);
    auto changes = aInput.Drain();
    std::set<uint32_t> beforeScan;
    if (m_initial)
    {
        // A reset after load can already look empty. Only untouched rows belong to the baseline.
        beforeScan = changes.quests;
        for (const auto form : aPort.Quests())
            changes.quests.insert(form);
    }
    for (const auto ref : changes.moved)
        if (const auto* quests = Find(m_watched, ref))
            changes.quests.insert(quests->begin(), quests->end());
    if (aNow >= m_nextCheck || !m_joining.empty())
    {
        // A created role can gain or lose a shared identity without an alias write.
        changes.quests.insert(m_dynamic.begin(), m_dynamic.end());
        m_nextCheck = aNow + 1000;
    }
    JournalPage live;
    std::set<uint32_t> heard;
    for (const auto& entry : changes.notices)
        heard.insert(entry.quest);
    std::set<uint32_t> included;
    for (const auto form : changes.quests)
    {
        if (!aInput.Shared(form))
            continue;
        auto next = aPort.Read(form);
        if (!next)
            continue;
        std::set<uint32_t> references;
        m_dynamic.erase(form);
        for (auto& role : next->roles)
        {
            const auto ref = role.target.form;
            if (ref && ref != 0x14 && role.kind == RoleKind::Reference)
                references.insert(ref);
            if (ref >= 0xff000000)
            {
                m_dynamic.insert(form);
                role = NameRole(role, ActorFor(aView, ref), aObjects(ref));
            }
        }
        if (!ValidQuest(*next))
            continue;
        Track(form, references);
        const auto* was = Find(m_current, form);
        if (was && was->record == *next && !heard.contains(form))
            continue;
        if (!m_initial)
        {
            live.records.push_back(*next);
            included.insert(form);
        }
        const auto changed = m_initial && !beforeScan.contains(form) ? kJournalBaseline : ++m_revision;
        m_current[form] = {std::move(*next), changed};
    }
    if (m_watchChanged)
    {
        std::set<uint32_t> watched;
        for (const auto& [form, quests] : m_watched)
            watched.insert(form);
        aInput.Watch(std::move(watched));
        m_watchChanged = false;
    }
    m_initial = false;
    for (const auto& entry : changes.notices)
        if (included.contains(entry.quest))
            live.notices.push_back(entry);
    if (!live.records.empty())
        m_out.Broadcast(MessageFrom<NotifyQuests>(live), m_here);
    SendSnapshots(aPort, aInput);
}
} // namespace Coop
