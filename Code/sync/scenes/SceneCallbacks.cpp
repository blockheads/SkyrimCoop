#include <algorithm>
#include <scenes/SceneCallbacks.h>
#include <scenes/rules/Screen.h>
#include <utility>

namespace Coop
{
bool SceneCallbacks::Post(SceneSource aSource, ScreenEffect aEffect)
{
    if (aSource.cause.world != m_world || !ValidScreenEffect(aEffect))
        return false;
    const std::lock_guard lock(m_lock);
    if (m_closed)
        return false;
    m_calls.push_back({aSource, std::move(aEffect)});
    return true;
}

bool SceneCallbacks::Ask(SceneSource aSource, WaitingStack aStack, ScriptBox aBox)
{
    if (m_host == PlayerId{} || aSource.cause.world != m_world || !ValidBox(aBox))
        return false;
    const std::lock_guard lock(m_lock);
    if (m_closed)
        return false;
    if (aStack.number)
        m_waiting.emplace_back(aStack, BoxChooser(aSource.cause, m_host));
    m_calls.push_back({aSource, {}, std::move(aBox), aStack});
    return true;
}

std::optional<PlayerId> SceneCallbacks::WaitingFor() const
{
    const std::lock_guard lock(m_lock);
    if (m_waiting.empty())
        return {};
    return m_waiting.front().second;
}

void SceneCallbacks::Resumed(WaitingStack aStack)
{
    const std::lock_guard lock(m_lock);
    // Returning from the VM may have posted the next question on this very stack.
    const auto it = std::ranges::find_if(m_waiting, [&](const auto& row) { return row.first == aStack; });
    if (it != m_waiting.end())
        m_waiting.erase(it);
}

std::vector<ScreenCall> SceneCallbacks::Drain(bool aClosing)
{
    const std::lock_guard lock(m_lock);
    if (aClosing)
    {
        m_closed = true;
        m_waiting.clear();
    }
    return std::exchange(m_calls, {});
}
} // namespace Coop
