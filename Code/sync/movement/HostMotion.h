#pragma once
#include <Values/BodyMotion.h>
#include <Values/PairedAction.h>
#include <copy/CopyTypes.h>
#include <core/CellPort.h>
#include <core/Session.h>
#include <map>
#include <movement/MovementTypes.h>
#include <optional>

namespace Coop
{
class HostMotion
{
  public:
    HostMotion(Session& aSession, const CellPort* apCells)
        : m_out(aSession), m_host(aSession.Local()), m_cells(apCells)
    {
    }
    void OnEdit(PlayerId aSender, const ActorRole* apActor, const MotionEdit& aEdit);
    bool OnSample(PlayerId aSender, const ActorRole* apActor, const ActorSample& aSample);
    void Retire(ActorLife aBody);
    void DriverGone(ActorLife aBody);
    void Fall(const Fatality& aDeath);
    void Fall(ActorLife aBody, PlayerId aOwner);
    [[nodiscard]] PlayerId FallWriter(ActorLife aBody, PlayerId aOwner) const;
    void FollowBody(const BodyTrack& aTrack, bool aChange);
    void WriterLeft(PlayerId aPlayer);
    void StartDriving(const ActorRole* apHorse, const ActorRole* apDriver);
    void StopDriving(ActorLife aDriver, const std::optional<ActorSample>& aLast);
    void Restore(const ActorRole& aOwner, const MotionState& aSaved);
    [[nodiscard]] std::optional<Location> Position(ActorLife aBody) const;
    [[nodiscard]] std::vector<MotionState> Snapshot() const;
    void WriteSnapshot(PlayerId aPlayer);

  private:
    void Install(MotionState aState);
    [[nodiscard]] bool Indoors(const ActorSample& aNext) const;
    HostOutput m_out;
    PlayerId m_host;
    const CellPort* m_cells;
    std::map<SubjectId, MotionState> m_tracks;
    std::map<SubjectId, ActorLife> m_bodies;
};
} // namespace Coop
