#pragma once
#include <core/Session.h>
#include <mounts/MountTypes.h>
#include <party/Activities.h>

namespace Coop
{
class HostMounts
{
  public:
    HostMounts(Session& aSession, Activities& aUses) : m_out(aSession), m_host(aSession.Local()), m_uses(aUses)
    {
    }
    [[nodiscard]] bool Report(PlayerId aSender, const HorseReport& aReport, const ActorFacts& aMount,
                              const ActorFacts& aNpc, bool aNpcRetired);
    void Press(PlayerId aSender, const RidePress& aPress, const ActorFacts& aMount, ActorFacts aRider);
    [[nodiscard]] std::optional<DriveChange> Result(PlayerId aSender, const BoardingResult& aResult,
                                                    const ActorFacts& aRider);
    [[nodiscard]] std::optional<DriveChange> End(PlayerId aSender, const RideEnd& aEnd);
    [[nodiscard]] std::optional<DriveChange> Gone(ActorLife aBody);
    [[nodiscard]] const Horse* FindHorse(SubjectId aId) const;
    [[nodiscard]] ActionId RideFor(ActorLife aRider) const;
    void WriteSnapshot(PlayerId aPlayer);

  private:
    void Publish(const Horse& aHorse);
    void Refuse(PlayerId aPlayer, const RidePress& aPress, RideReason aReason);
    void Cancel(PlayerId aPlayer);
    [[nodiscard]] std::optional<DriveChange> Clear(Horse& aHorse, bool aRemoved = false);
    HostOutput m_out;
    PlayerId m_host;
    Activities& m_uses;
    std::map<SubjectId, Horse> m_horses;
    std::map<PlayerId, uint64_t> m_last;
    std::map<PlayerId, Boarding> m_offers;
};
} // namespace Coop
