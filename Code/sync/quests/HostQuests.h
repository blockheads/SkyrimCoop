#pragma once
#include <copy/CopyTypes.h>
#include <core/GameLoop.h>
#include <core/Session.h>
#include <functional>
#include <quests/QuestInput.h>
#include <quests/QuestPort.h>
#include <quests/QuestTypes.h>

namespace Coop
{
using QuestObjectId = std::function<ObjectId(uint32_t)>;

class HostQuests
{
  public:
    explicit HostQuests(Session& aSession) : m_out(aSession), m_here(aSession.Local()) {}
    [[nodiscard]] uint64_t Revision() const
    {
        return m_initial ? kNoJournalRevision : m_revision;
    }
    void WriteSnapshot(PlayerId aPlayer, uint64_t aSaved = kNoJournalRevision);
    void Request(GameLoop, PlayerId aSender, const ActorFacts& aPlayer, const StoryDeed& aDeed, uint64_t aNow);
    void BetweenFrames(GameLoop, QuestPort& aPort, QuestInput& aInput, const ScriptView& aView,
                       const CopyView& aActors, const QuestObjectId& aObjects, uint64_t aNow);

  private:
    struct Row
    {
        QuestRecord record;
        uint64_t changed{};
    };
    struct Pending
    {
        PlayerId sender{};
        StoryDeed deed;
        uint64_t since{};
    };
    void Raise(QuestPort& aPort, QuestInput& aInput, const ScriptView& aView, const CopyView& aActors, uint64_t aNow);
    void Track(uint32_t aQuest, const std::set<uint32_t>& aReferences);
    void SendSnapshots(QuestPort& aPort, const QuestInput& aInput);

    HostOutput m_out;
    PlayerId m_here;
    bool m_initial{true};
    bool m_watchChanged{};
    uint64_t m_nextCheck{};
    std::vector<Pending> m_deeds;
    uint64_t m_revision{kJournalBaseline};
    std::map<PlayerId, uint64_t> m_joining;
    std::map<uint32_t, Row> m_current;
    std::map<uint32_t, std::set<uint32_t>> m_roles, m_watched;
    std::set<uint32_t> m_dynamic;
};
} // namespace Coop
