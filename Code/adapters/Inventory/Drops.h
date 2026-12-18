#pragma once
#include <inventory/InventoryTypes.h>

struct TESObjectREFR;
namespace Coop::Native
{
// A pending native drop consumes pickup until its first receipt, with no session id yet.
[[nodiscard]] std::optional<NativeDrop> CaptureDrop(uint32_t aHandle);
[[nodiscard]] std::optional<SubjectId> DropSubject(const TESObjectREFR& aRef);
[[nodiscard]] TESObjectREFR* ResolveDrop(SubjectId aObject);
void ForgetDrops();
// Names every save-created item reference of the loaded image that no drop holds yet. Returns how many it named.
size_t NameImageReferences(SubjectId (*aName)(uint32_t aForm));
} // namespace Coop::Native
