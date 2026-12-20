#pragma once
#include <algorithm>
#include <cstdint>
#include <deque>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

namespace TestHarness
{
// One load in the animation file manager after its update (63980). A requester's lock names it.
struct LineLoad
{
    const void* lock{};
    uint32_t priority{};
    bool loading{};
};

struct ClipWait
{
    uint32_t copy{};
    const void* lock{};
    uint64_t asked{}, finished{}, ready{}; // Wall clock ms, 0 while it has not happened.
    std::optional<uint64_t> due;           // What playback had reached once the files were there.
    uint32_t ahead{};                      // Loads already in the line.
    uint32_t served{};                     // Other loads the line read before this one.
    const void* serving{};
    uint32_t updates{};
    uint32_t passedOver{}; // Updates that started nothing, or a load of lower priority.
};

// How long each copy's clip files waited, and whether the line kept moving for them.
class ClipLine
{
  public:
    void Asked(const void* apLock, uint32_t aCopy, uint64_t aNow)
    {
        const std::lock_guard guard(m_lock);
        // A reader's address is used again once it is gone.
        for (auto& wait : m_waits)
            if (wait.lock == apLock)
                wait.lock = nullptr;
        if (m_waits.size() == 2048)
            m_waits.pop_front();
        m_waits.push_back({.copy = aCopy, .lock = apLock, .asked = aNow, .ahead = m_length});
    }
    void Updated(std::span<const LineLoad> aLoads, uint64_t aNow)
    {
        const std::lock_guard guard(m_lock);
        std::map<const void*, uint32_t> priorities;
        const LineLoad* loading{};
        for (const auto& load : aLoads)
        {
            const auto known = m_priorities.find(load.lock);
            // A popped load no longer carries its priority. One never seen waiting went straight through.
            priorities[load.lock] = !load.loading                  ? load.priority
                                    : known != m_priorities.end() ? known->second
                                                                  : UINT32_MAX;
            if (load.loading)
                loading = &load;
        }
        for (auto& wait : m_waits)
        {
            const auto mine = wait.lock ? priorities.find(wait.lock) : priorities.end();
            if (mine == priorities.end())
            {
                if (!wait.finished)
                    wait.finished = aNow;
                continue;
            }
            // Asked is told just before the load joins the line, so an update between the two misses it.
            wait.finished = wait.ready = 0;
            wait.due.reset();
            ++wait.updates;
            const void* serving = loading ? loading->lock : nullptr;
            if (serving && serving != wait.lock && serving != wait.serving)
                ++wait.served;
            wait.serving = serving;
            if (!loading || (loading->lock != wait.lock && priorities.at(loading->lock) < mine->second))
                ++wait.passedOver;
        }
        m_priorities.swap(priorities);
        m_length = static_cast<uint32_t>(aLoads.size());
    }
    // Whether a copy got its files lately and is not known to be ready yet.
    [[nodiscard]] bool AwaitsPlay(uint64_t aNow) const
    {
        const std::lock_guard guard(m_lock);
        return std::ranges::any_of(m_waits, [=](const ClipWait& aWait) {
            return aWait.finished && !aWait.ready && aNow < aWait.finished + 5000;
        });
    }
    // What the copy has played, what is due, and whether one graph job holds the rest (Animation::Played).
    void Played(uint32_t aCopy, uint64_t aTick, uint64_t aDue, bool aLevel, uint64_t aNow)
    {
        const std::lock_guard guard(m_lock);
        for (auto& wait : m_waits)
        {
            if (wait.copy != aCopy || !wait.finished || wait.ready)
                continue;
            if (!wait.due)
                wait.due = aDue;
            if (aLevel && aTick >= *wait.due)
                wait.ready = aNow;
        }
    }
    [[nodiscard]] std::vector<ClipWait> Since(uint64_t aTime) const
    {
        const std::lock_guard guard(m_lock);
        std::vector<ClipWait> waits;
        std::ranges::copy_if(m_waits, std::back_inserter(waits),
                             [=](const ClipWait& aWait) { return aWait.asked >= aTime; });
        return waits;
    }
    void Clear()
    {
        const std::lock_guard guard(m_lock);
        m_waits.clear();
        m_priorities.clear();
        m_length = 0;
    }

  private:
    mutable std::mutex m_lock;
    std::deque<ClipWait> m_waits;
    std::map<const void*, uint32_t> m_priorities;
    uint32_t m_length{};
};
} // namespace TestHarness
