#pragma once
#include <Values/Identity.h>
#include <core/rules/Playback.h>
#include <map>
#include <vector>

namespace Coop
{
// A live sample establishes one clock per writer. Old snapshots stay per actor until then.
class PlaybackClock
{
  public:
    [[nodiscard]] LocalTick Observe(SubjectId aActor, PlayerId aWriter, WriterTick aStamp, uint64_t aNow, bool aSample);
    void Graph(SubjectId aActor, PlayerId aWriter, WriterTick aStamp);
    [[nodiscard]] PlaybackFrame Frame(SubjectId aActor, PlayerId aWriter, WriterTick aFallback = {}) const;
    void Retire(SubjectId aActor);
    void Advance(uint64_t aNow);
    [[nodiscard]] uint64_t Tick() const
    {
        return m_time.tick;
    }

  private:
    std::map<SubjectId, std::map<PlayerId, WriterClock>> m_origins;
    std::map<PlayerId, ClockOrigin> m_writers;
    std::vector<Arrival> m_arrivals;
    PlaybackTime m_time;
};
} // namespace Coop
