#include <algorithm>
#include <core/Lookup.h>
#include <core/PlaybackClock.h>

namespace Coop
{
LocalTick PlaybackClock::Observe(SubjectId aActor, PlayerId aWriter, WriterTick aStamp, uint64_t aNow, bool aSample)
{
    auto& origin = m_origins[aActor][aWriter];
    origin = ObserveStamp(origin, {aNow}, aStamp);
    const auto stamp = origin.Local(aStamp);
    // The delay depends only on the worst late stamp in each frame. A crowd shares that slot.
    if (aSample && stamp.value < aNow)
    {
        if (m_arrivals.empty() || m_arrivals.back().now != aNow)
            m_arrivals.push_back({aNow, stamp.value});
        else
            m_arrivals.back().stamp = std::min(m_arrivals.back().stamp, stamp.value);
    }
    return stamp;
}

void PlaybackClock::Graph(SubjectId aActor, PlayerId aWriter, WriterTick aStamp)
{
    // A graph-only snapshot describes the pose to show on the current playback frame.
    auto& origin = m_origins[aActor][aWriter];
    origin = ObserveStamp(origin, {m_time.tick}, aStamp);
}

PlaybackFrame PlaybackClock::Frame(SubjectId aActor, PlayerId aWriter, WriterTick aFallback) const
{
    const auto* writers = Find(m_origins, aActor);
    const auto* origin = writers ? Find(*writers, aWriter) : nullptr;
    if (origin && origin->writer.value)
        return {{m_time.tick}, *origin};
    return {{m_time.tick}, {{m_time.tick}, aFallback}};
}

void PlaybackClock::Retire(SubjectId aActor)
{
    m_origins.erase(aActor);
}

void PlaybackClock::Advance(uint64_t aNow)
{
    std::erase_if(m_arrivals,
                  [aNow](const Arrival& aArrival) { return aNow > aArrival.now && aNow - aArrival.now > 3000; });
    m_time = AdvanceClock(m_time, aNow, m_arrivals);
}
} // namespace Coop
