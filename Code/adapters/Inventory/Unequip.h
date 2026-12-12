#pragma once

struct Actor;
struct EquipManager;

namespace Coop::Native
{
void UnequipAll(EquipManager& aManager, Actor& aActor, void (*apFinish)(EquipManager*, Actor*));
} // namespace Coop::Native
