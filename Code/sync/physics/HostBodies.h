#pragma once
#include <core/CellPort.h>
#include <core/Session.h>
#include <functional>
#include <physics/BodyPort.h>
#include <physics/rules/Stream.h>
#include <set>

namespace Coop
{
struct BodyPoint;
struct BodyHand
{
    ActorLife life;
    bool eligible{};
    bool occupied{};
};

// These reads occur at the message being ordered. A grab, sale or death earlier
// in the same inbox must already be visible.
struct BodyWorld
{
    std::function<BodyHand(PlayerId)> hand;
    std::function<const LooseItem*(SubjectId)> item;
    std::function<const ActorRole*(SubjectId)> actor;
    std::function<PlayerId(ActorLife, PlayerId)> fallWriter;
    std::function<void(const BodyTrack&, bool)> follow;
    std::function<std::optional<Location>(PlayerId)> viewer;
};

// Per joined guest, loose notifications only. Bytes include the world and opcode, before transport framing.
struct BodyTraffic
{
    struct Volume
    {
        uint64_t samples{}, bytes{};
        void Add(size_t aBytes)
        {
            ++samples;
            bytes += aBytes;
        }
    };
    Volume sampled;  // Accepted from another writer, before coalescing and relevance.
    Volume budgeted; // Distinct points offered to this viewer's budget.
    Volume withheld; // First deferral. The same point can still be sent later.
    Volume sent;
    // Each sent part has one position vector. An escape writes its three floats exactly.
    uint64_t sentParts{}, positionEscapes{};
};

class HostBodies
{
  public:
    HostBodies(Session& aSession, BodyPort* apPort, const CellPort* apCells, BodyWorld aWorld)
        : m_out(aSession), m_host(aSession.Local()), m_pPort(apPort), m_cells(apCells),
          m_world(std::move(aWorld))
    {
    }
    void Edit(PlayerId aSender, const BodyEdit& aEdit, uint64_t aNow);
    void Sample(PlayerId aSender, const BodyPoint& aSample, uint64_t aNow);
    void Answer(PlayerId aSender, BodyId aId, uint64_t aNow);
    [[nodiscard]] std::map<PlayerId, BodyTraffic> Traffic() const;
    [[nodiscard]] bool Dragging(PlayerId aPlayer) const;
    // Once bones own a life, an older root-only packet cannot move it.
    [[nodiscard]] bool Tracking(ActorLife aActor) const;
    [[nodiscard]] ActionId LastRest(BodyId aId) const;
    [[nodiscard]] bool DropRest(const BodyTrack& aTrack, const BodyRead* apSeen);
    void Tick(uint64_t aNow);
    void Landed(const ActorRole& aActor);
    void Retire(ActorLife aActor);
    void Leave(PlayerId aPlayer);
    void WriteSnapshot(PlayerId aPlayer, ActionId aSave = {});
    [[nodiscard]] std::vector<BodySample> PendingRests() const;
    void Settings(std::span<const ModelSetting> aSettings, uint64_t aNow);
    void AnswerLate(uint64_t aNow);
    [[nodiscard]] std::vector<BodySample> Snapshot() const;

  private:
    [[nodiscard]] bool Available(BodyId aId) const;
    [[nodiscard]] bool Moving(PlayerId aSender, const BodyEdit& aEdit) const;
    bool Tell(BodyId aId, uint64_t aNow);
    void Install(BodyTrack aTrack, uint64_t aNow);
    void Close(BodySample aSample);
    void Relay(const BodyTrack& aTrack, const BodyPoint& aNext, uint64_t aNow);
    void Flush(uint64_t aNow);
    [[nodiscard]] uint32_t Space(SubjectId aCell) const;
    HostOutput m_out;
    PlayerId m_host;
    BodyPort* m_pPort;
    const CellPort* m_cells;
    BodyWorld m_world;
    std::set<BodyId> m_returning;
    std::map<BodyId, BodyTrack> m_tracks;
    struct Flight
    {
        uint64_t heard{};
        uint32_t space{};
        uint32_t positionEscapes{};
        BodyPacket latest;
    };
    std::map<BodyId, Flight> m_flights;
    uint64_t m_sweep{};
    ActionId m_lastRest{};
    ActionId m_trimmed{};
    struct Viewer
    {
        ActionId joinedAt{};
        SubjectId cell{};
        uint32_t space{};
        BodyBudget budget;
        BodyTraffic traffic;
        std::map<BodyId, BodyReceipt> receipts;
    };
    std::map<PlayerId, Viewer> m_joined;
    std::map<BodyId, ActionId> m_placed;
    std::set<BodyId> m_owed; // asked about before this game could read them
    std::map<SubjectId, ModelSetting> m_settings;
};
} // namespace Coop
