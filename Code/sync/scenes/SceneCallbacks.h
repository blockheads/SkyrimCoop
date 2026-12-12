#pragma once
#include <mutex>
#include <scenes/SceneTypes.h>

namespace Coop
{
// One VM world. Never enter Skyrim with this lock held.
class SceneCallbacks
{
  public:
    SceneCallbacks(WorldId aWorld, PlayerId aHost) : m_world(aWorld), m_host(aHost)
    {
    }
    void Post(SceneSource aSource, ScreenEffect aEffect);
    [[nodiscard]] bool Ask(SceneSource aSource, WaitingStack aStack, ScriptBox aBox);
    // A save may arrive between a VM post and its serial pickup, or while the chooser is reading.
    [[nodiscard]] std::optional<PlayerId> WaitingFor() const;

  private:
    friend class Scenes;
    [[nodiscard]] std::vector<ScreenCall> Drain(bool aClosing);
    void Resumed(WaitingStack aStack);
    WorldId m_world;
    PlayerId m_host;           // Zero on a guest. Its own native questions always keep their original callback.
    mutable std::mutex m_lock; // Leaf, also taken by native calls and save requests.
    std::vector<std::pair<WaitingStack, PlayerId>> m_waiting;
    std::vector<ScreenCall> m_calls;
    bool m_closed{};
};
} // namespace Coop
