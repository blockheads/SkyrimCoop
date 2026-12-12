#pragma once
#include <core/GameLoop.h>
#include <core/Session.h>
#include <scenes/SceneTypes.h>

namespace Coop
{
class HostScenes
{
  public:
    explicit HostScenes(Session& aSession) : m_output(aSession), m_host(aSession.Local())
    {
    }
    void Show(ScreenCall aCall, std::span<const PlayerId> aPlayers);
    void Answer(GameLoop, PlayerId aSender, ScreenAnswer aAnswer);
    void Join(GameLoop, PlayerId aPlayer);
    void Leave(GameLoop, PlayerId aPlayer);
    [[nodiscard]] bool Waiting() const;
    [[nodiscard]] std::vector<ScreenReply> Replies(bool aClosing);

  private:
    struct Pending
    {
        ScreenQuestion question;
        PlayerId audience{};
        WaitingStack stack;
    };
    void Send(PlayerId aAudience, const NotifyMessage& aMessage);
    HostOutput m_output;
    PlayerId m_host;
    std::map<ActionId, Pending> m_questions;
    std::vector<ScreenReply> m_replies;
    std::map<std::pair<PlayerId, uint64_t>, ActionId> m_holders;
    ScreenLayers m_shared;
};
} // namespace Coop
