#pragma once
#include <DeferredRelease.h>
#include <DeleteSignal.h>
#include <WorkerView.h>
#include <array>
#include <atomic>
#include <chrono>
#include <copy/CopyPort.h>
#include <cstddef>
#include <map>
#include <memory>
#include <movement/MovementPort.h>
#include <movement/OverlapTypes.h>
#include <mutex>
#include <set>
#include <span>
#include <vector>

struct Actor;
struct BGSScene;
struct ExtraTextDisplayData;
struct NiPoint3;
struct BSAnimationGraphManager;
struct TESPackage;
struct TESNPC;
struct TESPackage;
struct TESObjectCELL;
struct TESObjectREFR;

namespace Coop::Native
{
class Reference;
// A cell alone, as in an attached-cell walk. A body's place goes through PlaceKey.
[[nodiscard]] SubjectId CellKey(const TESObjectCELL& aCell);
// Where a body at that position in that cell is, the same on every game (NamePlace).
[[nodiscard]] SubjectId PlaceKey(const TESObjectCELL& aCell, float aX, float aY);
[[nodiscard]] SubjectId PlaceKey(const TESObjectREFR& aRef);
// The cell it is attached to, by form, or 0. Read the same on a graph job and the main thread.
[[nodiscard]] uint32_t CellOf(const TESObjectREFR& aRef);

// 63355 can destroy a manager and Skyrim can reuse both addresses between frames.
struct GraphLifetime
{
    GraphLifetime(const void* apManager, const void* apGraph) : manager(apManager), address(apGraph)
    {
    }
    const void* manager;
    const void* address;
    std::atomic<bool> retired;
};

struct CopyGraph
{
    ActorKey key;
    const Actor* holder{};
    std::shared_ptr<GraphLifetime> graph;
};

struct RegisteredActor
{
    ActorKey key;
    uint32_t handle{};
    const Actor* identity{};
    const void* model{};
    std::shared_ptr<GraphLifetime> graph;
    [[nodiscard]] bool Matches(Actor* apActor) const;
};

// Only the frame thread resolves handles or mutates this registry. Jobs see a pointer
// for equality only, paired with its form number and a value copy of the movement target.
class ActorCopies final : public CopyPort, public MovementPort
{
  public:
    using ChooseMode = ActorMode (*)(bool, bool, bool);
    using ChooseOverlaps = PlayerOverlaps (*)(const PlayerOverlaps&, const PlayerCapsules&, uint64_t,
                                              std::span<const RiderContact>);
    struct OverlapRules
    {
        ChooseOverlaps choose;
        bool (*passes)(const PlayerOverlaps&, uint32_t, uint32_t);
        bool (*landingChanged)(const PlayerOverlaps*, const PlayerOverlaps*, uint64_t);
    };
    explicit ActorCopies(ChooseMode aChooseMode, OverlapRules aOverlaps = OverlapRules{nullptr, nullptr, nullptr})
        : m_chooseMode(aChooseMode), m_chooseOverlaps(aOverlaps.choose), m_overlapRules(aOverlaps)
    {
    }
    [[nodiscard]] uint16_t Level(const Actor* apActor) const;
    bool CurrentScene(const Actor* apActor, BGSScene*& aScene) const;
    [[nodiscard]] bool KeepName(const ExtraTextDisplayData* apText) const;
    bool CurrentPackage(const Actor* apActor, TESPackage*& aPackage) const;
    [[nodiscard]] ActorMode Mode(const Actor* apActor) const;
    [[nodiscard]] std::optional<ActorKey> GuestCopy(uint32_t aForm, bool aNpcOnly) const;
    [[nodiscard]] std::optional<ActorKey> Key(const Actor* apActor) const;
    [[nodiscard]] bool RefuseModel(TESObjectREFR* apReference);
    // Its owner's fall, told by its graph before the owner's body arrives. Physics takes it in the same pass.
    void KnockDown(Actor& aCopy, ActorLife aBody);
    [[nodiscard]] std::vector<ActorLife> TakeKnocked();
    void FinishedLoading(uint32_t aHandle);
    [[nodiscard]] std::shared_ptr<std::atomic<bool>> ChangeSignal(const Actor* apActor) const;
    [[nodiscard]] static Attribute ReadAttribute(const Actor& aActor, uint32_t aId);
    static void WriteAttribute(Actor& aActor, uint32_t aId, const Attribute& aValue);
    using SharedMask = const AttributeMask& (*)(bool);
    void ValueChanged(const Actor* apActor, uint32_t aValue, SharedMask aShared);
    [[nodiscard]] ValueChanges ChangedValues() override;
    [[nodiscard]] std::optional<Attributes> ReadValues(const ActorSource&, const AttributeMask&,
                                                       bool aSkipDefaults) override;
    [[nodiscard]] bool WriteValues(const PlaybackActor&, const Attributes&, const AttributeMask&) override;

