#pragma once
#include <Values/GraphPlayback.h>
#include <map>
#include <mutex>

namespace Coop
{
// An owner can start an idle before recording begins. Keep the last real load per slot
// until 63355 retires the manager, even if the next manager reuses its address.
class ActorClipSets
{
  public:
    void Record(const void* apManager, const ClipSet& aClip)
    {
        const std::lock_guard guard(m_lock);
        m_held[apManager][aClip.slot] = aClip.event;
    }

    void Forget(const void* apManager)
    {
        const std::lock_guard guard(m_lock);
        m_held.erase(apManager);
    }

    [[nodiscard]] std::vector<ClipSet> Held(const void* apManager) const
    {
        const std::lock_guard guard(m_lock);
        std::vector<ClipSet> result;
        if (const auto it = m_held.find(apManager); it != m_held.end())
            for (const auto& [slot, event] : it->second)
                result.push_back({slot, event});
        return result;
    }

  private:
    mutable std::mutex m_lock;
    std::map<const void*, std::map<uint8_t, std::string>> m_held;
};
} // namespace Coop
