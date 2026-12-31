#pragma once
#include <core/GameLoop.h>
#include <core/Session.h>
#include <cstddef>
#include <deque>
#include <functional>
#include <utility>
#include <inventory/InventoryTypes.h>
#include <party/ActivityTypes.h>
#include <span>
#include <world/PlacementWatch.h>
#include <world/WorldPort.h>

namespace Coop
{
class HostObjects
{
  public:
    using Simulated = std::function<bool(SubjectId)>;
    explicit HostObjects(Session& aSession, Simulated aSimulated = {})
        : m_here(aSession.Local()), m_out(aSession), m_simulated(std::move(aSimulated))
    {
    }
    void Join(GameLoop, PlayerId aPlayer, ActorLife aBody, ActionId aSave = {});
    void Saved(GameLoop, ActionId aOldest);
    [[nodiscard]] std::vector<std::pair<ObjectId, ObjectAddress>> Rest(GameLoop, WorldPort& aPort, ActionId aCompleted);
    void Retire(GameLoop, ActorLife aBody);
    void Request(GameLoop, PlayerId aPlayer, const ActorFacts& aActor, const ObjectUse& aUse);
    // A guest pressed an item its script guards. The script runs here with the guest's copy as the activator.
    void PressItem(GameLoop, PlayerId aPlayer, const ActorFacts& aActor, uint32_t aForm, uint32_t aBase);
    void MoveNpc(GameLoop, PlayerId aSender, const ActorFacts& aPlayer, const ActorFacts& aActor, const NpcMove& aMove);
    void Command(GameLoop, PlayerId aSender, const ActorFacts& aPlayer, WorldCommand aCommand);
    [[nodiscard]] std::vector<GroundStack> Commands(GameLoop, WorldPort& aPort);
    void Contact(GameLoop, PlayerId aPlayer, const ActorFacts& aActor, const TrapTouch& aTouch);
    void BeastPoints(GameLoop, PlayerId aSender, const ActorFacts& aActor, BeastPointChange aChange);
    void Observe(GameLoop, ObjectEvent aEvent);
    void DiscardPlaced(GameLoop, ObjectAddress aAddress);
    void DisablePlaced(GameLoop, WorldPort& aPort, ObjectId aId);
    void Appeared(GameLoop, uint32_t aForm);
    void BetweenFrames(GameLoop, WorldPort& aPort, ActorLife aLocal, std::span<const ActorSource> aSources);
    [[nodiscard]] bool Settled() const
    {
        return m_picks.empty() && m_orders.empty() && m_beastPoints.empty() && m_commands.empty() && m_moves.empty();
    }
    [[nodiscard]] ObjectCounts Counts() const
    {
        return {m_records.size(), m_picks.size(), m_ignoredMoves, m_cellLoads, m_sleepingCellReads};
    }
    [[nodiscard]] ObjectId Id(uint32_t aForm) const;
    [[nodiscard]] ObjectAddress CreatedAddress(ObjectId aId) const;
    [[nodiscard]] std::optional<ObjectAddress> CreatedChest(ObjectId aId) const;

  private:
    struct Picking
    {
        HarvestGrant grant;
        PlayerId player{};
    };
    struct MissingForm
    {
        ObjectUse request;
        uint64_t due{};
        unsigned retries{};
        bool cellProbe{}; // Keep the wake reason until the read gets its turn in the frame budget.

        [[nodiscard]] bool Matches(const ObjectUse& aUse) const
        {
            return request.id == aUse.id && request.player == aUse.player && request.seen == aUse.seen;
        }
    };
    struct Record
    {
        ObjectReport latest;
        ObjectAddress address;
        bool animated{};
        bool poseLid{};
        ActionId recorded{}; // Zero for state the file alone cannot restore.
        ObjectKind kind{};
    };
    [[nodiscard]] bool Move(WorldPort& aPort, const NpcMove& aMove, ActorLife aLocal,
                            std::span<const ActorSource> aSources);
    [[nodiscard]] bool Current(const ObjectOrder& aOrder) const;
    void Use(WorldPort& aPort, const ObjectOrder& aOrder);
    void Lookup(WorldPort& aPort, const ObjectOrder& aOrder);
    void RetryRefreshes(WorldPort& aPort);
    void Refresh(WorldPort& aPort, const ObjectOrder& aOrder, const ObjectFacts& aHere);
    void Picked(WorldPort& aPort, const ObjectOrder& aOrder, const Picking& aPick);
    void Variables(WorldPort& aPort);
    void Visuals(WorldPort& aPort, ActorLife aLocal, std::span<const ActorSource> aSources);
    void ReadAppeared(WorldPort& aPort);
    void Flush(WorldPort& aPort);
    [[nodiscard]] uint32_t ReferenceFields(ObjectId aId, uint32_t aFields) const;
    void Capture(WorldPort& aPort, ObjectDirty aChange, ActionId aUsed = {});
    void Snapshot(WorldPort& aPort, const Record& aRecord, PlayerId aPlayer);
    void Create(WorldPort& aPort, ObjectAddress aObject, ObjectOrigin aOrigin = ObjectOrigin::Placed);
    void Gone(uint32_t aForm);
    void Clip(WorldPort& aPort, const ObjectClip& aClip);
    [[nodiscard]] std::optional<ObjectFacts> Read(WorldPort& aPort, ObjectId aId) const;

    PlayerId m_here;
    ActionId m_completed{};
    HostOutput m_out;
    Simulated m_simulated;
    bool m_initial{true};
    std::map<std::pair<uint32_t, uint32_t>, VisualCue> m_playing;
    std::vector<VisualCue> m_visuals;
    std::map<uint32_t, float> m_globals;
    std::vector<BeastPointChange> m_beastPoints;
    std::set<uint32_t> m_personal, m_written;
    std::map<uint32_t, Record> m_records;
    PlacementWatch m_transient; // Local blast children and published script hazards.
    std::map<uint32_t, Picking> m_picks;
    std::map<uint32_t, ObjectReport> m_cuts;
    std::map<SubjectId, std::pair<ActorLife, PlayerId>> m_players;
    std::map<PlayerId, ActionId> m_joining;
    uint64_t m_ignoredMoves{};
    uint64_t m_cellLoads{}, m_sleepingCellReads{};
    std::vector<NpcMove> m_moves;
    std::vector<WorldCommand> m_commands, m_refused;
    std::vector<ObjectOrder> m_orders;
    // A failed lookup owes a private snapshot, never a native edit or a save barrier.
    // Sleeping reads end on reply, reader retirement or eviction. A new rest also cancels old rest reads.
    static constexpr size_t kMissingPerGuest = 256;
    std::map<PlayerId, std::deque<MissingForm>> m_missing;
    uint64_t m_frame{}, m_nextRetry{UINT64_MAX};
    std::vector<ObjectEvent> m_events;
    std::vector<TrapTouch> m_contacts;
    std::set<uint32_t> m_appeared, m_loadedCells;
};
} // namespace Coop
