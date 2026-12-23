#pragma once
#include <Values/Holdings.h>
#include <core/ActorTypes.h>
#include <variant>
#include <vector>
#include <world/ObjectTypes.h>

namespace Coop
{
// A placed reference, the host's own player or NPC, or a guest's copy.
using MoveMarker = std::variant<ObjectAddress, ActorSource, ActorLife>;

struct SpawnPoint
{
    DropSite site;
    bool loose{}; // an item that needs a drop ID
};

enum class ObjectScan : uint8_t
{
    Poses,
    PosesAndAccess,
    ChangesAndAccess
};

// Between frames only. Addresses are local and are checked again at the call.
struct WorldPort
{
    virtual ~WorldPort() = default;
    [[nodiscard]] virtual std::vector<VisualCue> Playing() const = 0;
    [[nodiscard]] virtual VisualAnchor Anchor(uint32_t aHandle) const = 0;
    virtual bool Draw(const WorldVisual& aVisual, VisualAddress aTarget, VisualAddress aFacing) = 0;
    // Every temp effect ends, as Game.ClearTempEffects does (41398).
    virtual void ClearEffects() = 0;
    [[nodiscard]] virtual std::vector<GlobalReading> Variables() const = 0;
    [[nodiscard]] virtual std::optional<GlobalReading> Variable(uint32_t aForm) const = 0;
    [[nodiscard]] virtual std::optional<SpawnPoint> SpawnLocation(ActorLife aBody, bool aHere, uint32_t aBase) = 0;
    [[nodiscard]] virtual bool MoveNpc(const ActorSource& aActor, const MoveMarker& aMarker, const NpcMove& aMove) = 0;
    virtual void Spawn(uint32_t aBase, const DropSite& aSite) = 0;
    // A console line the host did not run: its player is dead, or the player or the object is not here.
    virtual void Refused(const WorldCommand& aCommand) = 0;
    // Only a base this game knows as an explosion (EXPL), placed by 13723 where this game has the cell loaded.
    virtual void PlaceBlast(const ScriptBlast& aBlast) = 0;
    virtual void SetVariable(uint32_t aForm, float aValue) = 0;
    // The file already carries ordinary saved changes. Guests also check interior access and linked locks.
    [[nodiscard]] virtual std::vector<uint32_t> Attached(ObjectScan aScan) const = 0;
    virtual void Record(ObjectAddress aObject, uint32_t aFields, uint32_t aRecorded) = 0;
    [[nodiscard]] virtual bool NeedsInspection(uint32_t aForm, ObjectScan aScan) const = 0;
    // A disabled reference or one without a model can still own this handle.
    [[nodiscard]] virtual bool Alive(ObjectAddress aObject) const = 0;
    [[nodiscard]] virtual std::optional<ObjectFacts> Inspect(uint32_t aForm) const = 0;
    [[nodiscard]] virtual std::string Pose(ObjectAddress aObject) const = 0;
    [[nodiscard]] virtual std::optional<ObjectAddress> Create(const ObjectReport& aObject) = 0;
    virtual void Apply(ObjectAddress aObject, const ObjectReport& aReport, NativeEdit aEdit) = 0;
    [[nodiscard]] virtual PullResult Activate(ObjectAddress aObject, ActorLife aPlayer, bool aHere) = 0;
    virtual void HarvestEvent(ObjectAddress aPlant, ActorLife aPlayer) = 0;
    // Skyrim stops an object's clip while this game's camera does not see it. It runs on for a clip's time after this.
    virtual void KeepMoving(ObjectAddress aObject) = 0;
    [[nodiscard]] virtual bool Play(ObjectAddress aObject, const std::string& aEvent) = 0;
    [[nodiscard]] virtual bool Touch(ObjectAddress aTrap, const TrapTouch& aTouch) = 0;
    virtual void Hit(ObjectAddress aTrap, const TrapBlow& aBlow) = 0;
};
} // namespace Coop
