#pragma once

// Havok: the engine functions we call or hook, one signature per Address Library ID (EngineFunction.h).
// Generated once from the code, then edited by hand: each ID lives here only.
#include <EngineFunction.h>

struct AnimationFileManager;

struct hkbRagdollDriver;
struct hkbGeneratorOutput;

struct AnimationClipSet;
struct AnimationStreamReader;
struct AnimationStreamWriter;
struct BSAnimationGraphManager;
struct BSAnimationUpdateData;
struct BSFixedString;
struct BSRagdollContactListener;
struct BSSynchronizedClipGenerator;
struct BShkbAnimationGraph;
struct HavokVector;
struct InteractionEvent;
struct InteractionResult;
struct SwingCollector;
struct bhkCharacterController;
struct bhkWorld;
struct bhkWorldM;
struct bhkWorldObject;
struct hkEventContext;
struct hkbBehaviorGraph;
struct hkbContext;
struct hkbEvaluateExpressionModifier;
struct hkbEventsFromRangeModifier;
struct hkbNode;
struct hkbNodeIterator;
struct hkbPoseMatchingGenerator;
struct hkpContactPointEvent;
struct hkpRigidBody;

ENGINE_SIGNATURE(25931, bool(void* apCollector, void* apWorld, const float* apFrom, const float* apDirection, float aLength)); // hkpAllCdPointCollector::LinearCastPhantom
ENGINE_SIGNATURE(25932, void(SwingCollector*, uint32_t)); // hkpAllCdPointCollector::SetPhantomGroup
ENGINE_SIGNATURE(32808, bool(void*, const uint32_t*)); // BGSSynchronizedAnimationManager::IsInInstance
ENGINE_SIGNATURE(32809, void(void*, const uint32_t*)); // BGSSynchronizedAnimationManager::EndPairsOf
ENGINE_SIGNATURE(37006, void(bhkWorldObject*, uint32_t)); // bhkWorldObject::SetCollisionFilterInfo
ENGINE_SIGNATURE(38087, void(void* apHolder, void* apArgument)); // IAnimationGraphManagerHolder::SetWorld
ENGINE_SIGNATURE(38275, void(AnimationClipSet*, bool));
ENGINE_SIGNATURE(57010, void(void*)); // hkReferencedObject::AddReference
ENGINE_SIGNATURE(57011, void(void*)); // hkReferencedObject::RemoveReference
ENGINE_SIGNATURE(58290, void(hkbRagdollDriver*, hkEventContext*)); // hkbRagdollDriver: the frame's controller and pose flags cleared
ENGINE_SIGNATURE(58329, void(hkbBehaviorGraph*, hkEventContext*, float)); // hkbBehaviorGraph::sub_58329
ENGINE_SIGNATURE(59318, void*(hkbNode*, void*, uint32_t, void*, void*, void*, void*, void*, void*, uint8_t, void*)); // coop_hkbBehaviorGraph_ActivateNodes
ENGINE_SIGNATURE(59319, void*(hkbNode*, void*, uint32_t, void*, void*, void*, void*, void*, void*, uint8_t, void*)); // coop_hkbBehaviorGraph_CollectActiveNodesLeafFirst
ENGINE_SIGNATURE(59583, void(hkbPoseMatchingGenerator*, void*, float)); // hkbPoseMatchingGenerator::MatchRagdollPose_59583
ENGINE_SIGNATURE(59686, void(hkbEvaluateExpressionModifier*, const hkEventContext*, float)); // hkbEvaluateExpressionModifier::Update
ENGINE_SIGNATURE(59723, hkbEventsFromRangeModifier*(hkbEventsFromRangeModifier*, const hkbEventsFromRangeModifier*)); // coop_hkbEventsFromRangeModifier_CopyForClone
ENGINE_SIGNATURE(60850, void(hkpRigidBody*)); // hkpEntity::deactivate
ENGINE_SIGNATURE(60959, float(const void*)); // hkpMotion::getMass
ENGINE_SIGNATURE(63050, void(BSSynchronizedClipGenerator*, const hkbContext&, float)); // BSSynchronizedClipGenerator::Update
ENGINE_SIGNATURE(63092, void(BSRagdollContactListener*, const hkpContactPointEvent*)); // BSRagdollContactListenerModifier::contactPointCallback
ENGINE_SIGNATURE(63355, void*(void*)); // BSAnimationGraphManager::Destruct
ENGINE_SIGNATURE(63364, bool(BSAnimationGraphManager*, BSAnimationGraphManager** appDependent, bool aShare)); // BSAnimationGraphManager__AddDependent
ENGINE_SIGNATURE(63366, bool(BSAnimationGraphManager*, BSAnimationGraphManager** appDependent)); // BSAnimationGraphManager__RemoveDependent
ENGINE_SIGNATURE(63564, bool(const BShkbAnimationGraph*)); // coop_BShkbAnimationGraph_HasRagdoll
ENGINE_SIGNATURE(63568, uint64_t(BShkbAnimationGraph*, char)); // coop_BShkbAnimationGraph_Generate
ENGINE_SIGNATURE(63587, char(BShkbAnimationGraph*, BSAnimationUpdateData*, void*)); // coop_BShkbAnimationGraph_UpdateInterpolated
ENGINE_SIGNATURE(63591, bool(BShkbAnimationGraph*, const BSFixedString*)); // BShkbAnimationGraph::SendEvent
ENGINE_SIGNATURE(63601, bool(BShkbAnimationGraph*, AnimationStreamWriter* apStream, bool aFullSave)); // BShkbAnimationGraph::SaveState
ENGINE_SIGNATURE(63602, bool(BShkbAnimationGraph*, AnimationStreamReader* apStream)); // BShkbAnimationGraph::LoadState
ENGINE_SIGNATURE(63761, char(void* apListener, BShkbAnimationGraph*)); // GraphPhysicsStepListener::AddGraph
ENGINE_SIGNATURE(63865, hkbNodeIterator*(hkbNodeIterator*, uint32_t, hkbNode*)); // hkbNodeIterator::ctor
ENGINE_SIGNATURE(63867, hkbNode*(hkbNodeIterator*)); // hkbNodeIterator::Next
ENGINE_SIGNATURE(63895, void(void*)); // hkbNodeIterator::FreeLists
ENGINE_SIGNATURE(77794, void(bhkWorldObject*)); // bhkWorldObject::UpdateCollisionFilter
ENGINE_SIGNATURE(77851, bool(bhkWorld*, bool)); // bhkWorld::Step
ENGINE_SIGNATURE(77924, int64_t(bhkWorldM*, void* apListener)); // bhkWorldM: a step listener added, once
ENGINE_SIGNATURE(78077, bool(bhkWorldObject*, uint32_t)); // bhkRigidBody::SetMotionType
ENGINE_SIGNATURE(78082, void(bhkWorldObject*, const HavokVector*, const HavokVector*)); // bhkRigidBody::SetPositionAndRotation
ENGINE_SIGNATURE(78089, void(bhkWorldObject*, const HavokVector*)); // bhkRigidBody::SetLinearVelocity
ENGINE_SIGNATURE(78090, void(bhkWorldObject*, const HavokVector*)); // bhkRigidBody::SetAngularVelocity
ENGINE_SIGNATURE(78260, bool(bhkCharacterController*, const void* apPosition, void* apArgument, bool aIgnoreDepth)); // bhkCharacterController::TryMoveTo
ENGINE_SIGNATURE(78553, bool(void*, uint32_t aFilterA, uint32_t aFilterB)); // bhkCollisionFilter::CompareFilterInfo
ENGINE_SIGNATURE(79133, void(void*, void*, const InteractionEvent*, InteractionResult*)); // bhkCharProxyController::objectInteractionCallback
ENGINE_SIGNATURE(58291, void(hkbRagdollDriver*, float aDelta, const hkbContext*, hkbGeneratorOutput*)); // hkbRagdollDriver::driveToPose
ENGINE_SIGNATURE(58292, void(hkbRagdollDriver*, float aDelta, const hkbContext*, hkbGeneratorOutput*)); // hkbRagdollDriver::sub_58292
ENGINE_SIGNATURE(60849, void(void* apEntity)); // hkpEntity::Activate (CommonLib-NG); void, as read in IDA
ENGINE_SIGNATURE(61525, void(void* apWorld, void* apIsland)); // hkpWorldOperationUtil::markIslandActive (our name)
ENGINE_SIGNATURE(63980, uint64_t(AnimationFileManager*)); // Job_Animation_files' update
