#include <algorithm>
#include <core/Lookup.h>
#include <core/PlaybackClock.h>

namespace Coop
{
LocalTick PlaybackClock::Observe(SubjectId aActor, PlayerId aWriter, WriterTick aStamp, uint64_t aNow, bool aSample)
{
    const bool live = aSample && !PlaybackGap(m_time.now, aNow);
    LocalTick stamp{};
    if (live && aStamp.value)
    {
        auto& writer = m_writers[aWriter];
        if (!writer.writer.value)
            if (const auto* writers = Find(m_origins, aActor))
                if (const auto* clock = Find(*writers, aWriter))
                    writer = clock->movement;
        writer = ObserveStamp(writer, {aNow}, aStamp);
        stamp = writer.Local(aStamp);
    }
    else if (const auto* writer = Find(m_writers, aWriter); writer && writer->writer.value)
        stamp = writer->Local(aStamp);
    else
        stamp = m_origins[aActor][aWriter].Observe({aNow}, aStamp, false);
    // A frame draining a local stall measures time in our queue. Otherwise keep the worst age per frame.
    if (live && aStamp.value && stamp.value < aNow)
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
    if (const auto* writer = Find(m_writers, aWriter); writer && writer->writer.value)
        return;
    m_origins[aActor][aWriter].Graph({m_time.tick}, aStamp);
}

PlaybackFrame PlaybackClock::Frame(SubjectId aActor, PlayerId aWriter, WriterTick aFallback) const
{
    if (const auto* writer = Find(m_writers, aWriter); writer && writer->writer.value)
        return {{m_time.tick}, *writer};
    const auto* writers = Find(m_origins, aActor);
    const auto* clock = writers ? Find(*writers, aWriter) : nullptr;
    if (const auto origin = clock ? clock->Presentation() : ClockOrigin{}; origin.writer.value)
        return {{m_time.tick}, origin};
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
