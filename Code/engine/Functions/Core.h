#pragma once

// Core: the engine functions we call or hook, one signature per Address Library ID (EngineFunction.h).
// Generated once from the code, then edited by hand: each ID lives here only.
#include <EngineFunction.h>

#include <Events/EventDispatcher.h>
#include <ExtraData/ExtraContainerChanges.h>
#include <Forms/TESForm.h>
#include <Forms/TESQuest.h>
#include <Misc/BSScript.h>
#include <NetImmerse/NiCamera.h>
#include <Primitives.h>
#include <TESObjectREFR.h>

struct Actor;
struct PlayerCharacter;
struct BGSActionData;
struct BGSOutfit;
struct BGSSaveLoadFile;
struct BSFixedString;
struct BSInputDeviceManager;
struct BSPathingLocation;
struct BSPathingSolution;
struct BSPortalGraphEntry;
struct BSReadWriteLock;
struct BSThread;
struct BSTimer;
struct BSTempEffect;
struct BSXAudio2GameSound;
struct BShkbAnimationGraph;
struct CharacterRows;
struct ClipsLoaded;
struct DefaultObjectManager;
struct DialogueItem;
struct EnchantmentItem;
struct EquipData;
struct EquipManager;
struct EventDispatcherManager;
struct ExtraDataList;
struct GameHeap;
struct InputEvent;
struct MagicEquipData;
struct Main;
struct MessageBoxData;
struct NiAVObject;
struct NiCamera;
struct NiPoint3;
struct NiRenderedTexture;
namespace NodeMemory
{
struct ArrayView;
}
struct PathingRequest;
struct ProcessLists;
struct ObjectiveEvent;
struct QuestStatusEvent;
struct Script;
struct ShadowSceneNode;
struct ShoutEquipData;
namespace AnimationObjects
{
struct Singleton;
}
struct SwingCollector;
struct TESBoundObject;
struct TESForm;
struct TESGlobal;
struct TESIdleForm;
struct TESObjectARMO;
struct TESObjectCELL;
struct TESObjectREFR;
struct TESPackageEvent;
struct TESTrapHitEvent;
struct TESWorldSpace;
struct TimeData;
struct TintMask;
struct hkEventContext;
struct hkbBehaviorGraphInternalState;

