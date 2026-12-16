#pragma once
#include <Values/ActorMotion.h>
#include <copy/CopyTypes.h>
#include <core/GameLoop.h>
#include <core/PlaybackClock.h>
#include <core/Session.h>
#include <map>
#include <movement/MovementPort.h>
#include <set>
#include <span>
#include <vector>

namespace Coop
{
class Motion
{
  public:
    Motion(Session& aSession, PlaybackClock& aClock, MovementPort* apPort)
        : m_session(aSession), m_clock(aClock), m_pPort(apPort)
    {
    }
    void Change(const MotionEdit& aEdit);
    void Report(const MovementReport& aReport, std::optional<int32_t> aLight = {});
    [[nodiscard]] std::optional<Location> Displayed(GameLoop, ActorLife aBody) const;
    [[nodiscard]] const MotionState* Current(SubjectId aId) const;
    [[nodiscard]] bool Positioned(const ActorKey& aKey) const;
    [[nodiscard]] uint64_t Playback() const
    {
        return m_clock.Tick();
    }

    [[nodiscard]] std::optional<ActorSample> Capture(GameLoop, std::span<const ActorSource> aSources,
                                                     const CopyView& aActors, uint64_t aNow,
                                                     std::optional<ActorLife> aDriving, bool aPassenger,
                                                     std::optional<int32_t> aLight);
    void OnNotice(GameLoop, const NotifyMessage& aNotice, uint64_t aNow);
    void Advance(GameLoop, uint64_t aNow);
    void Present(GameLoop, const CopyView& aActors, std::span<const ActorSource> aSources,
                 std::span<const ActorLife> aAttached, std::span<const ActorLife> aPaired,
                 std::optional<ActorLife> aDriving);

  private:
    void RecordCopyFalls(const CopyView& aActors, uint64_t aNow);
    void Append(PathTrack& aTrack, const ActorSample& aPoint) const;
    Session& m_session;
    PlaybackClock& m_clock;
    MovementPort* m_pPort;
    std::optional<PassengerSeat> m_seat;
    std::map<SubjectId, PathTrack> m_tracks;
    std::set<SubjectId> m_ragdolls;
    std::map<SubjectId, MovementHistory> m_history;
};
} // namespace Coop
