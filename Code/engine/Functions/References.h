#pragma once

// References: the engine functions we call or hook, one signature per Address Library ID (EngineFunction.h).
// Generated once from the code, then edited by hand: each ID lives here only.
#include <EngineFunction.h>

#include <ExtraData/ExtraContainerChanges.h>
#include <ExtraData/ExtraData.h>
#include <ExtraData/ExtraSoul.h>
#include <Primitives.h>
#include <Projectiles/Projectile.h>
#include <TESObjectREFR.h>

struct bhkNiCollisionObject;

struct Actor;
struct BSAnimationGraphManager;
struct AlchemyItem;
struct BGSEncounterZone;
struct EnchantmentItem;
struct BGSBaseAlias;
struct ExtraAliasInstanceArray;
struct ExtraDataList;
struct ExtraTextDisplayData;
struct HitData;
struct Lock;
struct MapMarkerData;
struct ModManager;
struct NiAVObject;
struct NiControllerSequence;
struct NiPoint3;
struct Projectile;
struct QueuedReference;
struct RefrInteraction;
struct TES;
struct TESBoundObject;
struct TESContainer;
struct PackageLocation;
struct TESForm;
struct TESObjectCELL;
struct TESObjectREFR;
struct TESRegion;
struct TESWorldSpace;

