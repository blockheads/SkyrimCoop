#pragma once
#include <Values/PairedAction.h>
#include <copy/CopyTypes.h>
#include <core/GameLoop.h>
#include <core/Posted.h>
#include <core/Session.h>
#include <deque>
#include <map>
#include <movement/MovementPort.h>
#include <span>
#include <vector>

namespace Coop
{
class Motion
{
  public:
    Motion(Session& aSession, MovementPort* apPort) : m_session(aSession), m_pPort(apPort)
    {
    }
    void Change(const MotionEdit& aEdit);
    void Handover(const Handoff& aChange);
    void Drag(const BodyDrag& aRequest);
    void Sample(WorldId aWorld, const ActorSample& aSample);
    [[nodiscard]] const MotionState* Current(SubjectId aId) const;
    [[nodiscard]] uint64_t Playback() const
    {
        return m_time.tick;
    }

    void Capture(GameLoop, ActorLife aLocal, uint64_t aNow);
    void SendSamples(GameLoop);
    void OnNotice(GameLoop, const NotifyMessage& aNotice, uint64_t aNow);
    void Advance(GameLoop, uint64_t aNow);
    void Present(GameLoop, const CopyView& aActors, std::span<const ActorLife> aAttached,
                 std::span<const ActorLife> aPaired);

  private:
    struct Track
    {
        MotionState state;
        std::deque<ActorSample> points;
        bool jump{};
        Arrival origin;
    };
    Session& m_session;
    Posted<ActorSample> m_samples;
    MovementPort* m_pPort;
    std::map<SubjectId, Track> m_tracks;
    std::optional<MovementReport> m_sent;
    PlaybackTime m_time;
    std::vector<Arrival> m_arrivals;
};
} // namespace Coop
