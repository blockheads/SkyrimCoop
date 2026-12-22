#pragma once
#include <inventory/InventoryTypes.h>

struct TESObjectREFR;
namespace Coop::Native
{
// A pending native drop consumes pickup until its first receipt, with no session id yet.
[[nodiscard]] std::optional<NativeDrop> CaptureDrop(uint32_t aHandle);
[[nodiscard]] std::optional<SubjectId> DropSubject(const TESObjectREFR& aRef);
[[nodiscard]] TESObjectREFR* ResolveDrop(SubjectId aObject);
// Its reference was deleted and collected (36459), not unloaded: no form, and no change record to bring it back.
// Never ask during a load or a reset: Skyrim stores no change records then (35570).
[[nodiscard]] bool DropCollected(SubjectId aObject);
void ForgetDrops();
// Names every save-created item reference of the loaded image that no drop holds yet. Returns how many it named.
size_t NameImageReferences();
} // namespace Coop::Native
