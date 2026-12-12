#pragma once
#include <Values/Conversation.h>
#include <deque>
#include <functional>
#include <scenes/HostScenes.h>
#include <scenes/Playback.h>
#include <scenes/SceneCallbacks.h>

namespace Coop
{
class Scenes
{
  public:
    Scenes(Session& aSession, bool aHost, ScenePort* apPort)
        : m_session(aSession), m_port(apPort),
          m_input(std::make_shared<SceneCallbacks>(aSession.World(), aHost && apPort ? aSession.Local() : PlayerId{}))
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
    void BetweenFrames(GameLoop, const CopyView& aView, std::span<const ActorSource> aSources,
                       const std::function<bool(const Destination&)>& aMove);
    void Questions(GameLoop, HostScenes* apHost, const Conversation& aTalk);
    void Shutdown(GameLoop, HostScenes* apHost, bool aReplaced);

  private:
    struct Box
    {
        ScreenQuestion question;
        std::optional<ScreenAnswer> result;
        bool opened{}, sent{};
    };
    void ShowBox(const Conversation& aTalk);
    Session& m_session;
    ScenePort* m_port;
    std::shared_ptr<SceneCallbacks> m_input;
    std::shared_ptr<ScreenPlayback> m_screen{std::make_shared<ScreenPlayback>()};
    std::vector<ScreenChange> m_effects;
    std::deque<ScreenEffect> m_moves;
    unsigned m_attempts{};
    std::deque<Box> m_boxes;
    ActionId m_lastEffect{}, m_lastQuestion{};
    bool m_closed{};
};
} // namespace Coop
