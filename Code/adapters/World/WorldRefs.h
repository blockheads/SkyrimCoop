#pragma once
#include <NoCopyMove.h>
#include <adapters/Actors/HeldRef.h>
#include <world/WorldPort.h>

struct Actor;
struct BSTempEffect;
struct TESForm;
struct TESObjectREFR;
struct NiControllerSequence;
struct TESTrapHitEvent;
struct TrapData;

namespace Coop::Native
{
class ActorCopies;

// A handle is held through each engine call, including a call that deletes its target.
class HeldObject
{
  public:
    explicit HeldObject(ObjectAddress aAddress);
    [[nodiscard]] bool Alive() const;
    [[nodiscard]] TESObjectREFR* Get() const&;
    [[nodiscard]] TESObjectREFR* Get() const&& = delete;

  private:
    HeldRef m_ref;
    uint32_t m_form{};
};

class WorldRefs final : public WorldPort
{
  public:
    using Recorded = uint32_t (*)(bool, uint32_t);
    using MoreDamage = bool (*)(float, float, float);
    WorldRefs(ActorCopies& aActors, Recorded aRecorded, MoreDamage aMore)
        : m_actors(aActors), m_recorded(aRecorded), m_more(aMore)
    {
    }
    [[nodiscard]] std::vector<VisualCue> Playing() const override;
    [[nodiscard]] VisualAnchor Anchor(uint32_t aHandle) const override;
    bool Draw(const WorldVisual& aVisual, VisualAddress aTarget, VisualAddress aFacing) override;
    void ClearEffects() override;
    [[nodiscard]] std::vector<GlobalReading> Variables() const override;
    [[nodiscard]] std::optional<GlobalReading> Variable(uint32_t aForm) const override;
    [[nodiscard]] std::optional<SpawnPoint> SpawnLocation(ActorLife aBody, bool aHere, uint32_t aBase) override;
    [[nodiscard]] bool MoveNpc(const ActorSource& aActor, const MoveMarker& aMarker, const NpcMove& aMove) override;
    void Spawn(uint32_t aBase, const DropSite& aSite) override;
    void Refused(const WorldCommand& aCommand) override;
    void PlaceBlast(const ScriptBlast& aBlast) override;
    void SetVariable(uint32_t aForm, float aValue) override;
    [[nodiscard]] std::vector<uint32_t> Attached(ObjectScan aScan) const override;
    void Record(ObjectAddress aObject, uint32_t aFields, uint32_t aRecorded) override;
    [[nodiscard]] bool NeedsInspection(uint32_t aForm, ObjectScan aScan) const override;
    [[nodiscard]] bool Alive(ObjectAddress aObject) const override;
    [[nodiscard]] std::optional<ObjectFacts> Inspect(uint32_t aForm) const override;
    [[nodiscard]] std::string Pose(ObjectAddress aObject) const override;
    std::optional<ObjectAddress> Create(const ObjectReport& aObject) override;
    void Apply(ObjectAddress aObject, const ObjectReport& aReport, NativeEdit aEdit) override;
    PullResult Activate(ObjectAddress aObject, ActorLife aPlayer, bool aHere) override;
    void HarvestEvent(ObjectAddress aPlant, ActorLife aPlayer) override;
    void KeepMoving(ObjectAddress aObject) override;
    bool Play(ObjectAddress aObject, const std::string& aEvent) override;
    bool Touch(ObjectAddress aTrap, const TrapTouch& aTouch) override;
    void Hit(ObjectAddress aTrap, const TrapBlow& aBlow) override;

    [[nodiscard]] static std::optional<VisualCue> StartVisual(BSTempEffect* apEffect);
    [[nodiscard]] static VisualCue StopVisual(TESObjectREFR* apTarget, TESForm* apForm);
    [[nodiscard]] static bool Placeable(const TESForm& aBase);
    [[nodiscard]] static bool LeveledNpc(uint32_t aForm);
    [[nodiscard]] static bool PlacedItem(const TESObjectREFR* apRef);
    [[nodiscard]] static bool Physical(const TESObjectREFR* apRef);
    [[nodiscard]] static ObjectAddress PickTarget();
    [[nodiscard]] static Activation Press(TESObjectREFR& aObject);
    [[nodiscard]] static float Health(const TESObjectREFR& aRef);
    [[nodiscard]] static ObjectAddress Spawned(uint32_t aHandle);
    static void Finish(TESObjectREFR& aRef, NiControllerSequence& aTo, float aOffset);
    [[nodiscard]] static TrapTouch Contact(const TESTrapHitEvent& aEvent, bool aVectors);
    [[nodiscard]] static TrapBlow Blow(const TrapData& aData, ActorLife aVictim);
    // 13723 places an explosion in an interior cell given, else at the position in the worldspace.
    [[nodiscard]] static std::optional<ScriptBlast> Blast(const TESForm* apBase, const NiPoint3* apPoint,
                                                          const TESObjectCELL* apCell, const TESWorldSpace* apWorld);

    // The objects IsFadedIn 19384 calls visible, so their clips run on out of sight.
    static void KeepMoving(TESObjectREFR& aRef);
    [[nodiscard]] static bool Moving(const void* apNode);
    static void ForgetMoving();

    inline static thread_local bool applying{};
    inline static thread_local bool relaying{};

  private:
    void Damage(TESObjectREFR& aRef, float aTarget) const;
    ActorCopies& m_actors;
    Recorded m_recorded;
    MoreDamage m_more;
};
} // namespace Coop::Native
