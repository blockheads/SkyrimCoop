#pragma once
#include <Values/BodyMotion.h>
#include <Values/PairedAction.h>
#include <copy/CopyTypes.h>
#include <core/Session.h>
#include <map>
#include <optional>

namespace Coop
{
class HostMotion
{
  public:
    explicit HostMotion(Session& aSession) : m_out(aSession), m_host(aSession.Local())
    {
    }
    void OnEdit(PlayerId aSender, const ActorRole* apActor, const MotionEdit& aEdit);
    void OnSample(PlayerId aSender, const ActorRole* apActor, const ActorSample& aSample);
    void OnHandoff(PlayerId aSender, const ActorRole* apActor, const ActorRole* apDriver, const Handoff& aChange);
    void Retire(ActorLife aBody);
    void DriverGone(ActorLife aBody);
    void Fall(const Fatality& aDeath);
    void Fall(ActorLife aBody, PlayerId aOwner);
    [[nodiscard]] PlayerId FallWriter(ActorLife aBody, PlayerId aOwner) const;
    void FollowBody(const BodyTrack& aTrack, bool aChange);
    void Drag(PlayerId aSender, const ActorRole* apDragger, const BodyDrag& aRequest);
    void WriterLeft(PlayerId aPlayer);
    void StartDriving(const ActorRole* apHorse, const ActorRole* apDriver);
    void StopDriving(ActorLife aDriver, const std::optional<ActorSample>& aLast);
    void Restore(const ActorRole& aOwner, const MotionState& aSaved);
    [[nodiscard]] std::optional<Location> Position(ActorLife aBody) const;
    [[nodiscard]] std::vector<MotionState> Snapshot() const;
    void WriteSnapshot(PlayerId aPlayer);

  private:
    void Install(MotionState aState);
    HostOutput m_out;
    PlayerId m_host;
    std::map<SubjectId, MotionState> m_tracks;
    std::map<SubjectId, ActorLife> m_bodies;
};
} // namespace Coop
