#pragma once
#include <core/Session.h>
#include <physics/BodyPort.h>

namespace Coop
{
class HostActors;
class HostInventory;
class HostMotion;

class HostBodies
{
  public:
    HostBodies(Session& aSession, BodyPort* apPort, const HostActors& aActors, const HostInventory& aItems,
               HostMotion& aMotion)
        : m_out(aSession), m_host(aSession.Local()), m_pPort(apPort), m_actors(aActors), m_items(aItems),
          m_motion(aMotion)
    {
    }
    [[nodiscard]] bool OnRequest(PlayerId aSender, const RequestMessage& aRequest, uint64_t aNow);
    [[nodiscard]] bool Dragging(PlayerId aPlayer) const;
    [[nodiscard]] bool Tracking(ActorLife aActor) const;
    void Tick(uint64_t aNow);
    void Retire(ActorLife aActor);
    void Leave(PlayerId aPlayer);
    void WriteSnapshot(PlayerId aPlayer);
    void Settings(std::span<const BodySetting> aSettings);
    [[nodiscard]] std::vector<BodySetting> Settings() const;
    [[nodiscard]] std::vector<BodySample> Snapshot() const;
    void Restore(std::span<const BodySample> aSamples, std::span<const BodySetting> aSettings);
    [[nodiscard]] uint64_t Revision() const
    {
        return m_revision;
    }

  private:
    [[nodiscard]] bool Available(BodyId aId) const;
    [[nodiscard]] bool Moving(PlayerId aSender, const BodyEdit& aEdit) const;
    void Edit(PlayerId aSender, const BodyEdit& aEdit, uint64_t aNow);
    void Answer(PlayerId aSender, BodyId aId, uint64_t aNow);
    void Install(BodyTrack aTrack, uint64_t aNow);
    void Close(BodySample aSample);
    HostOutput m_out;
    uint64_t m_revision{};
    PlayerId m_host;
    BodyPort* m_pPort;
    const HostActors& m_actors;
    const HostInventory& m_items;
    HostMotion& m_motion;
    std::map<BodyId, BodyTrack> m_tracks;
    std::map<BodyId, uint64_t> m_heard;
    std::map<SubjectId, ActionId> m_placed;
    std::map<SubjectId, BodySetting> m_settings;
};
} // namespace Coop
