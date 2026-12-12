#pragma once
#include <atomic>
#include <memory>
#include <utility>

namespace Coop
{
// The frame thread publishes immutable snapshots. A load callback on any thread can
// withdraw one. A publication racing that withdrawal must never revive the old world.
template <class View> class WorkerView
{
  public:
    using Snapshot = std::shared_ptr<const View>;

    [[nodiscard]] Snapshot Read() const
    {
        return m_view.load();
    }

    void Publish(Snapshot aView)
    {
        auto current = Read();
        if (current)
            m_view.compare_exchange_strong(current, std::move(aView));
    }

    void Detach()
    {
        m_view.store(nullptr);
    }

    // Only the frame thread, after dropping the previous world's registrations.
    void Reset()
    {
        m_view.store(std::make_shared<const View>());
    }

  private:
    std::atomic<Snapshot> m_view{std::make_shared<const View>()};
};
} // namespace Coop