    [[nodiscard]] std::optional<ActorReport> ReadPlayer() const override;
    [[nodiscard]] std::optional<std::vector<NpcObservation>> ReadNpcs() override;
    void BeginGuest() override;
    [[nodiscard]] uint64_t LeveledPicks() const
    {
        return m_leveledPicks;
    }
    [[nodiscard]] std::vector<RegistrationChange> Changes() override;
    void Clear(CopyCleanup aCleanup) override;
    [[nodiscard]] bool Deleting() const override
    {
        return PendingDeletions() != 0;
    }
    [[nodiscard]] std::size_t PendingDeletions() const
    {
        const auto pending = m_deleteJobs.load();
        return pending ? pending->size() : 0;
    }
    // The same tracked native queue serves temporary copies and unclaimed script spawns.
    [[nodiscard]] bool DeleteSpawned(Actor& aActor);
    void QueueDelete(const void* apJob, uint32_t aHandle);
    void FinishDelete(const void* apJob, uint32_t aHandle);
    void CheckDeletions();
    [[nodiscard]] bool PendingRetirements() const
    {
        return m_pending.Pending();
    }
    [[nodiscard]] bool FinishRetirements(uint64_t aNowMs);
    [[nodiscard]] std::optional<NativeActor> Observe(WorldId aWorld, SubjectId aId) const override;
    void Create(WorldId aWorld, ActorLife aBody, CopyKind aKind, const Appearance& aLooks) override;
    [[nodiscard]] bool Reveal(const PlaybackActor& aActor, const FirstFrameWait& aWait) override;
    [[nodiscard]] NpcDeparture Departure(const ActorSource& aSource) const override;
    void Retire(const PlaybackActor& aActor, const NpcDeparture& aDeparture) override;
    void Choose(const PlaybackActor& aActor, const NpcChoice& aChoice) override;
    void SetAppearance(const PlaybackActor& aActor, const Appearance& aLooks,
                       AppearanceUpdate (*aDecide)(bool, bool)) override;
    [[nodiscard]] std::optional<FurnitureReading> ReadFurniture(const PlaybackActor& aActor,
                                                                ObjectAddress aFurniture) const override;
    bool Seat(const PlaybackActor& aActor, FurnitureWork aWork, BipedState aBiped, ObjectAddress aFurniture) override;
    void Paint(const PlaybackActor& aActor, const std::vector<Tints::Entry>& aTints) override;
    void Revive(const PlaybackActor& aActor, bool aRaised) override;
    void Resurrect(Actor* apActor, bool aReset, void (*apReal)(Actor*, bool));
    void FinishReanimate(Actor* apActor, void (*apReal)(Actor*));
    // After Actor::KillImpl (37896), which refuses an essential, dead or deferred victim.
    void RecordDeath(const Actor* apActor);
    [[nodiscard]] std::set<uint32_t> Deaths() override;
    void Dress(const PlaybackActor& aActor, const std::vector<Garment>& aItems) override;
    void Equip(const PlaybackActor& aActor, const Hands& aHands) override;
    void Trim(const PlaybackActor& aActor, std::span<const CopyDrop> aDrops) override;
    void FactionChanged(const Actor* apActor);
    [[nodiscard]] std::set<uint32_t> ChangedFactions() override;
    [[nodiscard]] std::optional<std::vector<FactionRank>> ReadFactions(const ActorSource& aSource) override;
    [[nodiscard]] std::optional<std::vector<FactionRank>> ReadFactions(const PlaybackActor& aActor) override;
    [[nodiscard]] bool SetFactions(const PlaybackActor& aActor, std::span<const FactionRank> aRanks) override;
    void Restore(const PlaybackActor& aActor, const ActorCondition& aState,
                 std::span<const PoolWrite> aWrites, std::optional<bool> aDraw) override;
    [[nodiscard]] PlacementPort::Result PlacePlayer(const Location& aTarget) override;
    [[nodiscard]] std::optional<Location> ReadPlayerPlace() const override;
    [[nodiscard]] float FrameSeconds() const override;
    [[nodiscard]] std::optional<Location> ReadLocation(const ActorSource& aSource) const override;
    [[nodiscard]] std::optional<Controller> ObserveController(WorldId aWorld, ActorLife aBody) const override;
    [[nodiscard]] std::optional<float> GroundUnder(const ActorKey& aKey, const Location& aAt) const override;
    [[nodiscard]] bool PlaceFallen(const FallenActor& aActor, const Location& aPlace) override;
    void Place(const ActorKey& aKey, const Location& aPlace, bool aArrival) override;
    [[nodiscard]] bool Holds(SubjectId aCell) const override;
    [[nodiscard]] bool Borders(SubjectId aFrom, SubjectId aTo) const override;
    [[nodiscard]] bool Indoors(SubjectId aFrom, SubjectId aTo) const override;
    void SetDriveTargets(std::span<const DriveTarget> aTargets) override;

