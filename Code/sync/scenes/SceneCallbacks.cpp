#include <algorithm>
#include <scenes/SceneCallbacks.h>
#include <scenes/rules/Screen.h>
#include <utility>

namespace Coop
{
void SceneCallbacks::Post(SceneSource aSource, ScreenEffect aEffect)
{
    if (aSource.cause.world != m_world || !ValidScreenEffect(aEffect))
        return;
    const std::lock_guard lock(m_lock);
    if (!m_closed)
        m_calls.push_back({aSource, std::move(aEffect)});
}

bool SceneCallbacks::Ask(SceneSource aSource, WaitingStack aStack, ScriptBox aBox)
{
    if (aSource.cause.world != m_world || !ValidBox(aBox))
        return false;
    const std::lock_guard lock(m_lock);
    if (m_closed)
        return false;
    m_calls.push_back({aSource, {}, std::move(aBox), aStack});
    return true;
}

bool SceneCallbacks::Waiting() const
{
    const std::lock_guard lock(m_lock);
    return std::ranges::any_of(m_calls, [](const auto& call) { return call.stack.number != 0; });
}

std::vector<ScreenCall> SceneCallbacks::Drain(bool aClosing)
{
    const std::lock_guard lock(m_lock);
    m_closed |= aClosing;
    return std::exchange(m_calls, {});
}
} // namespace Coop
