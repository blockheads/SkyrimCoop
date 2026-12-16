#pragma once
#include <atomic>
#include <cstdint>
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

    // A plain lookup may borrow up to the next query of this view type on this thread.
    [[nodiscard]] const View* Published() const
    {
        return Cached().get();
    }

    // Take a reference when the operation can enter the engine and trigger another lookup.
    [[nodiscard]] Snapshot Pin() const
    {
        return Cached();
    }

    void Publish(Snapshot aView)
    {
        auto current = Read();
        if (current && m_view.compare_exchange_strong(current, std::move(aView)))
            m_publication.store(s_next.fetch_add(1, std::memory_order_relaxed), std::memory_order_release);
    }

    void Detach()
    {
        m_view.store(nullptr);
        m_publication.store(0, std::memory_order_release);
    }

    // Only the frame thread, after dropping the previous world's registrations.
    void Reset()
    {
        m_view.store(std::make_shared<const View>());
        m_publication.store(0, std::memory_order_release);
    }

  private:
    [[nodiscard]] const Snapshot& Cached() const
    {
        const auto stamp = m_publication.load(std::memory_order_acquire);
        if (!stamp)
        {
            static const Snapshot empty;
            return empty;
        }
        struct Cache
        {
            uint64_t stamp{};
            Snapshot view;
        };
        thread_local Cache last;
        if (stamp != last.stamp)
            last = {stamp, Read()};
        return last.view;
    }

    // A stamp must identify one publication even when two sources share a type or reuse an address.
    inline static std::atomic<uint64_t> s_next{1};
    std::atomic<uint64_t> m_publication;
    std::atomic<Snapshot> m_view{std::make_shared<const View>()};
};
} // namespace Coop