    // In subject order for this world, including registrations waiting for 3D.
    [[nodiscard]] std::vector<RegisteredActor> Registrations(WorldId aWorld) const;
    [[nodiscard]] Reference Resolve(const ActorKey& aKey);
    [[nodiscard]] bool Trained(ActorLife aBody, const Actor& aCopy) const;
    [[nodiscard]] std::optional<uint32_t> SetPerks(ActorLife aBody, Actor& aCopy,
                                                   const std::map<uint32_t, uint8_t>& aRanks);
    void ClearPerks(ActorLife aBody, Actor& aCopy);
    [[nodiscard]] bool SetShouts(ActorLife aBody, Actor& aCopy, std::span<const uint32_t> aShouts);
    [[nodiscard]] bool PlayerCopy(const Actor* apActor) const;
    [[nodiscard]] Reference ResolveBody(ActorLife aBody) const;
    // A caster may change models while its new life is in flight.
    [[nodiscard]] Reference ResolvePlayer(const ActorKey& aKey) const;
    void RenewPlayer(const ActorKey& aKey, ActorLife aNext);
    [[nodiscard]] bool Owns(const Actor* apActor) const;
    // Host horses keep their original registration. They never enter the copy population or deletion queue.
    void TrackHorses(std::span<const ActorSource> aHorses, const std::map<SubjectId, RegisteredActor>& aActors);
    struct Simulation
    {
        ActorMode mode{ActorMode::Local};
        bool following{};
        std::optional<ActorKey> copy;
    };
    [[nodiscard]] Simulation ReadSimulation(const Actor* apActor) const;
    void KeepIdlePackage(Actor& aActor, const ActorKey& aExpected) const;
    void LogRefusedPackage(const Actor& aActor, const TESPackage& aPackage) const;
    [[nodiscard]] bool Step(Actor* apActor, float aDelta, bool (*aPaired)(const ActorKey&)) const;
    [[nodiscard]] bool FootHeight(Actor* apActor, const NiPoint3& aPosition) const;
    [[nodiscard]] bool PassThrough(uint32_t aFirst, uint32_t aSecond) const;
    void PlayerArrived(const Location& aPlace);
    void RiderLanded(const ActorKey& aRider, ActorLife aHorse, bool aLocal);
    [[nodiscard]] static TESObjectCELL* ArrivalCell(const Location& aSpot, uint32_t aSpace);
    void FollowerArriving(uint32_t aHandle, const Location& aPlace);
    void TrackFollower(ActorLife aBody, bool aMember);
    void OriginalFollowers(std::map<uint32_t, uint32_t> aHandles);
    void ClearOverlaps();
    void DetachJobs()
    {
        m_jobs.Detach();
    }

