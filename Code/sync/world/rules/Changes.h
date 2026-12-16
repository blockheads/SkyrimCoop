#pragma once
#include <cstddef>
#include <world/ObjectTypes.h>

namespace Coop
{

struct ObjectHistory
{
    ObjectReport latest;
    ObjectAddress address;
    bool animated{};
    bool poseLid{};
    ActionId recorded{}; // Zero for state the file alone cannot restore.
    ObjectKind kind{};
};

enum class ObjectDelivery : uint8_t
{
    None,
    Broadcast,
    Publish
};
struct ObjectCapture
{
    std::optional<ObjectHistory> record;
    bool stamp{};
    ObjectDelivery delivery{};
    ObjectReport change;
};

enum class BirthStep : uint8_t
{
    Ignore,
    ProbeBlast,
    Local,
    Share
};
struct BirthPlan
{
    BirthStep step{};
    bool retire{}, track{}, snap{};
    uint32_t fields{};
};

enum class AttachmentStep : uint8_t
{
    Read,
    CheckPose,
    Adopt
};
enum class CutStep : uint8_t
{
    Keep,
    Drop,
    Apply
};
struct AttachmentPose
{
    bool lid{};
    uint32_t capture{};
};
enum class DirtyStep : uint8_t
{
    Capture,
    CheckBirth,
    Retire,
    Probe
};

inline constexpr size_t kProbesPerPlacement = 2;
struct ProbeBatch
{
    size_t count{}, remaining{};
};

[[nodiscard]] bool RequiresSnapshot(ActionId aRecorded, ActionId aSave);
[[nodiscard]] bool QueryPhysics(ObjectId aId, uint32_t aFields);
[[nodiscard]] uint32_t ReferenceMask(ObjectId aId, uint32_t aFields, bool aSimulated);
[[nodiscard]] std::optional<ObjectAddress> SnapshotPose(const ObjectReport& aState,
                                                        const std::optional<ObjectFacts>& aCurrent);
[[nodiscard]] std::optional<ObjectReport> FinishSnapshot(ObjectReport aState, bool aAnimated);
[[nodiscard]] bool ExpiredHazard(ObjectKind aKind, const std::optional<ObjectFacts>& aHere);
[[nodiscard]] std::optional<ObjectHistory> RecordClip(ObjectId aId, const std::optional<ObjectFacts>& aHere,
                                                      const ObjectHistory* apOld);
[[nodiscard]] ObjectCapture CaptureObject(ObjectId aId, const ObjectFacts& aHere, uint32_t aFields, ActionId aUsed,
                                          const ObjectHistory* apOld);
[[nodiscard]] BirthPlan PlanPlacement(ObjectAddress aObject, ObjectOrigin aOrigin,
                                      const std::optional<ObjectFacts>& aHere, const ObjectHistory* apOld,
                                      bool aTracked);
[[nodiscard]] std::optional<ObjectHistory> PlacementRecord(const BirthPlan& aPlan, const ObjectFacts& aHere,
                                                           ActionId aBirth);
[[nodiscard]] std::optional<uint32_t> SupersededAttachment(const ObjectEvent& aEvent);
[[nodiscard]] AttachmentStep CheckAttachment(uint32_t aForm, bool aKnown, bool aPending);
[[nodiscard]] CutStep DeferredDamage(ObjectId aId, const ObjectFacts& aHere, const ObjectReport* apCut);
[[nodiscard]] AttachmentPose PoseAttachment(const ObjectFacts& aHere, const ObjectHistory* apRecord);
[[nodiscard]] DirtyStep CheckDirty(uint32_t aForm, bool aKnown);
[[nodiscard]] bool LostHazard(ObjectAddress aLost, const ObjectHistory* apRecord);
[[nodiscard]] ProbeBatch LifetimeProbes(size_t aDue, size_t aHandles);

struct SnapshotRead
{
    ObjectReport state;
    bool pose{};
};
[[nodiscard]] SnapshotRead BeginSnapshot(const ObjectHistory& aRecord);
[[nodiscard]] std::optional<ObjectAddress> RestChest(ObjectId aId, const ObjectHistory* apRecord);
[[nodiscard]] BirthPlan InspectBirth(ObjectOrigin aOrigin, bool aAlive);
[[nodiscard]] bool BeginPlacement(ObjectOrigin aOrigin);
[[nodiscard]] bool ShouldReadAttachment(AttachmentStep aStep, bool aNeedsPose);
[[nodiscard]] DirtyStep RecheckBirth(bool aPresent);
[[nodiscard]] bool CheckHazard(ObjectKind aKind, bool aJoining);
} // namespace Coop
