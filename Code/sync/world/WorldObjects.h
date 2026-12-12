#pragma once
#include <copy/CopyTypes.h>
#include <core/GameLoop.h>
#include <core/Session.h>
#include <deque>
#include <world/WorldInput.h>
#include <world/WorldPort.h>

namespace Coop
{
class HostObjects;

class WorldObjects
{
  public:
    WorldObjects(Session& aSession, PlayerId aHost, WorldPort* apPort)
        : m_session(aSession), m_port(apPort), m_input(std::make_shared<WorldInput>(aSession.Local() == aHost))
    {
    }
    [[nodiscard]] std::shared_ptr<WorldInput> Inputs() const
    {
        return m_input;
    }
    void Appeared(uint32_t aForm);
    [[nodiscard]] ObjectId Shared(uint32_t aForm) const;
    [[nodiscard]] std::optional<ObjectAddress> ReplicaOf(ObjectId aId) const;
    void Update(GameLoop aLoop, HostObjects* apHost, ActorLife aLocal);
    void Rest(GameLoop, ActorLife aPlayer, ActionId aCompleted, uint64_t aNow);
    void OnNotice(GameLoop, const NotifyMessage& aNotice, uint64_t aNow);
    void BetweenFrames(GameLoop, const CopyView& aView, uint64_t aNow);
    void Shutdown(GameLoop, const CopyView& aView, bool aReplaced);

  private:
    struct PlayClip
    {
        ObjectClip clip;
        uint64_t since{};
    };
    struct Replica
    {
        ObjectReport latest;
        std::optional<ObjectAddress> address;
        uint32_t waiting{};
        bool animated{};
        std::deque<std::variant<ObjectReport, PlayClip>> ordered;
    };
    [[nodiscard]] std::optional<ObjectFacts> Here(ObjectId aId) const;
    void VerifyRest(uint64_t aNow);
    void Wake(uint32_t aForm, ActorLife aPlayer);
    void Pick(const HarvestGrant& aGrant, ActorLife aPlayer);
    void Variables();
    void Visuals(const CopyView& aView, uint64_t aNow);
    [[nodiscard]] VisualAddress Address(VisualTarget aTarget, ActorLife aLocal) const;
    void Apply(Replica& aRecord, uint32_t aFields, bool aSnap);
    void Present(ObjectId aId, uint64_t aNow);
    void Markers(ActorLife aPlayer, uint64_t aNow);
    std::optional<uint64_t> m_sent;
    std::optional<MarkerAnswer> m_answer;
    Session& m_session;
    WorldPort* m_port;
    std::shared_ptr<WorldInput> m_input;
    std::vector<Showing> m_visuals, m_kept;
    std::map<uint32_t, float> m_globals;
    std::set<uint32_t> m_personal, m_written;
    std::map<ObjectId, ActionId> m_used;
    std::map<ObjectId, Replica> m_records;
    std::set<ObjectId> m_predicted;
    std::map<uint32_t, ObjectId> m_created;
    std::set<uint32_t> m_madeHere;
    std::set<ObjectId> m_work;
    std::set<uint32_t> m_appeared;
    std::set<uint32_t> m_lids;
    std::vector<HarvestGrant> m_grants;
    std::vector<TrapBlow> m_hits;
    bool m_initial{true};
    ActionId m_completed{};
    uint64_t m_until{};
    std::map<ObjectId, uint32_t> m_attached;
    std::map<ObjectId, RestRecord> m_verify;
};
} // namespace Coop
