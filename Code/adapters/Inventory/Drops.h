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
} // namespace Coop::Native
