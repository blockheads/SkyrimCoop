#pragma once
#include <mutex>
#include <utility>
#include <vector>

namespace Coop
{
// Workers post values. Only the serial update consumes the batch.
template <class T> class Posted
{
  public:
    void Post(T aValue)
    {
        std::lock_guard lock(m_mutex);
        m_pending.push_back(std::move(aValue));
    }

    [[nodiscard]] bool Empty() const
    {
        const std::lock_guard lock(m_mutex);
        return m_pending.empty();
    }

    [[nodiscard]] std::vector<T> Drain()
    {
        std::lock_guard lock(m_mutex);
        return std::exchange(m_pending, {});
    }

  private:
    mutable std::mutex m_mutex;
    std::vector<T> m_pending;
};
} // namespace Coop
