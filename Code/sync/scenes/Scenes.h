#pragma once
#include <deque>
#include <scenes/HostScenes.h>
#include <scenes/Playback.h>
#include <scenes/SceneCallbacks.h>

namespace Coop
{
class Scenes
{
  public:
    Scenes(Session& aSession, ScenePort* apPort)
        : m_session(aSession), m_port(apPort), m_input(std::make_shared<SceneCallbacks>(aSession.World()))
    {
    }
    [[nodiscard]] std::shared_ptr<SceneCallbacks> Input() const
    {
        return m_input;
    }
    [[nodiscard]] std::shared_ptr<ScreenPlayback> Playback() const
    {
        return m_screen;
    }
    void Submit(GameLoop, HostScenes* apHost, std::span<const PlayerId> aPlayers);
    void OnNotice(GameLoop, const NotifyMessage& aNotice);
    void BetweenFrames(GameLoop, HostScenes* apHost, const CopyView& aView, std::span<const ActorSource> aSources);
    void Shutdown(GameLoop, HostScenes* apHost, bool aReplaced);

  private:
    struct Box
    {
        ScreenQuestion question;
        std::optional<ScreenAnswer> result;
        bool opened{}, sent{};
    };
    void ShowBox();
    void Press(Box& aBox, ScreenAnswer aChoice);
    Session& m_session;
    ScenePort* m_port;
    std::shared_ptr<SceneCallbacks> m_input;
    std::shared_ptr<ScreenPlayback> m_screen{std::make_shared<ScreenPlayback>()};
    std::vector<ScreenChange> m_effects;
    std::deque<Box> m_boxes;
    ActionId m_lastEffect{}, m_lastQuestion{};
};
} // namespace Coop
