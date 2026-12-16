#pragma once
#include <world/ObjectTypes.h>

namespace Coop
{
[[nodiscard]] uint32_t ChangedFields(uint32_t aFlags);
[[nodiscard]] uint32_t RecordedFields(bool aCell, uint32_t aFlags);
[[nodiscard]] uint32_t AccessFields(ObjectKind aKind);
[[nodiscard]] bool SharePlacement(ObjectKind aKind, ObjectOrigin aOrigin);
[[nodiscard]] uint32_t Applicable(const ObjectFacts& aObject, uint32_t aFields);
[[nodiscard]] uint32_t Different(const PhysicalState& aHere, const PhysicalState& aWanted);
void MergeObject(ObjectReport& aSaved, const ObjectReport& aChange);
inline constexpr auto kRestRows = ObjectMove | ObjectScale | ObjectLocked | ObjectOpen | ObjectHarvest | ObjectOwner;
[[nodiscard]] uint32_t RestFields(const ObjectFacts& aHere, const ObjectReport& aWanted);
[[nodiscard]] bool ValidReport(const ObjectReport& aReport);
[[nodiscard]] ObjectPlan PlanObject(const ObjectFacts& aHere, const ObjectReport& aWanted, uint32_t aFields,
                                    bool aSnap);
[[nodiscard]] bool NextDamage(float aBefore, float aAfter, float aTarget);
[[nodiscard]] std::optional<float> EndKey(uint32_t aCycle, float aFrequency, float aEnd);
[[nodiscard]] bool KeepClip(uint64_t aSince, uint64_t aNow, bool aModel);
[[nodiscard]] bool SavedObject(const ObjectReport& aRow, uint32_t aRecorded);
[[nodiscard]] bool SameSavedObject(const ObjectFacts& aHere, const ObjectReport& aHost);

[[nodiscard]] bool PlaceableBase(PhysicalBase aBase);
[[nodiscard]] bool PhysicalObject(PhysicalBase aBase, bool aTemporary, bool aTemporaryBase, bool aLooseItem);
[[nodiscard]] bool CrossCellMove(bool aLoaded, bool aActivator);
[[nodiscard]] bool RepairBeforeDamage(float aBefore, float aTarget);
} // namespace Coop