ENGINE_SIGNATURE(11609, void(ExtraDataList*, TESForm*)); // ExtraDataList::SetOwnerForm
ENGINE_SIGNATURE(11616, void(ExtraDataList*, float aHealth));
ENGINE_SIGNATURE(11617, void(ExtraDataList*, uint16_t aCount)); // ExtraDataList::SetCount
ENGINE_SIGNATURE(11619, void(ExtraDataList*, float aCharge)); // ExtraDataList::SetCharge
ENGINE_SIGNATURE(11620, void(ExtraDataList*, SOUL_LEVEL aSoulLevel)); // ExtraDataList::SetSoul
ENGINE_SIGNATURE(11664, void(ExtraDataList*, int8_t)); // ExtraDataList::SetHotkey
ENGINE_SIGNATURE(11682, uint32_t*(const ExtraDataList*, uint32_t* apResult)); // ExtraDataList::GetOriginalReferenceHandle
ENGINE_SIGNATURE(11806, void(ExtraDataList*, uint32_t));
ENGINE_SIGNATURE(11810, TESForm*(const ExtraDataList*)); // ExtraDataList::GetLeveledNPC
ENGINE_SIGNATURE(11822, void(ExtraDataList*, AlchemyItem* apItem, uint32_t aCount));
ENGINE_SIGNATURE(12047, void(ExtraDataList*, void* apAlias)); // ExtraDataList__RemoveAliasInstance
ENGINE_SIGNATURE(12052, bool(ExtraDataList*)); // ExtraDataList::HasQuestObjectAlias
ENGINE_SIGNATURE(12060, void(ExtraDataList*, EnchantmentItem* apItem, uint16_t aCharge, bool aRemoveOnUnequip)); // ExtraDataList::SetEnchantment
ENGINE_SIGNATURE(12074, void(ExtraDataList*, RefrInteraction**)); // ExtraDataList::SetInteractionData
ENGINE_SIGNATURE(12331, bool(uint32_t&, TESObjectREFR*&)); // LookupREFRByHandle
ENGINE_SIGNATURE(12354, void(ExtraDataList*, ExtraDataType)); // ExtraDataList::RemoveByType
ENGINE_SIGNATURE(12952, bool(const MapMarkerData*)); // MapMarkerData::IsVisible
ENGINE_SIGNATURE(12953, void(MapMarkerData*, bool)); // MapMarkerData::SetVisible
ENGINE_SIGNATURE(12954, bool(const MapMarkerData*)); // MapMarkerData::CanTravelTo
ENGINE_SIGNATURE(12955, void(MapMarkerData*, bool)); // MapMarkerData::SetCanTravelTo
ENGINE_SIGNATURE(12719, void(ExtraAliasInstanceArray*, void*)); // ExtraAliasInstanceArray::sub_12719
ENGINE_SIGNATURE(12728, void(ExtraAliasInstanceArray*, void* apReference)); // ExtraAliasInstanceArray::FinishLoadGame
ENGINE_SIGNATURE(12769, void(ExtraTextDisplayData*)); // ExtraTextDisplayData::ClearCachedName
ENGINE_SIGNATURE(13022, uint64_t(QueuedReference*)); // QueuedReference::Finish
ENGINE_SIGNATURE(13023, uint64_t(QueuedReference*)); // QueuedReference::End
ENGINE_SIGNATURE(13057, void(void* apQueuedHandles, TESObjectREFR*, uint32_t aPriority, bool aNow)); // TESQueuedHandles::QueueReference
ENGINE_SIGNATURE(13308, bool(TES*, TESObjectCELL*, bool aAttachedOnly)); // TES::IsCellLoaded
ENGINE_SIGNATURE(13321, uint32_t(TES*, TESObjectCELL*, bool aFromCamera)); // TES::GetCellLoadPriority
ENGINE_SIGNATURE(13723, uint32_t&(ModManager*, uint32_t& aRefHandleOut, TESForm* apBaseForm, NiPoint3* apPosition, NiPoint3* apRotation, TESObjectCELL* apParentCell, TESWorldSpace* apWorldSpace, Actor* apActor, uintptr_t a9, uintptr_t a10, char aForcePersist, char a12)); // TESDataHandler::CreateReferenceAtLocation
ENGINE_SIGNATURE(14181, void(TESObjectREFR*)); // TESObjectREFR::ClearDestruction
ENGINE_SIGNATURE(14287, bool(TESObjectREFR*, bool, bool)); // BGSOpenCloseForm::SetOpenState
ENGINE_SIGNATURE(14297, void(TESObjectREFR*, void*, NiControllerSequence*, NiControllerSequence*, bool)); // TESObjectREFR::PlayAnimation_Impl
ENGINE_SIGNATURE(14647, void(TESObjectREFR*, bool)); // TESObjectREFR::SetHarvestedFlag
ENGINE_SIGNATURE(14865, void(TESObjectREFR*, NiAVObject*)); // UpdateHarvestModel
ENGINE_SIGNATURE(16038, bool(TESObjectREFR*, bool)); // TESObjectREFR::InitInventoryIfRequired
ENGINE_SIGNATURE(16039, ExtraContainerChanges::Data*(const TESObjectREFR*)); // TESObjectREFR::GetInventoryChanges
ENGINE_SIGNATURE(16040, ExtraContainerChanges::Data*(const TESObjectREFR*)); // TESObjectREFR::MakeInventoryChanges
ENGINE_SIGNATURE(17201, void(uint32_t& aHandle, TESObjectREFR*& apResult)); // BSPointerHandleManagerInterface::GetSmartPointer
ENGINE_SIGNATURE(17927, void(int64_t)); // TESObjectDOOR::OnPlayerTeleportDone (PLAYER_TARGET_LOC callback)
ENGINE_SIGNATURE(18908, bool(TESObjectCELL*, Actor*)); // TESObjectCELL::IsAllowedByOwner
ENGINE_SIGNATURE(18909, bool(TESObjectCELL*, Actor*)); // TESObjectCELL::IsTrespassing
ENGINE_SIGNATURE(18982, TESForm*(TESObjectCELL*)); // TESObjectCELL::GetOwner
ENGINE_SIGNATURE(18995, void*(TESObjectCELL*)); // TESObjectCELL::GetbhkWorld
ENGINE_SIGNATURE(19007, TESRegion*(TESObjectCELL*)); // TESObjectCELL__GetInteriorSkyRegion
ENGINE_SIGNATURE(19014, void(TESObjectCELL*, bool)); // TESObjectCELL::SetPublic
ENGINE_SIGNATURE(19015, void(TESObjectCELL*, bool)); // TESObjectCELL::SetOwnerDoorUnlocked
ENGINE_SIGNATURE(19017, void(TESObjectCELL*, bool)); // TESObjectCELL::SetWarnToLeave
ENGINE_SIGNATURE(19512, void(TESObjectREFR*)); // TESObjectREFR::AddLockChange
ENGINE_SIGNATURE(19514, bool(TESObjectREFR*, NiPoint3*, NiPoint3*, TESForm**, TESObjectCELL*)); // TESObjectREFR::GetEditorLocation
ENGINE_SIGNATURE(19516, bool(TESObjectREFR*, TESObjectCELL*, bool)); // Character::sub_19516
ENGINE_SIGNATURE(19526, void(TESObjectREFR*, float, bool)); // TESObjectREFR::DamageObject
ENGINE_SIGNATURE(19652, void(TESObjectREFR*, TESQuest*, BGSBaseAlias*, void* apInstancedPackages)); // TESObjectREFR__AddAliasInstance
ENGINE_SIGNATURE(19665, void(TESObjectREFR*, float)); // TESObjectREFR::SetScale
ENGINE_SIGNATURE(19689, BSPointerHandle<TESObjectREFR>*(TESObjectREFR*, BSPointerHandle<TESObjectREFR>* apResult, TESBoundObject* apItem, int32_t aCount, ITEM_REMOVE_REASON aReason, ExtraDataList* apExtraList, TESObjectREFR* apMoveToRef, const NiPoint3* apDropLoc, const NiPoint3* apRotate)); // TESObjectREFR::RemoveItem
ENGINE_SIGNATURE(19694, bool(TESObjectREFR*, TESBoundObject* apItem, uint32_t aCount, ExtraDataList* apList)); // TESObjectREFR__UnequipForRemoveNoProcess
ENGINE_SIGNATURE(19702, TESContainer*(const TESObjectREFR*)); // TESObjectREFR::GetContainer
ENGINE_SIGNATURE(19727, NiAVObject*(TESObjectREFR*, bool aBackground)); // TESObjectREFR::Load3D
ENGINE_SIGNATURE(19781, const char*(TESObjectREFR*)); // TESObjectREFR::GetDisplayFullName
ENGINE_SIGNATURE(19786, void(TESObjectREFR*, const NiPoint3&)); // TESObjectREFR::SetAngle
ENGINE_SIGNATURE(19787, void(TESObjectREFR*, float aAngle)); // TESObjectREFR::SetRotationX
ENGINE_SIGNATURE(19788, void(TESObjectREFR*, float aAngle)); // TESObjectREFR::SetRotationY
ENGINE_SIGNATURE(19789, void(TESObjectREFR*, float aAngle)); // TESObjectREFR::SetRotationZ
// The reference follows its collision node (78382's notify): aChanged 1 position, 2 rotation, 3 both. Ours: no community name.
ENGINE_SIGNATURE(19826, void(bhkNiCollisionObject*, uint32_t aChanged)); // TESObjectREFR__UpdateFromCollisionNode
ENGINE_SIGNATURE(19796, bool(TESObjectREFR*, TESObjectREFR* apActivator, uint8_t aUnk1, TESBoundObject* apObjectToGet, int32_t aCount, char aDefaultProcessing)); // TESObjectREFR::ActivateRef
ENGINE_SIGNATURE(19800, void(TESObjectREFR*, bool aResetInventory)); // TESObjectREFR::Enable
ENGINE_SIGNATURE(19801, void(TESObjectREFR*)); // TESObjectREFR::Disable
ENGINE_SIGNATURE(19846, BSPointerHandle<TESObjectREFR>(const TESObjectREFR*, BSPointerHandle<TESObjectREFR>* apResult)); // BSPointerHandleManagerInterface::GetHandleSafe
ENGINE_SIGNATURE(63372, bool(BSAnimationGraphManager*, const BSFixedString*)); // NotifyAttachedManagers
ENGINE_SIGNATURE(19872, bool(TESObjectREFR*, TESForm*, float, TESObjectREFR*, bool, bool, void*, bool)); // TESObjectREFR::ApplyEffectShader
ENGINE_SIGNATURE(20103, void(TESObjectREFR*)); // FinishLoad3DGraph, tail of PlayerCharacter::Resurrect
ENGINE_SIGNATURE(20122, void(TESObjectREFR*)); // TESObjectREFR::sub_20122: counts down the idles that wait to replay
ENGINE_SIGNATURE(20194, TESForm*(const TESObjectREFR*)); // TESObjectREFR::GetOwner
ENGINE_SIGNATURE(20198, void(TESObjectREFR*, TESForm*)); // TESObjectREFR::SetOwner
ENGINE_SIGNATURE(20203, BGSEncounterZone*(const TESObjectREFR*)); // TESObjectREFR::GetLocationEncounterZone
ENGINE_SIGNATURE(20205, uint16_t(const TESObjectREFR*, bool aAdjust)); // TESObjectREFR::GetCalcLevel
ENGINE_SIGNATURE(20210, bool(const TESObjectREFR*, const Actor*, bool, bool)); // TESObjectREFR::IsAnOwner
ENGINE_SIGNATURE(20219, MapMarkerData*(TESObjectREFR*)); // TESObjectREFR::GetMapMarkerData
ENGINE_SIGNATURE(20221, Lock*(TESObjectREFR*)); // TESObjectREFR::AddLock
ENGINE_SIGNATURE(20223, Lock*(const TESObjectREFR*)); // TESObjectREFR::GetLock
ENGINE_SIGNATURE(13641, TESObjectCELL*(TESWorldSpace*, int32_t aXCoordinate, int32_t aYCoordinate)); // TESWorldSpace::FindCellAt (ours)
ENGINE_SIGNATURE(20460, TESObjectCELL*(TESWorldSpace*, int32_t aXCoordinate, int32_t aYCoordinate)); // TESWorldSpace::sub_20460
ENGINE_SIGNATURE(20496, void(TESWorldSpace*, NiPoint3*, bool)); // TESWorldSpace::AdjustWorldMapPosition
ENGINE_SIGNATURE(20528, TESObjectCELL*(TESWorldSpace*)); // TESWorldSpace::GetPersistentCell
ENGINE_SIGNATURE(21493, bool(TESObjectREFR*, TESForm*, void*, double*)); // GameFunc::native::GetFactionRank
ENGINE_SIGNATURE(21576, bool(TESObjectREFR*, void*, void*, double*)); // GameFunc::native::IsInCombat
ENGINE_SIGNATURE(21679, bool(TESObjectREFR*, TESForm*, void*, double*)); // GameFunc::native::GetRelationshipRank
ENGINE_SIGNATURE(22053, void(TESObjectREFR*, char aAxis, float aValue)); // TESObjectREFR::SetPositionOnAxis
ENGINE_SIGNATURE(22054, void(TESObjectREFR*, char aAxis, float aValue)); // TESObjectREFR::SetRotation
ENGINE_SIGNATURE(22769, bool(TESObjectREFR*, TESForm*, float, TESObjectREFR*, bool, bool, void*, bool)); // TESObjectREFR::ApplyArtObject
ENGINE_SIGNATURE(37511, uintptr_t(TESObjectREFR*, TESObjectREFR*, uint32_t)); // TESObjectREFR::PayGoldToContainer
ENGINE_SIGNATURE(38586, uint64_t(TESObjectREFR*, HitData*)); // TESObjectREFR::sub_38586
ENGINE_SIGNATURE(40345, RefrInteraction*(void* apMemory, Actor* apRider, Actor* apMount)); // MountInteraction::MountInteraction
ENGINE_SIGNATURE(41532, void(RefrInteraction** appInteraction)); // RefrInteraction::Attach
ENGINE_SIGNATURE(41539, uint64_t(RefrInteraction*, bool)); // RefrInteraction::Detach
ENGINE_SIGNATURE(44108, BSPointerHandle<Projectile>*(BSPointerHandle<Projectile>*, Projectile::LaunchData& arData)); // Projectile::Launch
ENGINE_SIGNATURE(44204, bool(Projectile*, void*)); // Projectile::Func190_44204
ENGINE_SIGNATURE(47273, float(TESObjectREFR*, TESObjectREFR*, bool, TESObjectREFR*)); // TESObjectREFR::sub_47273
ENGINE_SIGNATURE(51140, void(TESObjectREFR*, int32_t)); // ContainerMenu::OpenMenu
ENGINE_SIGNATURE(51959, uintptr_t(TESObjectREFR*)); // LockpickingMenu::OpenMenu
ENGINE_SIGNATURE(52844, void(const BSPointerHandle<TESObjectREFR>*));
ENGINE_SIGNATURE(52849, void(TESObjectREFR*, TESForm*)); // SendInventoryUpdateMessage
ENGINE_SIGNATURE(56626, void(TESObjectREFR*, const uint32_t& acTargetHandle, TESObjectCELL* apCell, TESWorldSpace* apWorldSpace, const NiPoint3& acPosition, const NiPoint3& acRotation)); // TESObjectREFR::MoveTo_Impl
ENGINE_SIGNATURE(441528, bool(ModManager*, bool)); // TESDataHandler__IsGameModded
ENGINE_SIGNATURE(11573, void(ExtraDataList*, bool)); // ExtraDataList::dtor_impl
ENGINE_SIGNATURE(11635, void(ExtraDataList*, void*));
ENGINE_SIGNATURE(11723, void*(ExtraDataList*));
ENGINE_SIGNATURE(11726, GameList<void>*(ExtraDataList*)); // ExtraDataList::GetPlayerCrimeList
ENGINE_SIGNATURE(11942, void*(ExtraDataList*));
ENGINE_SIGNATURE(16045, uint32_t(TESObjectREFR*, ExtraContainerChanges::Entry*, int32_t, bool)); // TESObjectREFR::GetStealValue
ENGINE_SIGNATURE(18905, TESForm*(TESObjectCELL*)); // TESObjectCELL::GetLocation
ENGINE_SIGNATURE(29802, TESObjectREFR*(const PackageLocation*)); // its reference (type 0), else null. Ours: no community name.
ENGINE_SIGNATURE(29805, TESObjectCELL*(const PackageLocation*)); // its cell (type 1), else null. Ours: no community name.
