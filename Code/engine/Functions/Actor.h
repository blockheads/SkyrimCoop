#pragma once

// Actor: the engine functions we call or hook, one signature per Address Library ID (EngineFunction.h).
// Generated once from the code, then edited by hand: each ID lives here only.
#include <EngineFunction.h>

#include <Misc/BSScript.h>

struct AIProcess;
struct bhkCharacterController;
struct Actor;
struct ActivateHandler;
struct ButtonEvent;
struct PlayerControlsData;
struct ActorKnowledge;
struct ActorMagicCaster;
struct ActorMediator;
struct ActorPackage;
struct ActorState;
struct ActorValueOwner;
struct AnimationClipSet;
struct BGSPerk;
struct BGSPerkEntry;
struct BGSScene;
namespace CrimeEngine
{
struct ActorKnowledge;
struct Crime;
}
namespace CrimeEngine
{
struct DetectionState;
}
struct ExtraDataList;
struct HighProcessData;
struct MagicItem;
struct NiAVObject;
struct NiPoint3;
struct PathingRequest;
struct PlayerCharacter;
struct SpellItem;
struct TESActionData;
struct TESBoundObject;
struct TESFaction;
struct TESForm;
struct TESObjectCELL;
struct TESObjectREFR;
struct TESPackage;
struct TESRace;
struct TESTopicInfo;
struct TESWorldSpace;
struct TrapData;

