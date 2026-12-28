#pragma once
#include <world/ObjectTypes.h>

namespace Coop
{
[[nodiscard]] uint32_t ChangedFields(uint32_t aFlags);
[[nodiscard]] uint32_t RecordedFields(bool aCell, uint32_t aFlags);
[[nodiscard]] uint32_t AccessFields(ObjectKind aKind);
[[nodiscard]] bool SharePlacement(ObjectKind aKind, ObjectOrigin aOrigin);
[[nodiscard]] uint32_t Applicable(const ObjectFacts& aObject, uint32_t aFields);
[[nodiscard]] uint32_t RefreshFields(const ObjectFacts& aHere, uint32_t aObserved);
[[nodiscard]] uint32_t Different(const PhysicalState& aHere, const PhysicalState& aWanted);
void MergeObject(ObjectReport& aSaved, const ObjectReport& aChange);
inline constexpr auto kRestRows = ObjectMove | ObjectScale | ObjectLocked | ObjectOpen | ObjectHarvest | ObjectOwner;
[[nodiscard]] uint32_t RestFields(const ObjectFacts& aHere, const ObjectReport& aWanted);
[[nodiscard]] bool ValidReport(const ObjectReport& aReport);
[[nodiscard]] ObjectPlan PlanObject(const ObjectFacts& aHere, const ObjectReport& aWanted, uint32_t aFields,
                                    bool aSnap);
[[nodiscard]] bool NextDamage(float aBefore, float aAfter, float aTarget);
[[nodiscard]] std::optional<float> EndKey(uint32_t aCycle, float aFrequency, float aEnd);
// A guest asks for these again at each attachment, or its own game keeps them: it needs no row once applied.
[[nodiscard]] bool AsksAgain(const ObjectFacts& aHere, const ObjectReport& aWanted, bool aSnap);
[[nodiscard]] bool KeepClip(uint64_t aSince, uint64_t aNow, bool aModel);
[[nodiscard]] bool SavedObject(const ObjectReport& aRow, uint32_t aRecorded);
[[nodiscard]] bool SameSavedObject(const ObjectFacts& aHere, const ObjectReport& aHost);
} // namespace Coop