ENGINE_SIGNATURE(11436, TESForm*(uint32_t)); // BGSDefaultObjectManager::GetDefaultObject
ENGINE_SIGNATURE(11572, void*(void*)); // ExtraDataList__Destroy
ENGINE_SIGNATURE(13894, DefaultObjectManager&()); // BGSDefaultObjectManager::GetSingleton
ENGINE_SIGNATURE(14298, EventDispatcherManager*()); // ScriptEventSourceHolder::GetSingleton
ENGINE_SIGNATURE(14617, TESForm*(uint32_t)); // LookupFormByID
ENGINE_SIGNATURE(15870, NiAVObject*(const void*)); // FindCollidableObject
ENGINE_SIGNATURE(15998, ExtraDataList*(ExtraContainerChanges::Entry*)); // InventoryEntryData::GetFavoriteExtraList
ENGINE_SIGNATURE(15994, float(ExtraContainerChanges::Entry*)); // GetSpeechcraftBarterExperience
ENGINE_SIGNATURE(16059, BSPointerHandle<TESObjectREFR>*(ExtraContainerChanges::Data*, BSPointerHandle<TESObjectREFR>* apResult, TESObjectREFR* apRef, TESBoundObject* apItem, int32_t aCount, ITEM_REMOVE_REASON aReason, ExtraDataList* apExtraList, TESObjectREFR* apMoveToRef, const NiPoint3* apDropLoc, TESObjectREFR* apDropRef)); // InventoryChanges::RemoveItem
ENGINE_SIGNATURE(16098, void(ExtraContainerChanges::Data*, ExtraContainerChanges::Entry*, ExtraDataList*));
ENGINE_SIGNATURE(16113, TESObjectARMO*(ExtraContainerChanges::Data*, uint32_t)); // InventoryChanges::GetArmorInSlot
ENGINE_SIGNATURE(16120, uintptr_t(ExtraContainerChanges::Data*, TESObjectREFR*, TESObjectREFR*, TESForm*, bool, bool));
ENGINE_SIGNATURE(16128, void(ExtraContainerChanges::Data*, void*, uint32_t, BGSOutfit*)); // InventoryChanges::AddLeveledEntries
ENGINE_SIGNATURE(16129, void*(ExtraContainerChanges::Data*)); // InventoryChanges::InitLeveledItems
ENGINE_SIGNATURE(16145, void*(ExtraContainerChanges::Data*, TESBoundObject*, ExtraDataList*, float));
ENGINE_SIGNATURE(16146, ExtraDataList*(ExtraContainerChanges::Data*, TESBoundObject*, ExtraDataList*, EnchantmentItem*, uint16_t)); // InventoryChanges::EnchantObject
ENGINE_SIGNATURE(19364, void(void*, void* apSink));
ENGINE_SIGNATURE(19384, bool(const void* apFadeNode)); // BSFadeNode__IsFadedIn
ENGINE_SIGNATURE(21435, bool(TESObjectREFR*, TESForm*, void*, double*)); // Condition GetItemCount
ENGINE_SIGNATURE(21743, bool(void* apSubject, void* apParam1, void* apParam2, double* apResult)); // GameFunc::native::IsLastHostileActor
ENGINE_SIGNATURE(21744, bool(void* apSubject, void* apParam1, void* apParam2, double* apResult)); // GameFunc::native::ShouldAttackKill
ENGINE_SIGNATURE(21954, bool(void*, Script*, TESObjectREFR*, int32_t, bool)); // ScriptCompiler::Compile
ENGINE_SIGNATURE(23329, bool(void*, Script*, uint32_t, TESObjectREFR*, uint32_t*, uint32_t, uint32_t*, uint32_t, bool, bool));
ENGINE_SIGNATURE(23526, void(uint32_t, Actor*, Actor*, float*)); // ApplyPerkEntries
ENGINE_SIGNATURE(23607, TESForm*()); // GetLeftHandSlot
ENGINE_SIGNATURE(23608, TESForm*()); // GetRightHandSlot
ENGINE_SIGNATURE(23933, void(TESQuest::Objective*, uint32_t aState)); // BGSQuestObjective::SetState
ENGINE_SIGNATURE(23951, EventDispatcher<ObjectiveEvent> * ()); // ObjectiveState::GetEventSource
ENGINE_SIGNATURE(24602, TESIdleForm*(void* apSelector, BGSActionData* apData)); // coop_PickIdleForAction
ENGINE_SIGNATURE(25076, void(TESQuest*, uint16_t aStage, uint8_t aItem)); // record an instance's log entry
ENGINE_SIGNATURE(25260, void(QuestStageItem*, bool aSkipConditions));
ENGINE_SIGNATURE(40509, bool(PlayerCharacter*, QuestStageItem*)); // add a journal entry
ENGINE_SIGNATURE(40510, void(PlayerCharacter*, TESQuest::Objective*, uint32_t aInstance)); // refresh objective targets
ENGINE_SIGNATURE(25196, EventDispatcher<QuestStatusEvent>*()); // QuestStatus::GetEventSource
ENGINE_SIGNATURE(25925, SwingCollector*(int, bool));
ENGINE_SIGNATURE(26003, TESObjectREFR*(const void*)); // FindCollidableRef
ENGINE_SIGNATURE(26503, float(int32_t, int32_t, bool)); // GetDifficultyMultiplier
ENGINE_SIGNATURE(27040, void(const GameArray<TintMask*>& acTints, NiRenderedTexture* apTexture)); // ApplyMasksToRenderTarget
ENGINE_SIGNATURE(30635, BSPathingLocation*(void*, BSPathingLocation*, Actor*)); // Pathing::sub_30635
ENGINE_SIGNATURE(30640, BSPathingLocation*(void*, BSPathingLocation*, const NiPoint3*, TESObjectCELL*, TESWorldSpace*)); // Pathing::sub_30640
ENGINE_SIGNATURE(32953, uint32_t(uint8_t* apResult, BShkbAnimationGraph** appGraph)); // AnimationGraphVisitor_AddRagdollToWorld
ENGINE_SIGNATURE(35503, bool(void*, uint32_t formId, TESForm::ChangeFlags& changeFlags));
ENGINE_SIGNATURE(36291, void(TimeData*, float)); // Calendar::Update
ENGINE_SIGNATURE(36559, uint64_t(Main*, uint32_t, bool)); // Draw, called by 36558
ENGINE_SIGNATURE(36564, short(Main*)); // ProcessEvents_Enter
ENGINE_SIGNATURE(36581, uint64_t(void*)); // Main::sub_36581
ENGINE_SIGNATURE(36609, NiCamera*()); // Main::WorldRootCamera
ENGINE_SIGNATURE(37996, uint32_t(void*, const void*, void*)); // BSTEventSink_BSTransformDeltaEvent_::Handle
ENGINE_SIGNATURE(38894, void*(EquipManager*, Actor* apActor, TESForm* apItem, ExtraDataList* apExtraDataList, int aCount, TESForm* apSlot, bool abQueueEquip, bool abForceEquip, bool abPlaySound, bool abApplyNow)); // ActorEquipManager::EquipObject
ENGINE_SIGNATURE(38896, void*(EquipManager*, Actor*, TESForm*, uint32_t)); // ActorEquipManager::EquipSpellBySlot
ENGINE_SIGNATURE(38897, void*(EquipManager*, Actor*, TESForm*)); // ActorEquipManager::EquipShout
ENGINE_SIGNATURE(38899, void(EquipManager*, Actor*)); // ActorEquipManager::UnequipAll
ENGINE_SIGNATURE(38901, void*(EquipManager*, Actor* apActor, TESForm* apItem, ExtraDataList* apExtraDataList, int aCount, TESForm* apSlot, bool abQueueEquip, bool abForceEquip, bool abPlaySound, bool abApplyNow, TESForm* apSlotToReplace)); // ActorEquipManager::UnequipObject
ENGINE_SIGNATURE(38903, void*(EquipManager*, Actor*, TESForm*, uint32_t)); // ActorEquipManager::UnequipSpellBySlot
ENGINE_SIGNATURE(38904, void*(EquipManager*, Actor*, TESForm*)); // ActorEquipManager::UnequipShout
ENGINE_SIGNATURE(38928, void*(EquipManager*, Actor* apActor, TESForm* apSpell, MagicEquipData* apData));
ENGINE_SIGNATURE(38929, void*(EquipManager*, Actor* apActor, TESForm* apItem, EquipData* apData));
ENGINE_SIGNATURE(38930, void*(EquipManager*, Actor* apActor, TESForm* apShout, ShoutEquipData* apData));
ENGINE_SIGNATURE(38933, void*(EquipManager*, Actor* apActor, TESForm* apSpell, MagicEquipData* apData));
ENGINE_SIGNATURE(38934, void*(EquipManager*, Actor* apActor, TESForm* apItem, EquipData* apData));
ENGINE_SIGNATURE(38935, void*(EquipManager*, Actor* apActor, TESForm* apShout, ShoutEquipData* apData));
ENGINE_SIGNATURE(39114, bool(void*, Actor* apActor, uint64_t aUnk1));
ENGINE_SIGNATURE(39515, void*(void*, Actor*, Actor*));
ENGINE_SIGNATURE(39643, uint64_t(void*, DialogueItem* apVoice, Actor* apTalkingActor, Actor* apTalkedToActor, bool aUnk)); // DialogueResponse::Process
ENGINE_SIGNATURE(39731, void*(void** appSlot, void* apCallback)); // coop_AssignMiddleCallback
ENGINE_SIGNATURE(39732, void*(void** appSlot, void* apCallback));
ENGINE_SIGNATURE(39769, void(EventDispatcher<TESPackageEvent>*, const TESPackageEvent*));
ENGINE_SIGNATURE(40501, bool()); // IsInGodMode
ENGINE_SIGNATURE(41337, float(ProcessLists*)); // ProcessLists::GetSystemTimeClock
ENGINE_SIGNATURE(41338, int(ProcessLists*, float)); // ProcessLists::SetSystemTimeClock
ENGINE_SIGNATURE(41340, void(ProcessLists*, Actor*, bool)); // ProcessLists::StopCombatAndAlarmOnActor
ENGINE_SIGNATURE(41354, bool(ProcessLists*, TESObjectREFR*, TESObjectREFR*, Actor*, uint32_t, int32_t, int32_t)); // ProcessLists::HasKnownCrime
ENGINE_SIGNATURE(41382, uint32_t*(ProcessLists*, uint32_t*, TESObjectREFR*)); // FindHighOwnerOf
ENGINE_SIGNATURE(41386, void(ProcessLists*, BSTempEffect*)); // AddTempEffect, before the task queue
ENGINE_SIGNATURE(41395, void(ProcessLists*, TESObjectREFR*, TESForm*));
ENGINE_SIGNATURE(41396, void(ProcessLists*, TESObjectREFR*, TESForm*));
ENGINE_SIGNATURE(41402, bool(ProcessLists*, void*)); // ProcessLists::AreHostileActorsNear
ENGINE_SIGNATURE(41408, int32_t(ProcessLists*, Actor*, uint32_t&)); // ProcessLists::RequestHighestDetectionLevelAgainstActor
ENGINE_SIGNATURE(42824, bool(void*, Actor*)); // RightHandWeaponDrawHandler::Process_Origin
ENGINE_SIGNATURE(42838, bool(void*, Actor*)); // KillActorHandler::Handle
ENGINE_SIGNATURE(43571, void(AnimationObjects::Singleton*, const uint32_t*, TESForm*)); // AnimationObjects::Load
ENGINE_SIGNATURE(43572, void(AnimationObjects::Singleton*, const uint32_t*, TESForm*)); // AnimationObjects::Draw
ENGINE_SIGNATURE(43577, void(AnimationObjects::Singleton*, const uint32_t*, const BSFixedString*)); // AnimationObjects::OnUnloadEvent
ENGINE_SIGNATURE(51141, bool(void*, ExtraContainerChanges::Entry*, uint32_t, bool)); // ContainerMenu__TransferItem
ENGINE_SIGNATURE(52118, uint64_t(void*, void*, void*, void*)); // NewGame_Enter
ENGINE_SIGNATURE(52284, void(void* apMenu, MessageBoxData* apData));
ENGINE_SIGNATURE(52415, void(void*, const char*)); // RaceSexMenu::ChangeName
ENGINE_SIGNATURE(52853, uint64_t(const char* acpSpeakerName));
ENGINE_SIGNATURE(52857, void(bool aNewList));
ENGINE_SIGNATURE(52858, void());
ENGINE_SIGNATURE(52917, bool(void*, CharacterRows*)); // UISaveLoadManager__PushCharacterRows
ENGINE_SIGNATURE(52933, void(const char* acpText, const char* acpSound, bool aQueue)); // SendHUDMessage::ShowHUDMessage
ENGINE_SIGNATURE(53290, void(void*)); // FadeThenMainMenuCallback::Func1_53290
ENGINE_SIGNATURE(53999, uint32_t(void*, const TESTrapHitEvent*, void*)); // BSTEventSink_TESTrapHitEvent_::Handle
ENGINE_SIGNATURE(54425, void(void*, void* apSink));
ENGINE_SIGNATURE(54522, void(void*, void* apSink));
ENGINE_SIGNATURE(54655, void(void*, uint32_t, Actor*, TESForm*)); // papyrus::Actor::AttachAshPile
ENGINE_SIGNATURE(54661, void(void*, uint32_t, Actor*, TESForm*, bool, bool)); // papyrus::Actor::EquipItem
ENGINE_SIGNATURE(54735, void(BSScript::IVirtualMachine*, uint32_t aStack, Actor*)); // papyrus::Actor::RemoveFromAllFactions
ENGINE_SIGNATURE(55490, void()); // papyrus::Game::QuitToMainMenu
ENGINE_SIGNATURE(55576, void(void*, uint32_t, void*, bool, bool, bool)); // papyrus::Game::SetInChargen
ENGINE_SIGNATURE(55580, void()); // papyrus::Game::ShowRaceMenu
ENGINE_SIGNATURE(55646, void(void*)); // SkyrimScript::FadeThenMainMenuCallback::Func1_55646
ENGINE_SIGNATURE(55923, void(void*, uint32_t, TESGlobal*, float)); // papyrus::GlobalVariable::SetValue
ENGINE_SIGNATURE(56205, bool(void*, uint32_t auiStackID, TESObjectREFR* apSelf, BSFixedString* apEventName)); // papyrus::ObjectReference::PlayAnimation
ENGINE_SIGNATURE(56206, bool(void*, uint32_t auiStackID, TESObjectREFR* apSelf, BSFixedString* apAnimation, BSFixedString* apEventName)); // papyrus::ObjectReference::PlayAnimationAndWait
ENGINE_SIGNATURE(57048, int32_t(void*, NodeMemory::ArrayView*, int32_t, int32_t)); // coop_hkArrayUtil_reserve
ENGINE_SIGNATURE(58372, void(void*, hkbBehaviorGraphInternalState*)); // coop_hkbBehaviorGraph_getInternalState
ENGINE_SIGNATURE(58373, void(void*, hkEventContext*, const hkbBehaviorGraphInternalState*)); // coop_hkbBehaviorGraph_setInternalState
ENGINE_SIGNATURE(68007, void(BSXAudio2GameSound*, const NiPoint3*)); // BSXAudio2GameSound::SetEmitterPositionImpl
ENGINE_SIGNATURE(68109, void(void*)); // ScrapArray::Free
ENGINE_SIGNATURE(68115, void*(GameHeap*, size_t aSize, size_t aAlignment, bool aAligned)); // MemoryManager::Allocate
ENGINE_SIGNATURE(68116, void*(GameHeap*, void* apOld, size_t aSize, uint32_t aAlignment, bool aAligned)); // MemoryManager::Reallocate
ENGINE_SIGNATURE(68117, void(GameHeap*, void* apPtr, bool aAligned)); // MemoryManager::Deallocate
ENGINE_SIGNATURE(68220, uint32_t(uint32_t&, uint32_t)); // CalculateCRC32_32
ENGINE_SIGNATURE(68221, uint32_t(uint32_t&, const char*)); // CalculateCRC32_64
ENGINE_SIGNATURE(68233, void(BSReadWriteLock*)); // BSReadWriteLock::LockForRead
ENGINE_SIGNATURE(68234, void(BSReadWriteLock*)); // BSReadWriteLock::LockForWrite
ENGINE_SIGNATURE(68239, void(BSReadWriteLock*)); // BSReadWriteLock::UnlockForRead
ENGINE_SIGNATURE(68240, void(BSReadWriteLock*)); // BSReadWriteLock::UnlockForWrite
ENGINE_SIGNATURE(68245, void(BSTimer*, float aMultiplier, bool aArg2)); // BSTimer::SetGlobalTimeMultiplier
ENGINE_SIGNATURE(68261, void(BSThread*, int, const char*)); // BSThread::sub_68261
ENGINE_SIGNATURE(68542, void(void*, InputEvent*)); // ControlMap::MapUserEvents
ENGINE_SIGNATURE(68617, void(BSInputDeviceManager*, float)); // BSInputDeviceManager::PollInputDevices
ENGINE_SIGNATURE(68655, void(void*, InputEvent* const*)); // BSTEventSource_InputEvent__SendEvent
ENGINE_SIGNATURE(70640, bool(float*, const NiRect<float>*, const NiPoint3*, float*, float*, float*, float)); // WorldPtToScreenPt3_Internal
ENGINE_SIGNATURE(76117, void(BSPortalGraphEntry*)); // ClearRooms
ENGINE_SIGNATURE(76119, void(BSPortalGraphEntry*)); // BSPortalGraphEntry::ClearVisibility
ENGINE_SIGNATURE(76120, void(BSPortalGraphEntry*, void*)); // Replace graph and release the old root
ENGINE_SIGNATURE(77850, void(float aSeconds, bool aComplex, bool aVats));
ENGINE_SIGNATURE(90396, bool(void*, PathingRequest**, BSPathingSolution**)); // Pathing::BuildPathNow
ENGINE_SIGNATURE(104184, void(BSScript::ObjectBindPolicy*, BSScript::Object**, uint64_t aHandle)); // ObjectBindPolicy::BindObject
ENGINE_SIGNATURE(104247, uint64_t(BSScript::Object*)); // Object::GetHandle
ENGINE_SIGNATURE(104253, uint32_t(BSScript::Object*)); // Object::DecRef
ENGINE_SIGNATURE(104480, void*(BSScript::Stack*)); // Stack::Dtor
ENGINE_SIGNATURE(104483, uint32_t(BSScript::Stack*, BSScript::StackFrame*)); // VMArgList::GetOffset
ENGINE_SIGNATURE(104484, BSScript::Variable*(BSScript::Stack*, BSScript::StackFrame*, uint32_t aIndex, uint32_t aPageHint)); // Stack::GetStackFrameVariable
ENGINE_SIGNATURE(104943, void*(void*, int32_t, void*, const BSFixedString*, const BSScript::Variable*, const BSScript::Arguments*));
ENGINE_SIGNATURE(105032, void*(void*, uint32_t)); // RawFuncCallQuery scalar deleting destructor
ENGINE_SIGNATURE(106385, void(ShadowSceneNode*, void* apPortalGraph)); // ShadowSceneNode::SetPortalGraph
ENGINE_SIGNATURE(109353, void*(void* apUtility, BGSSaveLoadFile** appFile, void* apRequest)); // BSWin32SaveDataSystemUtility__WriteSaveFile
ENGINE_SIGNATURE(442672, void(const char*));
ENGINE_SIGNATURE(442673, void()); // Console::RunQueuedCommands
