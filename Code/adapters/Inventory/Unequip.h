#pragma once

struct Actor;
struct EquipManager;
struct ExtraDataList;
struct TESBoundObject;
struct TESObjectREFR;

namespace Coop::Native
{
[[nodiscard]] bool HoldsList(const TESObjectREFR& aOwner, const TESBoundObject* apBase, const ExtraDataList* apList);
void UnequipAll(EquipManager& aManager, Actor& aActor, void (*apFinish)(EquipManager*, Actor*));
} // namespace Coop::Native
