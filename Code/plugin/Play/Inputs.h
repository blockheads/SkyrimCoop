#pragma once
#include <cstdint>
#include <memory>

struct TESObjectREFR;

namespace Coop
{
struct GameInput;
struct InventoryPort;
struct TimePort;
struct WorldPort;
namespace Native
{
class Riding;
class ActorCopies;
class Simulation;
} // namespace Native
namespace Runtime
{
// Pin exactly one installed world for a native action. Loading and retirement events
// instead reach the original world through Runtime's load callbacks.
[[nodiscard]] std::shared_ptr<GameInput> ActionInput();
void ConnectMounts(Native::Riding& aRiding);
void ConnectTravel();
void ConnectItems();
[[nodiscard]] bool PayFine(TESObjectREFR* apPayer, TESObjectREFR* apTarget, uint32_t aGold, const void* apCaller);
void ConnectObjects(Native::ActorCopies& aActors, const Native::Simulation& aBodies);
void DetachObjects();
[[nodiscard]] WorldPort& ObjectPort(Native::ActorCopies& aActors);
void ConnectTime();
void DetachTime();
void FinishMenus();
[[nodiscard]] InventoryPort& ItemPort();
[[nodiscard]] TimePort& Calendar();
} // namespace Runtime
} // namespace Coop
