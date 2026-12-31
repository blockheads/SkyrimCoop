#pragma once
#include <atomic>
#include <cstdint>
#include <memory>

struct Actor;
struct IMenu;
class UI;
struct TESForm;
struct TESObjectREFR;

namespace Coop
{
struct GameInput;
struct InventoryPort;
struct MapPort;
struct TimePort;
struct WorldPort;
namespace Native
{
class Containers;
class Riding;
class ActorCopies;
class Fighting;
class Justice;
class Pairs;
class Simulation;
} // namespace Native
namespace Runtime
{
// Pin exactly one installed world for a native action. Loading and retirement events
// instead reach the original world through Runtime's load callbacks.
[[nodiscard]] std::shared_ptr<GameInput> ActionInput();
// The adapters a hook calls. ConnectHooks makes them before any hook is installed, and they outlive every hook.
[[nodiscard]] Native::ActorCopies& Actors();
[[nodiscard]] Native::Fighting& Combat();
[[nodiscard]] Native::Justice& Crime();
[[nodiscard]] Native::Pairs& Pairs();
// The host can get these events before there is a new world to publish.
void LoadingQuestReset(uint32_t aQuest);
void LoadingPlayerTransfer();
void ConnectDeveloper();
void ConnectMounts(Native::Riding& aRiding, std::shared_ptr<GameInput> (*apInput)());
void ConnectTravel();
void ConnectMaps(std::shared_ptr<GameInput> (*apInput)());
void MapChanged(const TESForm* apForm, uint32_t aFlags);
void AttachMap(bool aAttached);
void MapOpening(UI& aUi, IMenu& aMenu);
[[nodiscard]] MapPort& Maps();
[[nodiscard]] std::shared_ptr<std::atomic<bool>> CopySignal(const Actor* apActor);
void ConnectItems(const Native::ActorCopies& aActors, Native::Containers& aHolders,
                  std::shared_ptr<GameInput> (*apInput)());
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
