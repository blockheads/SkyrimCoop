#pragma once
#include <copy/CopyTypes.h>
#include <core/GameLoop.h>
#include <core/Session.h>
#include <functional>
#include <quests/QuestInput.h>
#include <quests/QuestPort.h>
#include <world/ObjectTypes.h>

namespace Coop
{
using QuestObjectHere = std::function<std::optional<ObjectAddress>(ObjectId)>;

class Quests
{
  public:
    Quests(Session& aSession, PlayerId aHost, QuestPort* apPort)
        : m_session(aSession), m_port(apPort), m_input(std::make_shared<QuestInput>(aSession.Local() == aHost))
    {
    }
    [[nodiscard]] std::shared_ptr<QuestInput> Input() const
    {
        return m_input;
    }
    void OnNotice(GameLoop, const NotifyMessage& aNotice);
    void BetweenFrames(GameLoop, const CopyView& aView, const QuestObjectHere& aObjects, uint64_t aNow);

  private:
    void Submit(ActorLife aLocal);
    void Apply(const JournalPage& aPage, const CopyView& aView, const QuestObjectHere& aObjects);
    bool Fill(uint32_t aQuest, const QuestRole& aRole, const CopyView& aView, const QuestObjectHere& aObjects);
    Session& m_session;
    QuestPort* m_port;
    std::shared_ptr<QuestInput> m_input;
    bool m_installed{};
    std::vector<JournalPage> m_pages;
    std::map<uint32_t, std::vector<QuestRole>> m_waiting;
    uint64_t m_nextRetry{};
};
} // namespace Coop
