#pragma once
#include <Values/Holdings.h>

struct TESForm;
struct TESObjectCELL;
struct TESObjectREFR;

namespace Coop::Native
{
// A spot in that cell, named by its worldspace outdoors.
[[nodiscard]] DropSite SiteIn(const TESObjectCELL& aCell, const std::array<float, 3>& aPosition,
                              const std::array<float, 3>& aRotation);
// A new reference there, by handle (13723). None where this game lacks the cell or worldspace.
uint32_t CreateAt(TESForm& aBase, const DropSite& aSite);
// Within its cell, one axis at a time. MoveTo would disable and enable it.
void Shift(TESObjectREFR& aRef, const std::array<float, 3>& aPosition, const std::array<float, 3>& aRotation);
} // namespace Coop::Native