  private:
    // Identity only. A worker compares these with 12769's live argument and never reads through them.
    struct CustomName
    {
        const ExtraTextDisplayData* text{};
        const char* pooled{};
        bool operator==(const CustomName&) const = default;
    };
    struct RideStep
    {
        std::atomic<bool> earlyClimb;
    };
    struct StepGoal
    {
        Location place;
        // Shared only while this horse keeps stepping for a remote driver. A late job cannot wake a new ride.
        std::shared_ptr<RideStep> ride;
        bool slides{};
        bool shortStep{};
        bool stoppedRide{};
        bool operator==(const StepGoal&) const = default;
    };
    struct Body
    {
        const Actor* identity{};
        uint32_t form{};
        ActorKey key;
        std::optional<StepGoal> goal;
        uint16_t level{};
        bool player{}, reportedScene{};
        BGSScene* scene{};
        TESPackage* package{};
        CustomName customName;
        // A per-registration signal. A late worker only wakes its original body.
        std::shared_ptr<std::atomic<bool>> changed = std::make_shared<std::atomic<bool>>();
        // Identity only. Only a matching live running slot can be ended.
        std::shared_ptr<std::atomic<const TESPackage*>> idle = std::make_shared<std::atomic<const TESPackage*>>();
        // The last package refused, for the log alone.
        std::shared_ptr<std::atomic<uint32_t>> refused = std::make_shared<std::atomic<uint32_t>>();
        [[nodiscard]] bool Matches(const Actor* apActor) const;
    };
    struct Spawn
    {
        uint32_t handle;
        const Actor* identity;
        uint32_t form;
        const TESNPC* base;
    };
    // Identity checks only. Always obtain live pointers from the checked reference.
    struct PerkBinding
    {
        const void* ranks{};
        uint32_t count{};
        const void* process{};
        const void* entries{};
    };
    struct Entry
    {
        [[nodiscard]] Reference Resolve() const;
        [[nodiscard]] Spawn Original() const
        {
            return {handle, body.identity, key.form, base};
        }
        CopyKind kind{};
        Body body;
        ActorKey key;
        uint32_t handle{};
        const TESNPC* base{};
        const void* model{};
        std::shared_ptr<GraphLifetime> graph;
        bool process{};
        bool material{};
        bool awaitingDeath{};
        bool waitingForSave{};
        bool warned{};
        bool placed{};
        bool heldBleedout{};
        void HoldBleedout(Actor& aActor, bool aCopy, bool aDead, uint8_t aDown);
        void RestoreState(Actor& aActor, const ActorCondition& aState);
        bool forcedPose{};
        bool waiting{};
        const void* hiddenRoot{};
        void Hold(Actor& aActor);
        void Show(Actor& aActor);
        void Release();
        std::array<uint32_t, 2> hands{};
        uint8_t weaponState{};
        bool loading{};
        bool reloadModel{};
        void ReloadBase(Actor& aActor);
        bool waitingForMenu{};
        std::optional<PerkBinding> perks;
        std::vector<Tints::Entry> painted;
        std::string name;
        std::optional<std::string> previousName;
        [[nodiscard]] CustomName WriteName(Actor& aActor, const std::string& aName);
        void ReleaseName() const;
        uint64_t linkedGraph{};
        std::shared_ptr<BSAnimationGraphManager> dependent;
        bool sitting{};
        bool Furniture(FurnitureWork aWork = FurnitureWork::Stand, BipedState aBiped = {},
                       ObjectAddress aFurniture = {});
    };

