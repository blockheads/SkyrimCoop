#pragma once

// Forms: the engine functions we call or hook, one signature per Address Library ID (EngineFunction.h).
// Generated once from the code, then edited by hand: each ID lives here only.
#include <EngineFunction.h>

#include <Forms/TESTopicInfo.h>
#include <Primitives.h>

struct Actor;
struct BGSBaseAlias;
struct BGSDestructibleObjectForm;
struct BGSHeadPart;
struct BGSLocation;
struct BSString;
struct ConditionCheckParams;
struct PackageContext;
struct PackageTarget;
struct Script;
struct ScriptFunction;
struct TESAIForm;
struct TESActorBase;
struct TESCondition;
struct TESConditionItem;
struct TESContainer;
struct TESFaction;
struct TESForm;
struct TESGlobal;
struct TESNPC;
struct TESObjectREFR;
struct TESPackage;
struct TESQuest;
struct TESTexture;
struct TESTopic;
struct TESTopicInfo;

ENGINE_SIGNATURE(14152, BGSDestructibleObjectForm*(TESForm*)); // TESBoundObject::GetDestructibleForm
ENGINE_SIGNATURE(14258, void*(TESForm*)); // TESForm::GetKeywordForm
ENGINE_SIGNATURE(14375, TESNPC*(TESNPC*, TESNPC*));
ENGINE_SIGNATURE(14457, uint8_t(const TESAIForm*)); // TESAIForm::sub_14457
ENGINE_SIGNATURE(14529, int64_t(const TESContainer*, TESForm* apItem)); // TESContainer::GetItemCount
ENGINE_SIGNATURE(14607, bool(TESForm*, uint32_t)); // TESForm::AddChange
ENGINE_SIGNATURE(14608, uint64_t(TESForm*, uint32_t)); // Character::sub_14608
ENGINE_SIGNATURE(14639, void(TESForm*, bool)); // TESForm::SetPlayerKnows
ENGINE_SIGNATURE(14640, bool(TESForm*, bool));
ENGINE_SIGNATURE(14649, bool(TESForm*, bool)); // TESForm__SetDestroyed
ENGINE_SIGNATURE(14953, TESTexture*(TESTexture*));
ENGINE_SIGNATURE(19812, TESForm*(TESForm*)); // TESObjectREFR::GetCurrentLocation
ENGINE_SIGNATURE(21963, ScriptFunction*(uint32_t)); // Script::LookupFunction
ENGINE_SIGNATURE(23605, bool(const TESForm*, const TESForm*)); // BGSEquipSlot::Covers
ENGINE_SIGNATURE(24075, void*(TESForm*, TESForm*, int32_t));
ENGINE_SIGNATURE(24385, bool(TESActorBase*, uint32_t)); // TESActorBase::AddChange
ENGINE_SIGNATURE(24495, void(TESFaction*)); // Restock the vendor chest when due
ENGINE_SIGNATURE(24504, bool(TESFaction*)); // TESFaction::IsPlayerEnemy can expire the flag
ENGINE_SIGNATURE(24505, void(TESFaction*, bool)); // TESFaction::SetPlayerEnemy
ENGINE_SIGNATURE(24715, bool(TESForm*, TESObjectREFR* apTarget, TESObjectREFR* apActivator, uint8_t aUnk1, TESForm* apObject, int32_t aCount)); // TESNPC::Activate
ENGINE_SIGNATURE(24716, bool(TESNPC*, TESObjectREFR* apTarget, BSString* apText)); // TESNPC::GetActivateText
ENGINE_SIGNATURE(24790, bool(TESNPC*)); // TESNPC::HasOverlays
ENGINE_SIGNATURE(24791, BGSHeadPart**(TESNPC*)); // TESNPC::GetBaseOverlays
ENGINE_SIGNATURE(24792, uint32_t(TESNPC*)); // TESNPC::GetNumBaseOverlays
ENGINE_SIGNATURE(24988, void(TESQuest*, bool)); // TESQuest::SetFailed
ENGINE_SIGNATURE(24991, void(TESQuest*, bool)); // TESQuest::sub_24991
ENGINE_SIGNATURE(25000, void(TESQuest*)); // execute startup stages
ENGINE_SIGNATURE(25001, void(TESQuest*)); // execute shutdown stages
ENGINE_SIGNATURE(25003, bool(TESQuest*, bool*, bool)); // TESQuest::EnsureQuestStarted
ENGINE_SIGNATURE(25004, bool(TESQuest*, uint16_t)); // TESQuest::SetStage
ENGINE_SIGNATURE(25014, void(TESQuest*)); // TESQuest::Reset
ENGINE_SIGNATURE(25015, void(TESQuest*)); // begin scenes on quest start
ENGINE_SIGNATURE(25037, bool(TESQuest*, TESGlobal*)); // TESQuest::UpdateCurrentInstanceGlobal
ENGINE_SIGNATURE(25098, void(TESQuest*)); // a new start's text instance
ENGINE_SIGNATURE(25042, BGSBaseAlias*(TESQuest*, uint32_t)); // TESQuest::GetRefAlias
ENGINE_SIGNATURE(25048, bool(TESQuest*, void*, void*, bool*)); // TESQuest::FillAliases
ENGINE_SIGNATURE(25049, void(TESQuest*)); // clear all aliases on stop
ENGINE_SIGNATURE(25051, void(TESQuest*, BGSBaseAlias*)); // TESQuest::ClearRefAlias
ENGINE_SIGNATURE(25052, void(TESQuest*, uint32_t, TESObjectREFR*)); // TESQuest::ForceRefIntoAlias
ENGINE_SIGNATURE(25053, void(TESQuest*, BGSBaseAlias*)); // TESQuest::ClearLocationAlias
ENGINE_SIGNATURE(25054, void(TESQuest*, uint32_t, BGSLocation*)); // TESQuest::ForceLocationIntoAlias
ENGINE_SIGNATURE(25066, BSPointerHandle<TESObjectREFR>*(TESQuest*, BSPointerHandle<TESObjectREFR>*, uint32_t)); // TESQuest::sub_25066
ENGINE_SIGNATURE(25067, BGSLocation*(TESQuest*, uint32_t)); // TESQuest::GetAliasedLocation
ENGINE_SIGNATURE(25086, bool(TESQuest*)); // TESQuest::sub_25086
ENGINE_SIGNATURE(25160, uint32_t(void*, TESObjectREFR*)); // BGSRefAlias conditional fill candidate visitor (1 continue, 0 timeout)
ENGINE_SIGNATURE(25615, bool(TESTopicInfo*, bool* apDeferred, TESObjectREFR* apSpeaker, TESObjectREFR* apPlayer)); // TESTopicInfo::Passes: say-once, its quest's dialogue conditions, its own
ENGINE_SIGNATURE(25544, TESTopicInfo*(TESTopic*, bool* apOut, TESObjectREFR* apSpeaker, TESObjectREFR* apPlayer, bool aUnk, TESTopicInfo* apParentInfo, void* apHistory)); // TESTopic::sub_25544
ENGINE_SIGNATURE(25587, void(TESTopicInfo::ResponseData** appList));
ENGINE_SIGNATURE(25616, uint64_t(TESTopicInfo*, int32_t aStage, uint32_t* apSpeakerHandle, bool aAnySpeaker)); // TESTopicInfo::sub_25616
ENGINE_SIGNATURE(25626, TESTopicInfo::ResponseData**(TESTopicInfo* apInfo, TESTopicInfo::ResponseData** appList)); // TESTopicInfo::GetResponseList
ENGINE_SIGNATURE(29496, TESPackage*(uint8_t)); // TESPackage::CreatePackage
ENGINE_SIGNATURE(29582, void(TESPackage*, TESObjectREFR*)); // TESPackage::FillProcedureType
ENGINE_SIGNATURE(28622, char(void*, void*)); // Follow procedure start
ENGINE_SIGNATURE(29846, uint32_t*(PackageTarget*, uint32_t*, PackageContext*));
ENGINE_SIGNATURE(29924, bool(const TESConditionItem*, ConditionCheckParams& aParams)); // TESConditionItem::IsTrue
ENGINE_SIGNATURE(418622, void(TESNPC*, Actor*, bool, bool, bool, bool)); // TESNPC::ResetWornToOutfit
ENGINE_SIGNATURE(441582, void(Script*, void* apCompiler, uint32_t aCompilerName, void* apTarget)); // Script::CompileAndRun_Impl
