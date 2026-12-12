#pragma once
#include <mutex>
#include <scenes/SceneTypes.h>

namespace Coop
{
// One VM world. Never enter Skyrim with this lock held.
class SceneCallbacks
{
  public:
    explicit SceneCallbacks(WorldId aWorld) : m_world(aWorld)
    {
    }
    void Post(SceneSource aSource, ScreenEffect aEffect);
    [[nodiscard]] bool Ask(SceneSource aSource, WaitingStack aStack, ScriptBox aBox);
    [[nodiscard]] bool Waiting() const;

  private:
    friend class Scenes;
    [[nodiscard]] std::vector<ScreenCall> Drain(bool aClosing);
    WorldId m_world;
    mutable std::mutex m_lock;
    std::vector<ScreenCall> m_calls;
    bool m_closed{};
};
} // namespace Coop