ENGINE_SIGNATURE(19790, char(Actor*, NiPoint3& acPosition)); // TESObjectREFR::SetPosition
ENGINE_SIGNATURE(21622, bool(Actor*, TESForm* apPerk, void* apUnk1, double* afReturnValue)); // GameFunc::native::HasPerk
ENGINE_SIGNATURE(27284, float(ActorValueOwner*, uint32_t)); // ActorValueOwner::GetClampedActorValue
ENGINE_SIGNATURE(32803, int(void*, TESActionData*)); // BGSSynchronizedAnimationManager::StartPair
ENGINE_SIGNATURE(34140, void(ActorMagicCaster*, bool)); // ActorMagicCaster::InterruptCastImpl
ENGINE_SIGNATURE(34143, void(ActorMagicCaster*, float aDelta)); // ActorMagicCaster::Update
ENGINE_SIGNATURE(34144, void(ActorMagicCaster*, bool sbSuccess, int32_t auiTargetCount, MagicItem* apSpell)); // ActorMagicCaster::Func9_34144
ENGINE_SIGNATURE(34145, bool(ActorMagicCaster*, MagicItem* apSpell, bool abDualCast, float* apEffectStrength, uint32_t* apReason, bool abUseBaseValueForCost)); // ActorMagicCaster::Func10_34145
ENGINE_SIGNATURE(37169, void(Actor*)); // Actor::FinishSheathe
ENGINE_SIGNATURE(37198, void(Actor*)); // Actor::AddDeathItems
ENGINE_SIGNATURE(37200, bool(Actor*, bool aStart, bool aForceGreet, TESTopicInfo* apTopic)); // Actor::SetDialogueWithPlayer
ENGINE_SIGNATURE(37227, void(Actor*)); // Character::CalculateEssentialProtected
ENGINE_SIGNATURE(37229, bool(Actor*, Actor*)); // Actor::CanBeKilledBy
ENGINE_SIGNATURE(37243, bool(Actor*)); // Actor::IsInMidair
ENGINE_SIGNATURE(37247, BGSScene*(Actor*)); // Actor::GetCurrentScene
ENGINE_SIGNATURE(37258, uint8_t*(Actor*)); // Actor::GetCharacterController
ENGINE_SIGNATURE(37266, bool(Actor*)); // Actro::IsTalking
ENGINE_SIGNATURE(37273, void(Actor*)); // Actor::UpdateCombatSearchState
ENGINE_SIGNATURE(37308, void(Actor*)); // Actor::InitHavok
ENGINE_SIGNATURE(37313, void(Actor*, const NiPoint3&, float, float, TESObjectCELL*, TESWorldSpace*, bool)); // Actor::WarpTo_37313
ENGINE_SIGNATURE(37320, void(Actor*)); // Actor::DropHeldItemsOnDeath
ENGINE_SIGNATURE(37321, void(Actor*, bool)); // Actor::Resurrect
ENGINE_SIGNATURE(37322, void(Actor*, bool aLeveledOnly)); // Actor::ResetInventory
ENGINE_SIGNATURE(37334, uint16_t(const Actor*)); // Actor::GetLevel
ENGINE_SIGNATURE(37335, bool(Actor*, float aDamage, Actor* apHitter, bool aDontAdjustDifficulty)); // Actor::DoDamage
ENGINE_SIGNATURE(37347, void(Actor*, float aDelta)); // Character::UpdateAI
ENGINE_SIGNATURE(37352, void(Actor*)); // Character::UpdateCellAttachment
ENGINE_SIGNATURE(37356, void(Actor*, float aDelta)); // Actor::ApplyMovement
ENGINE_SIGNATURE(37379, uint32_t(Actor*, TESFaction*)); // Actor::GetCrimeGoldValue
ENGINE_SIGNATURE(37380, TESFaction*(const Actor*)); // Actor::GetCrimeFaction
ENGINE_SIGNATURE(37381, uint64_t(Actor*, TESFaction*)); // Character::SetCrimeFaction
ENGINE_SIGNATURE(37399, TESPackage*(const Actor*)); // Actor::GetCurrentPackage
ENGINE_SIGNATURE(37401, void(Actor*, bool aImmediate, bool aResetAI)); // Actor::EvaluatePackage
ENGINE_SIGNATURE(37402, void(Actor*)); // Actor::InitiateDoNothingPackage
ENGINE_SIGNATURE(37422, void(Actor*, TESObjectREFR*, TESForm*, int32_t, int32_t, TESForm*, bool)); // Actor::StealAlarm
ENGINE_SIGNATURE(37423, void(PlayerCharacter*, TESObjectREFR*, TESForm*, int32_t)); // Actor__PickpocketAlarm
ENGINE_SIGNATURE(37425, void(Actor*, Actor*, bool, uint32_t)); // Character::sub_37425
ENGINE_SIGNATURE(37426, void(Actor*, Actor*)); // Character::sub_37426
ENGINE_SIGNATURE(37427, void(Actor*, TESObjectREFR*, TESForm*, uint32_t)); // Actor::TrespassAlarm
ENGINE_SIGNATURE(37428, void(Actor*, Actor*)); // Character::sub_37428
ENGINE_SIGNATURE(37448, float(const Actor*, float, TESObjectCELL*)); // Actor::GetSubmergedLevel
ENGINE_SIGNATURE(37453, bool(Actor*)); // Actor::IsOverEncumbered
ENGINE_SIGNATURE(37469, bool(Actor*)); // Actor::CanTalkToPlayer
ENGINE_SIGNATURE(37474, void(Actor*, bool)); // Actor::EndInterruptPackage
ENGINE_SIGNATURE(37483, bool(Actor*, bool)); // Actor::IsDead
ENGINE_SIGNATURE(37488, void(Actor*, bool)); // Actor::SetRestrained
ENGINE_SIGNATURE(37490, void(Actor*, bool)); // Actor::SetReanimated
ENGINE_SIGNATURE(37491, bool(const Actor*)); // Actor::IsInRagdollState
ENGINE_SIGNATURE(37509, void(Actor*, TrapData&)); // Actor::DoTrap1
ENGINE_SIGNATURE(37521, void*(Actor*, TESObjectREFR* apObject, int32_t aCount, bool aUnk1, float aUnk2)); // Actor::PickUpObject
ENGINE_SIGNATURE(37525, void(Actor*, TESBoundObject* apItem, ExtraDataList* apExtraData, int32_t aCount, TESObjectREFR* apOldOwner)); // Actor::AddObjectToContainer
ENGINE_SIGNATURE(37383, void(Actor*)); // Actor::CalculateCurrentVendorFaction
ENGINE_SIGNATURE(37527, int32_t(const Actor*)); // Actor::GetGoldAmount
ENGINE_SIGNATURE(37534, bool(Actor*, Actor* apOther, int32_t aAggression, uint8_t aFlags)); // Actor__ShouldAttack
ENGINE_SIGNATURE(37537, bool(Actor*, Actor* apOther)); // Actor::IsHostileToActor
ENGINE_SIGNATURE(37541, bool(Actor*, void* apResponse, bool aUnused)); // Actor::UpdateInDialogue
ENGINE_SIGNATURE(37542, float(Actor*, const char* apName, uint32_t* a3, uint32_t a4, uint32_t a5, uint32_t a6, uint64_t a7, uint64_t a8, uint64_t a9, bool a10, uint64_t a11, bool a12, bool a13, bool a14)); // Actor::SpeakSound
ENGINE_SIGNATURE(37560, uint32_t*(Actor*, uint32_t*)); // Actor::GetCollisionFilterInfo
ENGINE_SIGNATURE(37570, void(Actor*, TESPackage* apPackage, bool aRunOnce, bool aCreated, bool aAllowFromFurniture)); // Actor::PutCreatedPackage
ENGINE_SIGNATURE(37577, bool(Actor*)); // Actor::IsFleeing
ENGINE_SIGNATURE(37612, void(Actor*, uint32_t));
ENGINE_SIGNATURE(37615, void(Actor*, uint32_t)); // Actor::SetCriticalStage
ENGINE_SIGNATURE(37666, int32_t(Actor*, Actor* apOther)); // Actor::GetFactionReaction
ENGINE_SIGNATURE(37667, int32_t(Actor*, Actor* apOther, bool aUnk)); // Actor__ComputeReaction
ENGINE_SIGNATURE(37671, uint32_t(Actor*)); // Actor::GetAggression
ENGINE_SIGNATURE(37677, void(Actor*, const TESFaction* apFaction, int8_t aRank)); // Actor::SetFactionRank
ENGINE_SIGNATURE(37679, void(Actor*, CrimeEngine::Crime*)); // Character__ReportCrimeAddBounty
ENGINE_SIGNATURE(37686, uint64_t(Actor*, TESFaction*, int8_t)); // Actor::AddToFaction
ENGINE_SIGNATURE(37688, uint64_t(Actor*, TESFaction*)); // Actor::RemoveFromFaction
ENGINE_SIGNATURE(37698, uint8_t(const Actor*, BGSPerk*)); // Actor::HasPerk
ENGINE_SIGNATURE(37703, void(Actor*)); // Actor::ApplyPerksFromBase
ENGINE_SIGNATURE(37710, void(Actor*, float, Actor*)); // Character::sub_37710
ENGINE_SIGNATURE(37711, void(Actor*, int32_t)); // Actor__SetActionValue
ENGINE_SIGNATURE(24917, bool(const Actor*)); // Actor::IsSneaking
ENGINE_SIGNATURE(37348, void(Actor*, float)); // Actor::Update
ENGINE_SIGNATURE(37717, void(Actor*, bool, bool));
ENGINE_SIGNATURE(39344, bool(const AIProcess*)); // IsDoingFavor
ENGINE_SIGNATURE(41076, uint32_t*(const PlayerCharacter*, uint32_t*)); // QLastRiddenMount
ENGINE_SIGNATURE(37752, void(Actor*, bool aForceEnd)); // Character::UpdateVoiceTimer
ENGINE_SIGNATURE(37757, void*(Actor*, Actor*)); // Actor__FindKnowledgeState
ENGINE_SIGNATURE(37758, CrimeEngine::DetectionState*(Actor*, Actor*, uint32_t)); // Actor__GetFreshDetectionStateOf
ENGINE_SIGNATURE(37768, uint32_t(Actor*, Actor*, float)); // Actor::CalculateLOS
ENGINE_SIGNATURE(37770, NiAVObject*(Actor*, const float*, float*, float)); // Actor::CalculateLOSToPoint
ENGINE_SIGNATURE(37771, float*(Actor*, float*, uint32_t)); // Actor::CalculateLOSLocation
ENGINE_SIGNATURE(37773, float(Actor*, const float*)); // Actor::GetAngleToPoint
ENGINE_SIGNATURE(37774, void(Actor*, Actor*, int32_t*, bool*, bool*, uint32_t*, float*, float*, float*, float*)); // Actor::CalculateDetection
ENGINE_SIGNATURE(37775, float(Actor*)); // Actor::GetLightLevel
ENGINE_SIGNATURE(37818, void(Actor*)); // Actor::StopMovement
ENGINE_SIGNATURE(37820, void(Actor*, PathingRequest**, const NiPoint3*, TESObjectCELL*, TESWorldSpace*, float, void*)); // Actor::FillPathToLocation
ENGINE_SIGNATURE(37851, bool(Actor*, float, float, float, NiPoint3*)); // Actor::GetPathLookPosition
ENGINE_SIGNATURE(37864, void(Actor*, TESObjectREFR* apTarget, int32_t, int32_t, uint8_t)); // Character::ActivateMount
ENGINE_SIGNATURE(37893, uint32_t(Actor*, TESObjectREFR*, float)); // Actor::RequestPathToReference
ENGINE_SIGNATURE(37896, void(Actor*, Actor*, float, bool, bool)); // Actor::KillImpl
ENGINE_SIGNATURE(37905, bool(Actor*, Actor* apMount)); // Actor::InitiateMountPackage
ENGINE_SIGNATURE(37919, bool(Actor*, TESObjectREFR*, bool)); // Character::CanHeadtrackTarget
ENGINE_SIGNATURE(37925, void(Actor*, TESRace*, bool)); // Actor::SwitchRace
ENGINE_SIGNATURE(38009, void(Actor*, float, NiAVObject*)); // Actor::ProcessTracking
ENGINE_SIGNATURE(38011, bool(Actor*)); // Character::ShouldRotateToTrack
ENGINE_SIGNATURE(38012, void(Actor*, TESObjectREFR*&)); // Character::PickAmbientHeadtrackTarget
ENGINE_SIGNATURE(38185, uint64_t(Actor**, uint64_t, void*)); // Actor::TakeImpactFromBody
ENGINE_SIGNATURE(38459, void(Actor*, int32_t aActorValue, float aDelta)); // Actor::RegenerateActorValue
ENGINE_SIGNATURE(38460, float(Actor*, uint32_t)); // Actor::GetActorValueRegenRate
ENGINE_SIGNATURE(38465, void(ActorValueOwner*, uint32_t, float)); // ActorValueOwner::SetBaseActorValue
ENGINE_SIGNATURE(38468, void(Actor*, int32_t aModifier, uint32_t aId, float aValue, Actor* apSource)); // Actor::SetActorValueModifiers
ENGINE_SIGNATURE(38469, float(const Actor*, uint32_t, uint32_t));
ENGINE_SIGNATURE(38470, void(Actor*, uint32_t, float, float, Actor*)); // Actor::SendActorValueUpdate
ENGINE_SIGNATURE(38505, void(Actor*, uint32_t aValue, float aOld, float aDelta, Actor* apCause));
ENGINE_SIGNATURE(38538, float(Actor*)); // Actor::GetAttackReach
ENGINE_SIGNATURE(38556, uint32_t(Actor*)); // Actor::GetCombatState
ENGINE_SIGNATURE(38559, bool(Actor*, Actor*)); // Actor::WouldAttackKill
ENGINE_SIGNATURE(38561, bool(Actor*, Actor* apTarget, void* apGroup)); // Actor::StartCombat
ENGINE_SIGNATURE(38563, bool(Actor*)); // Actor::EngagingInCombat
ENGINE_SIGNATURE(38565, void(Actor*)); // Actor::UpdateCombat
ENGINE_SIGNATURE(38566, void(Actor*)); // Actor::StopCombat
ENGINE_SIGNATURE(38606, void(Actor*, Actor*, float)); // Actor::HandleHealthDamage
ENGINE_SIGNATURE(38613, int64_t(Actor*, Actor*)); // Character::EnterKillMove
ENGINE_SIGNATURE(38614, void(Actor*)); // Character::EndKillMove
ENGINE_SIGNATURE(38615, bool(const Actor*)); // Actor::IsInKillMove
ENGINE_SIGNATURE(38616, void(Actor*, bool aScripted)); // Character::StartDeferredKill
ENGINE_SIGNATURE(38618, void(Actor*, bool aScripted)); // Actor::EndDeferredKill
ENGINE_SIGNATURE(38619, bool(const Actor*)); // Character::IsInDeferredKill
ENGINE_SIGNATURE(38626, void(Actor*, Actor*, uint64_t, uint32_t)); // fUnk_Attacked
ENGINE_SIGNATURE(38627, void(Actor* apAttacker, Actor* apTarget, void* apArrow, bool aLeftHand)); // DealDamage
ENGINE_SIGNATURE(38628, void*(void*)); // Actor::CalculateCurrentHitTargetForWeaponSwing
ENGINE_SIGNATURE(38696, void(Actor*)); // Actor::FinishDismount
ENGINE_SIGNATURE(38697, void(Actor*, bool)); // Actor::StopInteractingQuick
ENGINE_SIGNATURE(38705, bool(Actor*, uint32_t aMode)); // Actor::StopRidingQuick
ENGINE_SIGNATURE(38706, bool(Actor*, Actor*)); // Character::sub_38706
ENGINE_SIGNATURE(38708, uint32_t*(const Actor*, uint32_t* apHandle)); // Character::sub_38708
ENGINE_SIGNATURE(38716, bool(Actor*, SpellItem*)); // Actor::AddSpell
ENGINE_SIGNATURE(38717, bool(Actor*, MagicItem*)); // Actor::RemoveSpell
ENGINE_SIGNATURE(38738, void(Actor*, SpellItem*, float));
ENGINE_SIGNATURE(38753, void(Actor*, bool, bool, bool, bool)); // Actor::CastPermanentMagic
ENGINE_SIGNATURE(38757, void(Actor*, bool abRefund)); // Actor::InterruptCast
ENGINE_SIGNATURE(38766, void(Actor*, SpellItem*, Actor* apAttacker, TESBoundObject* apWeapon)); // Actor::ApplySpell
ENGINE_SIGNATURE(38785, void(PlayerCharacter*, float)); // Character::UpdateMagicAndRegen
ENGINE_SIGNATURE(38820, void(Actor*)); // Character::FinishReanimate
ENGINE_SIGNATURE(38825, void(Actor*)); // Actor::ClearPowerCooldowns
ENGINE_SIGNATURE(38949, uint8_t(ActorMediator*, TESActionData* apAction));
ENGINE_SIGNATURE(38953, uint8_t(ActorMediator*, TESActionData*));
ENGINE_SIGNATURE(38959, void(ActorPackage*, TESPackage*, TESObjectREFR* apTarget, Actor*));
ENGINE_SIGNATURE(38979, bool(ActorState*, bool aDraw)); // ActorState::SetWeaponDrawn
ENGINE_SIGNATURE(39186, void(AIProcess*, Actor*)); // AIProcess::StorePackageInExtra
ENGINE_SIGNATURE(39258, void(AIProcess*));
ENGINE_SIGNATURE(39347, bool(const AIProcess*)); // AIProcess::IsTalkingToPC
ENGINE_SIGNATURE(39373, void*(AIProcess*)); // AIProcess::GetLipData
ENGINE_SIGNATURE(39377, void(AIProcess*, void* apLipData, Actor* apActor)); // AIProcess::UpdateLipSyncGraph
ENGINE_SIGNATURE(39451, uint32_t(AIProcess*)); // ActorProcess::GetFadeState
ENGINE_SIGNATURE(39465, void(AIProcess*, TESObjectREFR* apTarget)); // ActorProcess::SetDialogueHeadtrackSlot
ENGINE_SIGNATURE(39479, bool(AIProcess*)); // ActorProcess::CanPickAmbientHeadtrack
ENGINE_SIGNATURE(39484, uint32_t*(const AIProcess*, uint32_t*)); // AIProcess::GetHeadtrackTarget
ENGINE_SIGNATURE(39509, float(void*)); // ActorProcess::GetLightLevel
ENGINE_SIGNATURE(39557, void*(AIProcess*, void*)); // AIProcess__SetPendingCrime
ENGINE_SIGNATURE(39631, void*(AIProcess*, Actor*)); // AIProcess__ProcessPendingCrime
ENGINE_SIGNATURE(39673, void(AIProcess*, Actor*)); // AIProcess__ProcStealWarning
ENGINE_SIGNATURE(39856, bhkCharacterController*(AIProcess*)); // ActorProcess::GetCharacterController
ENGINE_SIGNATURE(39783, bool(HighProcessData*, uint32_t, TESObjectREFR*)); // HighProcessData::SetHeadtrackTarget
ENGINE_SIGNATURE(39895, void(AIProcess*, Actor*, const NiPoint3*, float)); // AIProcess::KnockExplosion
ENGINE_SIGNATURE(39896, void(AIProcess*, Actor*)); // ActorProcess::UpdateKnockState
ENGINE_SIGNATURE(39912, void(AIProcess*, Actor*, uint32_t aState, uint32_t* apFurniture, int32_t aMarker)); // AIProcess::SetSitSleepState
ENGINE_SIGNATURE(39950, int(AIProcess*, uint32_t*, Actor*, void*)); // AIProcess::SetCommandingActor
ENGINE_SIGNATURE(39961, void(AIProcess*, float)); // ActorProcess::SetAlpha
ENGINE_SIGNATURE(39996, bool(AIProcess*)); // ActorProcess::coop_MiddleHighByte324
ENGINE_SIGNATURE(40011, bool(const AIProcess*)); // ActorProcess::IsKillQueued
ENGINE_SIGNATURE(40055, void(AIProcess*, uint32_t, AnimationClipSet*));
ENGINE_SIGNATURE(40150, void(Actor*, bool));
ENGINE_SIGNATURE(40245, Actor*(Actor*));
ENGINE_SIGNATURE(40246, Actor*(Actor*, uint8_t aUnk)); // BSTask::sub_40246
ENGINE_SIGNATURE(40255, void(Actor*, bool)); // Actor::DoReset3D
ENGINE_SIGNATURE(40412, uintptr_t(void*)); // PlayerCharacter::dtor_impl
ENGINE_SIGNATURE(40414, void(PlayerCharacter*, int32_t)); // PlayerCharacter::StartSleep
ENGINE_SIGNATURE(40415, bool(PlayerCharacter*, int32_t)); // PlayerCharacter::StartWait
ENGINE_SIGNATURE(40416, uint64_t(PlayerCharacter*)); // PlayerCharacter::InterruptSleepWait
ENGINE_SIGNATURE(40417, uint64_t(PlayerCharacter*, bool)); // PlayerCharacter::StopSleepWait
ENGINE_SIGNATURE(40437, bool(PlayerCharacter*, const char*, TESObjectCELL*)); // PlayerCharacter::CenterOnCell_Impl
ENGINE_SIGNATURE(40438, uintptr_t(PlayerCharacter*)); // PlayerCharacter::ProcessQueuedTravel
ENGINE_SIGNATURE(40444, bool(PlayerCharacter*, bool aQuery)); // PlayerCharacter::CanFastTravel
ENGINE_SIGNATURE(40445, uintptr_t(PlayerCharacter*, TESObjectREFR*, bool)); // Actor::FastTravel
ENGINE_SIGNATURE(40454, uint32_t*(Actor*, uint32_t* apHandle, TESBoundObject* apObject, ExtraDataList* apExtra, int32_t aCount, const NiPoint3* apPosition, const NiPoint3* apRotation)); // PlayerCharacter::DropObject
ENGINE_SIGNATURE(40476, void(PlayerCharacter*, bool)); // PlayerCharacter::ShowFirstPersonRoot
ENGINE_SIGNATURE(40485, uint64_t(PlayerCharacter*)); // PlayerCharacter::WaitStep
ENGINE_SIGNATURE(40488, void(PlayerCharacter*, int32_t aSkill, float aExperience, TESForm* apAdvanceObject, uint32_t aAdvanceAction)); // PlayerCharacter::AddSkillExperience
ENGINE_SIGNATURE(40496, void(PlayerCharacter*));
ENGINE_SIGNATURE(40498, float(PlayerCharacter*)); // Speaker bearing relative to the camera, FLT_MAX for unrestricted look.
ENGINE_SIGNATURE(40022, void(AIProcess*, BGSPerkEntry*)); // Register entry point
ENGINE_SIGNATURE(40023, void(AIProcess*, BGSPerkEntry*)); // Unregister entry point
ENGINE_SIGNATURE(40500, void(bool)); // PlayerCharacter::SetGodMode
ENGINE_SIGNATURE(40533, char(PlayerCharacter*, TESObjectREFR* apObject, int32_t aCount, bool aUnk1, bool aUnk2)); // PlayerCharacter::PickUpObject
ENGINE_SIGNATURE(40535, void(PlayerCharacter*, NiPoint3* apPosition, TESForm* apWorldOrCell)); // PlayerCharacter::SetPlayerMapMarker
ENGINE_SIGNATURE(40536, void(PlayerCharacter*)); // PlayerCharacter::ClearPlayerMapMarker
ENGINE_SIGNATURE(40552, void(PlayerCharacter*)); // PlayerCharacter::StartGrabObject
ENGINE_SIGNATURE(40553, void(PlayerCharacter*)); // PlayerCharacter::ReleaseGrab
ENGINE_SIGNATURE(40563, void(PlayerCharacter*, int32_t aDifficulty));
ENGINE_SIGNATURE(40586, void(PlayerCharacter*, bool)); // PlayerCharacter::SetAIDriven
ENGINE_SIGNATURE(40655, uintptr_t(PlayerCharacter*, TESFaction*, bool, bool)); // GoToPrison
ENGINE_SIGNATURE(40659, void(PlayerCharacter*, TESFaction*, bool, bool)); // PlayerCharacter::PayFine
ENGINE_SIGNATURE(40669, uint32_t(PlayerCharacter*, TESForm*)); // PlayerCharacter::GetOwnerFriendship
ENGINE_SIGNATURE(40696, void(PlayerCharacter*));
ENGINE_SIGNATURE(41003, bool(uint32_t* apHandle)); // activation choices from perk entry 14
ENGINE_SIGNATURE(41238, void(PlayerCharacter*, float)); // PlayerCharacter::UpdateInCombat
ENGINE_SIGNATURE(41533, void(Actor*)); // Actor::OnInteractionSeated
ENGINE_SIGNATURE(42420, void(ActivateHandler*, ButtonEvent*, PlayerControlsData*)); // ActivateHandler::ProcessButton
ENGINE_SIGNATURE(42704, void(ActorKnowledge*, CrimeEngine::DetectionState*)); // ActorKnowledge__SetDetectionState
ENGINE_SIGNATURE(42705, void(ActorKnowledge*, CrimeEngine::DetectionState*)); // ActorKnowledge__SetDetectionStateKeepQueued
ENGINE_SIGNATURE(47272, Actor*(Actor*, float, void*)); // Actor_PickSwingTarget
ENGINE_SIGNATURE(47297, bool(Actor* apAttacker, TESObjectREFR* apTarget, const float* apFrom, const float* apTo, void* apAttackData, float aConeMult, float* apAngle, bool aIgnoreAngleOffset)); // Actor::IsInAttackCone
ENGINE_SIGNATURE(47309, void(Actor*, float, float*)); // Actor__GetPredictedPosition
ENGINE_SIGNATURE(47336, float(Actor*, Actor*)); // CombatUtilities__GetActorReach
ENGINE_SIGNATURE(50643, void(Actor*, Actor*, float*, float*)); // CombatUtilities__GetCloseRangeMargin
ENGINE_SIGNATURE(53829, bool(Actor*, TESObjectREFR*, bool&)); // Actor::HasLineOfSight
ENGINE_SIGNATURE(53830, bool(Actor*, TESObjectREFR*, BSScript::IVirtualMachine*, uint32_t)); // papyrus::CanRegisterForLOS
ENGINE_SIGNATURE(37424, void(Actor*, Actor*, bool)); // Actor::SendAssaultAlarm
ENGINE_SIGNATURE(37463, void(Actor*, bool)); // Actor__SetAngryWithPlayer
ENGINE_SIGNATURE(37668, void(Actor*, bool)); // Character::ResetKnowledgeOfActor
ENGINE_SIGNATURE(37764, int32_t(Actor*, Actor*, uint32_t)); // Actor::RequestDetectionLevel
ENGINE_SIGNATURE(38571, bool(Actor*, Actor*)); // Actor::IsCombatTarget
ENGINE_SIGNATURE(40641, uint32_t(Actor*, TESFaction*)); // PlayerCharacter::GetCrimeGoldValue
ENGINE_SIGNATURE(39155, TESPackage*(AIProcess*)); // ActorProcess::GetPackageThatIsRunning
ENGINE_SIGNATURE(39763, CrimeEngine::ActorKnowledge*(HighProcessData*, Actor*)); // HighProcessData__FindKnowledge
ENGINE_SIGNATURE(42507, void(CrimeEngine::Crime*, const uint32_t*)); // Crime__RemoveWitness
