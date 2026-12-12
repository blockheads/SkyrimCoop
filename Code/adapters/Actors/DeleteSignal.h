#pragma once
#include <atomic>

namespace Coop::Native
{
// The frame thread announces one submission. Its worker can finish before Delete returns.
class DeleteSignal
{
  public:
    void Submitted(const void* apJob)
    {
        m_job = apJob;
    }
    void Returned(bool aAccepted, bool aPersistent)
    {
        // 56154 returns success without enqueuing for a persistent actor. A missing
        // hook on an ordinary actor proves nothing. Wait for its handle to expire.
        if (!aAccepted || (aPersistent && !Seen()))
            m_finished = true;
    }
    void Ran(const void* apJob)
    {
        if (apJob && m_job.load() == apJob)
            m_finished = true;
    }
    [[nodiscard]] bool Seen() const
    {
        return m_job.load() != nullptr;
    }
    [[nodiscard]] bool Finished() const
    {
        return m_finished.load();
    }

  private:
    std::atomic<const void*> m_job{};
    std::atomic_bool m_finished{};
};
} // namespace Coop::Native
