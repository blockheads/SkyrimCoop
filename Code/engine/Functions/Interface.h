#pragma once

// Interface: the engine functions we call or hook, one signature per Address Library ID (EngineFunction.h).
// Generated once from the code, then edited by hand: each ID lives here only.
#include <EngineFunction.h>

#include <Camera/VATS.h>
#include <Interface/IMenu.h>

struct Actor;
struct BSFixedString;
struct ConsoleLog;
struct FxDelegateArgs;
struct GFxValue;
struct ItemList;
struct SelectedEntry;
struct MapMenu;
struct PlayerCamera;
struct SleepWaitMenu;
struct StatsMenu;
struct TESCamera;
struct TESCameraState;
struct TESObjectREFR;
class UI;
struct UIMessage;
struct UIMessageQueue;
struct VATS;

ENGINE_SIGNATURE(13631, void(UIMessageQueue*, const BSFixedString* apMenu, uint32_t aType, void* apData)); // UIMessageQueue::AddMessage
ENGINE_SIGNATURE(21600, void(PlayerCamera*, void*, void*, double*)); // GameFunc::native::IsPC1stPerson
ENGINE_SIGNATURE(33026, void(TESCamera*, TESCameraState*)); // TESCamera::SetState
ENGINE_SIGNATURE(44282, void(VATS*, VATS::Mode aMode)); // VATS::SetMode
ENGINE_SIGNATURE(50790, void(PlayerCamera*)); // PlayerCamera::ForceFirstPerson
ENGINE_SIGNATURE(50796, void(PlayerCamera*)); // PlayerCamera::ForceThirdPerson
ENGINE_SIGNATURE(50824, void(PlayerCamera*, bool)); // PlayerCamera::LeaveBleedout
ENGINE_SIGNATURE(50830, void(PlayerCamera*, uint32_t)); // Rebuild the camera's controller filter
ENGINE_SIGNATURE(50831, void(PlayerCamera*)); // Remove it when the player has no controller
ENGINE_SIGNATURE(50838, void(PlayerCamera*, Actor*)); // PlayerCamera::SetCameraTarget
ENGINE_SIGNATURE(50951, void(const FxDelegateArgs&)); // BarterMenu::ItemSelect
ENGINE_SIGNATURE(50955, void(Actor*)); // BarterMenu::OpenMenu
ENGINE_SIGNATURE(51017, SelectedEntry*(ItemList*)); // ItemList::GetSelectedItem
ENGINE_SIGNATURE(51031, void(ItemList*, TESObjectREFR*)); // ItemList::Update_Impl
ENGINE_SIGNATURE(51110, void(ConsoleLog*, const char* apFormat, va_list aArguments)); // ConsoleLog::VPrint
ENGINE_SIGNATURE(51508, void(const FxDelegateArgs* apArgs));
ENGINE_SIGNATURE(51509, void(const FxDelegateArgs* apArgs));
ENGINE_SIGNATURE(51968, void(void*)); // LockpickingMenu::Unlock
ENGINE_SIGNATURE(51981, bool(void*)); // LockpickingMenu::CheckLockpickCrime
ENGINE_SIGNATURE(52486, UI_MESSAGE_RESULTS(SleepWaitMenu*, UIMessage&)); // SleepWaitMenu::ProcessMessage
ENGINE_SIGNATURE(52488, void(const FxDelegateArgs&));
ENGINE_SIGNATURE(52489, void(const FxDelegateArgs&)); // SleepWaitMenu::Cancel
ENGINE_SIGNATURE(52538, void(StatsMenu*, int32_t)); // StatsMenu::ModifyPerkPoints
ENGINE_SIGNATURE(52942, void(Actor*)); // training menu, called by 55582
ENGINE_SIGNATURE(53102, UI_MESSAGE_RESULTS(MapMenu*, UIMessage&)); // MapMenu::sub_53102
ENGINE_SIGNATURE(53111, uint64_t(MapMenu*)); // MapMenu::RefreshMarkers
ENGINE_SIGNATURE(53112, uint64_t(MapMenu*, bool)); // MapMenu::sub_53112
ENGINE_SIGNATURE(82074, bool(const UI*, const BSFixedString&)); // Unknown3::IsMenuOpen
ENGINE_SIGNATURE(82082, uint64_t(UI*)); // ProcessEventQueue_HookTarget_Enter
ENGINE_SIGNATURE(82083, uint64_t(UI*));
ENGINE_SIGNATURE(82237, uint32_t(void*, void*)); // GFxValue::ObjectInterface::GetArraySize
ENGINE_SIGNATURE(82241, bool(void*, void*, uint32_t, GFxValue*)); // GFxValue::ObjectInterface::GetElement
ENGINE_SIGNATURE(82245, bool(void*, void*, const char*, GFxValue*, bool)); // GFxValue::ObjectInterface::GetMember
ENGINE_SIGNATURE(82256, bool(void*, void*, GFxValue*, const char*, const GFxValue*, uint32_t, bool)); // GFxValue::ObjectInterface::Invoke
ENGINE_SIGNATURE(82270, void(void*, GFxValue*, void*)); // GFxValue::ObjectInterface::ObjectRelease
ENGINE_SIGNATURE(82280, bool(void*, void*, uint32_t, int32_t)); // GFxValue::ObjectInterface::RemoveElements
ENGINE_SIGNATURE(524025, void(const FxDelegateArgs&)); // SleepWaitMenu::OK
ENGINE_SIGNATURE(50945, UI_MESSAGE_RESULTS(IMenu*, UIMessage&));
ENGINE_SIGNATURE(51126, UI_MESSAGE_RESULTS(IMenu*, UIMessage&));
ENGINE_SIGNATURE(51848, UI_MESSAGE_RESULTS(IMenu*, UIMessage&)); // InventoryMenu::sub_51848
ENGINE_SIGNATURE(51950, UI_MESSAGE_RESULTS(IMenu*, UIMessage&)); // LockpickingMenu::ProcessMessage
