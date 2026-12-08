#pragma once

#include <chrono>
#include <deque>
#include <map>
#include <utility>

// The host's scripts' animations on a guest's objects, in order (PlayAnimationAndWait 56206): each kept until its graph
// takes it (acSend's answer), no longer than kWait. Its live changes too, each until its object is here.
template <class TObject, class TAnimation> class ObjectAnimations
{
  public:
    using TimePoint = std::chrono::steady_clock::time_point;
    static constexpr std::chrono::seconds kWait{3};

    template <class TSend> void Play(const TObject& acObject, TAnimation aEvent, TimePoint aNow, const TSend& acSend)
    {
        auto& waiting = m_waiting[acObject];
        waiting.emplace_back(std::move(aEvent), aNow);
        Drain(waiting, aNow, acSend);
        if (waiting.empty())
            m_waiting.erase(acObject);
    }

    template <class TSend> void Update(TimePoint aNow, const TSend& acSend)
    {
        for (auto& [cObject, waiting] : m_waiting)
            Drain(waiting, aNow, acSend);
        std::erase_if(m_waiting, [](const auto& acEntry) { return acEntry.second.empty(); });
    }

    void Clear() noexcept { m_waiting.clear(); }
    [[nodiscard]] bool Empty() const noexcept { return m_waiting.empty(); }
    // Something of this object's waits: a later change of it goes behind (Play), in the host's order.
    [[nodiscard]] bool Waiting(const TObject& acObject) const noexcept { return m_waiting.contains(acObject); }

  private:
    using Queue = std::deque<std::pair<TAnimation, TimePoint>>;

    template <class TSend> static void Drain(Queue& aWaiting, TimePoint aNow, TSend& aSend)
    {
        while (!aWaiting.empty() && (aSend(aWaiting.front().first) || aNow - aWaiting.front().second >= kWait))
            aWaiting.pop_front();
    }

    std::map<TObject, Queue> m_waiting;
};
