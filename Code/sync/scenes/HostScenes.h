#pragma once
#include <core/GameLoop.h>
#include <core/Session.h>
#include <scenes/SceneTypes.h>

namespace Coop
{
struct ScenePort;

class HostScenes
{
  public:
    HostScenes(Session& aSession, const ScenePort* apPort)
        : m_output(aSession), m_host(aSession.Local()), m_port(apPort)
    {
    }
    void Presented(GameLoop, ActionId aLast)
    {
        m_presented = aLast;
    }
    void Show(ScreenCall aCall, std::span<const PlayerId> aPlayers);
    void Answer(GameLoop, PlayerId aSender, ScreenAnswer aAnswer);
    [[nodiscard]] std::vector<uint32_t> CaptureImages(GameLoop) const;
    void Join(GameLoop, PlayerId aPlayer, std::span<const uint32_t> aCaptured);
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
    void RefreshSharedImages(const ScreenImages& aImages);
    HostOutput m_output;
    PlayerId m_host;
    const ScenePort* m_port;
    ActionId m_presented{};
    std::map<ActionId, Pending> m_questions;
    // Local restrictions have separate holders, including when the same script later takes movement.
    std::map<uint64_t, ScreenChange> m_restrictions;
    std::vector<ScreenReply> m_replies;
    // Only active holds. A private hold can never be inherited by a joiner.
    std::map<std::pair<PlayerId, uint64_t>, ScreenLayers> m_holders;
};
} // namespace Coop
