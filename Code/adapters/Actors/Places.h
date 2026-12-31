#pragma once
#include <Primitives.h>
#include <Values/ActorMotion.h>

struct Actor;
struct TESObjectCELL;
struct TESObjectREFR;

namespace Coop::Native
{
// A cell alone, as in an attached-cell walk. A body's place goes through PlaceKey.
[[nodiscard]] SubjectId CellKey(const TESObjectCELL& aCell);
// Where a body at that position in that cell is, the same on every game (NamePlace).
[[nodiscard]] SubjectId PlaceKey(const TESObjectCELL& aCell, float aX, float aY);
[[nodiscard]] SubjectId PlaceKey(const TESObjectREFR& aRef);
// The cell it is attached to, by form, or 0. Read the same on a graph job and the main thread.
[[nodiscard]] uint32_t CellOf(const TESObjectREFR& aRef);
[[nodiscard]] Location PlaceOf(const Actor& aActor);
[[nodiscard]] NiPoint3 PointOf(const Location& aPlace);
void Turn(Actor& aActor, const Location& aPlace);
} // namespace Coop::Native
