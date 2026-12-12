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

    // For a repeated query with no nested calls. Borrow only until the next Published() on this thread.
    // Zero means the frame owner hasn't published anything since reset. The solo path needs no TLS.
    [[nodiscard]] const View* Published() const
    {
        const auto stamp = m_publication.load(std::memory_order_acquire);
        if (!stamp)
            return nullptr;
        struct Cache
        {
            uint64_t stamp{};
            Snapshot view;
        };
        thread_local Cache last;
        if (stamp != last.stamp)
            last = {stamp, Read()};
        return last.view.get();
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
    // A stamp must identify one publication even when two sources share a type or reuse an address.
    inline static std::atomic<uint64_t> s_next{1};
    std::atomic<uint64_t> m_publication{};
    std::atomic<Snapshot> m_view{std::make_shared<const View>()};
};
} // namespace Coop
