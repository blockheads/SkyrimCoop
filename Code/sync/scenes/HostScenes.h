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
    void Notice(GameLoop, PlayerId aSender, const ScreenNotice& aNotice, std::span<const PlayerId> aPlayers);
    void Answer(GameLoop, PlayerId aSender, ScreenAnswer aAnswer);
    void Join(GameLoop, PlayerId aPlayer);
    void Leave(GameLoop, PlayerId aPlayer);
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
    // Local restrictions have separate holders, including when the same script later takes movement.
    std::map<uint64_t, ScreenChange> m_restrictions;
    std::vector<ScreenReply> m_replies;
    // Only active holds. A private hold can never be inherited by a joiner.
    std::map<std::pair<PlayerId, uint64_t>, ScreenLayers> m_holders;
};
} // namespace Coop
