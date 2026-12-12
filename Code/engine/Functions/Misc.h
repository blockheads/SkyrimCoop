#pragma once

// Misc: the engine functions we call or hook, one signature per Address Library ID (EngineFunction.h).
// Generated once from the code, then edited by hand: each ID lives here only.
#include <EngineFunction.h>

#include <Misc/BSScript.h>
#include <Misc/MenuTopicManager.h>

struct Actor;
struct BGSStoryEvent;
struct BGSStoryEventManager;
struct BSFixedString;
struct BSString;
struct BSUIMessageData;
namespace GuestScripts
{
struct DelayFunctor;
}
struct Lock;
struct MenuOpenCloseEvent;
struct MenuTopicManager;
struct NativeFunction;
struct NiAVObject;
struct NiRenderedTexture;
struct SkyrimVM;
struct SubtitleManager;
struct TESForm;
struct TESObjectREFR;
struct TESQuest;
struct TESQuestStageEvent;
struct TESTopic;
struct TESTopicInfo;
struct TaskQueueInterface;

ENGINE_SIGNATURE(12401, void(Lock*, bool));
ENGINE_SIGNATURE(22790, BGSStoryEventManager*()); // BGSStoryEventManager::GetSingleton
ENGINE_SIGNATURE(32330, BGSStoryEvent*(BGSStoryEvent*, uint32_t, const void*));
ENGINE_SIGNATURE(32359, uint32_t(BGSStoryEventManager*, uint32_t, const void*)); // BGSStoryEventManager::AddEvent_Impl
ENGINE_SIGNATURE(32372, uint64_t(void* apThis, const BGSStoryEvent* apEvent, void* apTimer, bool* apTimedOut, bool* apUnk, bool* apUnk2, void* apStartQuests)); // BGSStoryManager::ProcessEvent
ENGINE_SIGNATURE(32374, void(void*, int32_t, const uint32_t*, TESForm*, TESForm*, bool, float, float)); // BGSStoryManager::sub_32374
ENGINE_SIGNATURE(32485, void(void*, TESQuest*)); // BGSStoryTeller::BeginStartUpQuest
ENGINE_SIGNATURE(32486, void(void*, TESQuest*)); // BGSStoryTeller::BeginShutDownQuest
ENGINE_SIGNATURE(35254, MenuTopicManager::Dialogue*(MenuTopicManager::Dialogue*, TESQuest*, TESTopic*, TESTopicInfo*, TESObjectREFR*, bool));
ENGINE_SIGNATURE(35267, bool(MenuTopicManager*, bool aSkipHidden)); // MenuTopicManager::FirstOption
ENGINE_SIGNATURE(35269, void(MenuTopicManager*, uint32_t aIndex)); // MenuTopicManager::SelectDialogue
ENGINE_SIGNATURE(35272, uint32_t(MenuTopicManager*, const MenuOpenCloseEvent* apEvent, void* apSource)); // MenuTopicManager::Handle
ENGINE_SIGNATURE(35274, void(MenuTopicManager*)); // MenuTopicManager::Clear
ENGINE_SIGNATURE(35283, void(MenuTopicManager*, bool aUnk1, bool aUnk2)); // MenuTopicManager::SaySelected
ENGINE_SIGNATURE(35287, uint64_t(MenuTopicManager*)); // MenuTopicManager::BuildList
ENGINE_SIGNATURE(35290, void(MenuTopicManager*)); // MenuTopicManager::SkipLine
ENGINE_SIGNATURE(35303, MenuTopicManager::Dialogue*(MenuTopicManager*, TESTopic*, void* apPrevious, bool aFront));
ENGINE_SIGNATURE(35319, MenuTopicManager::Dialogue*(MenuTopicManager::Dialogue*, bool));
ENGINE_SIGNATURE(35855, BSUIMessageData*(const BSFixedString* apType)); // CreateUIMessageData
ENGINE_SIGNATURE(36922, void(void*, NiAVObject*, void* apWorld, int32_t)); // TaskQueueInterface::QueueAddToWorld
ENGINE_SIGNATURE(36924, void(TaskQueueInterface*, NiAVObject*)); // TaskQueueInterface::QueueRemoveFromWorld
ENGINE_SIGNATURE(36925, void(void*, NiAVObject*, uint32_t, bool)); // TaskQueueInterface::QueueSetMotionType
ENGINE_SIGNATURE(36929, void(void*, NiAVObject*, uint32_t, uint32_t)); // TaskQueueInterface::QueueSetCollisionLayerAndGroup
ENGINE_SIGNATURE(39033, bool()); // TaskQueueInterface::ShouldUseTaskQueue
ENGINE_SIGNATURE(43621, void*(BSFixedString*, Actor*, uint32_t, uint32_t, void*, void*, bool));
ENGINE_SIGNATURE(43622, void*(BSFixedString*, Actor*, uint32_t, uint32_t, void*, void*, void*, bool)); // coop_LoadEventClipsQueued
ENGINE_SIGNATURE(43624, void*(BSFixedString*, void*, uint32_t, uint32_t, void*, void*, void*, bool)); // coop_LoadEventClipsForManager
ENGINE_SIGNATURE(52626, void(SubtitleManager*, TESObjectREFR* apSpeaker, const char* apSubtitleText, bool aForceDisplay));
ENGINE_SIGNATURE(53429, bool(void*, uint32_t, uint32_t, uint32_t, void*, void*)); // SkyrimVM::FindQuestFragment
ENGINE_SIGNATURE(53915, bool(BSScript::IFunctionArguments::Statement*, uint32_t aCount)); // Output::Resize
ENGINE_SIGNATURE(53926, int(SkyrimVM*, float)); // SkyrimVM::ProcessRegisteredUpdates
ENGINE_SIGNATURE(53954, bool(void*, GuestScripts::DelayFunctor**)); // SkyrimVM::QueueDelayFunctor
ENGINE_SIGNATURE(53955, bool(void*, GuestScripts::DelayFunctor**)); // SkyrimVM::QueuePostRenderCall
ENGINE_SIGNATURE(53987, uint32_t(void*, const TESQuestStageEvent*, void*)); // SkyrimVM::ProcessQuestStageEvent
ENGINE_SIGNATURE(54037, uint64_t(SkyrimVM*)); // SkyrimVM::UpdateLOSRegistrations
ENGINE_SIGNATURE(54698, bool(BSScript::IVirtualMachine*, uint32_t, Actor*, TESObjectREFR*)); // papyrus::Actor::HasLOS
ENGINE_SIGNATURE(55510, void(BSScript::Variable*, Actor*, BSScript::IVirtualMachine*));
ENGINE_SIGNATURE(55618, bool(BSScript::IFunction*, BSScript::Variable*, BSScript::IVirtualMachine*, uint32_t, BSScript::Variable*, BSScript::StackFrame*)); // BSScript::NativeFunction0_BSScript::StaticFunctionTag_Actor__::MarshallAndDispatch
ENGINE_SIGNATURE(69161, void(BSFixedString*, const char*)); // BSFixedString::ctor8
ENGINE_SIGNATURE(69165, void(BSFixedString*, const char*)); // Ref::Set
ENGINE_SIGNATURE(69192, void(BSFixedString*)); // Entry::release8
ENGINE_SIGNATURE(70717, NiRenderedTexture*(BSFixedString& aName)); // CreateSourceTexture
ENGINE_SIGNATURE(104296, void(BSScript::Variable*)); // ArrayData::Destroy
ENGINE_SIGNATURE(104297, void(BSScript::Variable*, const BSScript::Variable*)); // ArrayData::Set
ENGINE_SIGNATURE(104651, BSScript::CallResult(BSScript::IFunction*, BSScript::Stack**, void*, BSScript::IVirtualMachine*, bool)); // NativeFunctionBase::Call
ENGINE_SIGNATURE(104788, void(BSScript::IVirtualMachine*, NativeFunction*)); // BSScript::Internal::VirtualMachine::BindNativeMethod
ENGINE_SIGNATURE(104800, void(void*, uint64_t, const BSFixedString&, void*)); // BSScript::Internal::VirtualMachine::SendEvent
ENGINE_SIGNATURE(104807, void(BSScript::IVirtualMachine*, uint32_t aStackId, const BSScript::Variable& acValue)); // BSScript::Internal::VirtualMachine::Func43_104807
ENGINE_SIGNATURE(104848, bool(void*, BSScript::Stack*, void**)); // BSScript::Internal::VirtualMachine::sub_104848
ENGINE_SIGNATURE(104851, void(BSScript::VirtualMachine*, uint32_t));
ENGINE_SIGNATURE(105220, int64_t(BSScript::CodeTasklet*, BSScript::Variable*, BSScript::Variable*));
ENGINE_SIGNATURE(105466, BSScript::CallResult(BSScript::IFunction*, BSScript::Stack**, void*, BSScript::IVirtualMachine*, bool)); // BSScript::Internal::ScriptFunction::Call
ENGINE_SIGNATURE(439876, bool(BSString*, const char*, uint32_t)); // BSString::Set
ENGINE_SIGNATURE(24011, void(void* apAlias, const uint32_t* apHandle));
ENGINE_SIGNATURE(24012, void(void* apAlias, const uint32_t* apHandle));
ENGINE_SIGNATURE(42678, void*(void*, Actor*, TESForm*, uint32_t)); // TESPackage::sub_42678
