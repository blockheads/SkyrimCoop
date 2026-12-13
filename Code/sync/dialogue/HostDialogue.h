#pragma once
#include <core/GameLoop.h>
#include <core/Session.h>
#include <dialogue/DialoguePort.h>
#include <dialogue/rules/Conversation.h>
#include <party/ActivityTypes.h>
#include <utility>

namespace Coop
{
class HostDialogue
{
  public:
    explicit HostDialogue(Session& aSession) : m_out(aSession), m_host(aSession.Local())
    {
    }

    void Request(GameLoop, PlayerId aSender, const DialogueVote& aVote)
    {
        m_pending.push_back({aSender, aVote});
    }
    [[nodiscard]] std::vector<DialogueRequest> Drain(GameLoop)
    {
        return std::exchange(m_pending, {});
    }
    void Present(GameLoop, PlayerId aPlayer, bool aAlive);
    void Observe(GameLoop, DialoguePort& aPort, std::span<Talker> aParty, const ActorFacts& aSpeaker);
    [[nodiscard]] VoteResult Act(GameLoop, DialoguePort& aPort, std::span<Talker> aParty,
                                 const DialogueRequest& aRequest, const ActorFacts& aSpeaker);
    void Speech(GameLoop, NpcSpeech aSpeech, const ActorFacts& aSpeaker);
    [[nodiscard]] const Conversation& Current() const
    {
        return m_current;
    }

  private:
    void Refresh(DialoguePort& aPort, std::span<Talker> aParty);
    void Finish(DialoguePort& aPort);
    void Begin(DialoguePort& aPort, std::span<Talker> aParty, const DialogueRequest& aRequest);
    void Reply(DialoguePort& aPort, std::span<Talker> aParty, PlayerId aPlayer, const DialogueLine& aLine);
    void Publish();
    void Restore(PlayerId aPlayer);
    void Refuse(PlayerId aPlayer, std::string aReason);
    HostOutput m_out;
    PlayerId m_host;
    Conversation m_current, m_sent;
    std::vector<JudgedRow> m_rows;
    std::vector<DialogueRequest> m_pending;
    uint64_t m_build{};
    bool m_canSkip{};
    std::optional<uint32_t> m_skipped;
};
} // namespace Coop
