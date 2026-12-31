#pragma once
#include <copy/CopyTypes.h>
#include <core/Session.h>
#include <set>

namespace Coop
{
struct PlayerChange
{
    std::optional<ActorLife> retired;
    std::optional<ActorLife> stopped;
};

class HostActors
{
  public:
    explicit HostActors(Session& aSession) : m_host(aSession.Local()), m_out(aSession)
    {
    }
    [[nodiscard]] const ActorRole* Role(SubjectId aId) const;
    [[nodiscard]] bool Retired(ActorLife aBody) const;
    [[nodiscard]] bool CanJoin(ActorLife aBody) const;
    void Join(PlayerId aPlayer, ActorLife aBody, bool aAlive, bool aHasImage = false);
    [[nodiscard]] std::optional<PlayerChange> SetPlayer(PlayerId aPlayer, ActorLife aBody, bool aAlive);
    [[nodiscard]] std::optional<ActorLife> Leave(PlayerId aPlayer);
    void Refresh(PlayerId aSender, ActorLife aBody);
    void Report(PlayerId aSender, const ActorReport& aReport);
    void ReportValues(PlayerId aSender, const AttributeChanges& aChange);
    void ReportFactions(PlayerId aSender, const ActorFactions& aRanks);
    [[nodiscard]] bool Retire(PlayerId aSender, const ActorRetirement& aGone);
    [[nodiscard]] const ActorRecord* Record(SubjectId aId) const;
    void Died(ActorLife aBody);
    [[nodiscard]] std::vector<ActorRecord> Snapshot() const;
    void WriteSnapshot(PlayerId aRecipient);

  private:
    void Retire(ActorLife aBody, const NpcDeparture& aDeparture = {});
    PlayerId m_host;
    HostOutput m_out;
    std::map<SubjectId, ActorRole> m_roles;
    std::map<PlayerId, ActorLife> m_players;
    std::map<SubjectId, ActorRecord> m_actors;
    std::map<SubjectId, Attributes> m_values;
    std::map<SubjectId, ActorFactions> m_factions;
    std::set<std::pair<SubjectId, LifeId>> m_retired;
};
} // namespace Coop
