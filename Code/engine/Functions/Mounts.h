#pragma once
#include <EngineFunction.h>

struct Actor;
struct BSAnimationGraphChannel;
struct BSAnimationGraphManager;
struct BSAnimationUpdateData;
template <class T> struct GameArray;
struct IMovementDrivenControl;
struct NiAVObject;
struct NiObjectNET;
struct NiTimeController;
struct NiTransform;
struct RefrInteraction;

// Steam 1.7.104. Interaction and manager pointer arguments use intrusive ownership.
ENGINE_SIGNATURE(19649, bool(const Actor*, RefrInteraction**)); // Actor::GetMountInteraction
ENGINE_SIGNATURE(20318, void(NiTimeController*, float)); // REFRSyncController::Update
ENGINE_SIGNATURE(20319, NiTimeController*(uint32_t*, NiAVObject*, uint32_t*, NiAVObject*, const NiTransform*, bool)); // REFRSyncController::Attach
ENGINE_SIGNATURE(40353, uint32_t(RefrInteraction*)); // MountInteraction::OnSeated
ENGINE_SIGNATURE(40356, uint32_t(RefrInteraction*)); // MountInteraction::Update
ENGINE_SIGNATURE(40358, uint32_t(RefrInteraction*, Actor**, Actor**)); // MountInteraction::SeatRider
ENGINE_SIGNATURE(41540, uint64_t(RefrInteraction*, bool)); // RefrInteraction::AttachToRider
ENGINE_SIGNATURE(41709, void(IMovementDrivenControl*)); // MovementControllerNPC::DisablePlayerControl
ENGINE_SIGNATURE(41710, void(IMovementDrivenControl*)); // MovementControllerNPC::EnablePlayerControl
ENGINE_SIGNATURE(63358, void(BSAnimationGraphManager*, BSAnimationUpdateData*)); // BSAnimationGraphManager::Update
ENGINE_SIGNATURE(63365, bool(BSAnimationGraphManager*, BSAnimationGraphManager**, GameArray<BSAnimationGraphChannel*>*)); // AttachSyncedManager
ENGINE_SIGNATURE(63367, bool(BSAnimationGraphManager*, BSAnimationGraphManager**, GameArray<BSAnimationGraphChannel*>*)); // DetachSyncedManager
ENGINE_SIGNATURE(70517, void(NiObjectNET*, NiTimeController*)); // NiObjectNET::RemoveController