    [[nodiscard]] bool Remove(const Spawn& aSpawn);
    void Publish();
    [[nodiscard]] bool SharesSpot(const Entry& aEntry) const;
    void RefreshOverlaps(uint64_t aArriving = 0, const Location* apTarget = nullptr,
                         const std::optional<RiderContact>& aLanding = {});
    void Adopt(WorldId aWorld, ActorLife aBody);
    void ServiceModels(std::vector<RegistrationChange>& aChanges);
    void UpdateModel(Actor& aActor);
    void ReleaseGuest(bool aReplaced);
    void FollowDeparture(const Entry& aEntry, const NpcDeparture& aDeparture);
    void Refresh(Entry& aEntry, Actor& aActor);
    [[nodiscard]] Entry* Find(const ActorKey& aKey);
    // A worker may keep its last view through a world load until its next session query.
    // Bodies own only value snapshots and signals. Never put a counted engine reference here.
    struct JobView
    {
        bool guest{};
        std::vector<Body> actors;
        std::vector<Body> driven;
        [[nodiscard]] const Body* Find(const Actor* apActor) const;
        [[nodiscard]] const Body* Driven(const Actor* apActor) const;
        [[nodiscard]] const Body* MovementBody(const Actor* apActor) const;
    };
    ChooseMode m_chooseMode;
    ChooseOverlaps m_chooseOverlaps;
    OverlapRules m_overlapRules;
    std::atomic<bool> m_sharing;
    std::atomic<std::shared_ptr<const PlayerOverlaps>> m_overlaps;
    std::map<SubjectId, ActorLife> m_followers;
    std::map<uint32_t, uint32_t> m_originalFollowers;
    struct NpcFace
    {
        const TESNPC* base{};
        const void* model{};
        Appearance looks;
    };
    [[nodiscard]] TESNPC* MatchTemplate(Actor& aActor, TESNPC& aBase, uint32_t aPick);
    uint64_t m_leveledPicks{};
    std::map<uint32_t, NpcFace> m_faces;
    bool m_guest{};
    WorkerView<JobView> m_jobs;
    std::map<uint32_t, ActorKey> m_missing;
    std::mutex m_valueLock;
    ValueChanges m_changedValues;
    std::mutex m_factionLock;
    std::set<uint32_t> m_changedFactions;
    std::mutex m_modelLock;
    void RecordRevival(Actor* apActor);
    std::map<uint32_t, const Actor*> m_revived;
    std::set<uint32_t> m_deaths;
    std::vector<ActorLife> m_knocked;
    std::set<uint32_t> m_refused;
    std::set<uint32_t> m_finished;
    struct HorseController
    {
        Entry entry;
        bool driven{};
    };
    std::map<SubjectId, HorseController> m_horses;
    std::map<SubjectId, Entry> m_entries;
    DeferredRelease<Spawn> m_pending;
    struct Deletion
    {
        Spawn spawn;
        std::shared_ptr<DeleteSignal> signal = std::make_shared<DeleteSignal>();
        std::chrono::steady_clock::time_point warnAt = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    };
    // A late worker only acknowledges the original deletion. These survive a change of world.
    inline static thread_local const Deletion* s_issuing{};
    using Deletions = std::vector<Deletion>;
    Deletions m_deletions;
    std::atomic<std::shared_ptr<const Deletions>> m_deleteJobs;
    uint64_t m_generation{};
};
void Upkeep(Actor& aActor, bool aClipDeath, CopyUpkeep (*aStep)(CopyVitality, ActionNoise, float));
} // namespace Coop::Native
