#pragma once

// AI: the engine functions we call or hook, one signature per Address Library ID (EngineFunction.h).
// Generated once from the code, then edited by hand: each ID lives here only.
#include <EngineFunction.h>

struct Actor;
struct BGSEncounterZone;
struct BSInputEnableManager;
struct BSPathingLocation;
struct BSPathingSolution;
struct BSSoundHandle;
struct CombatController;
struct CombatGroup;
struct CombatManager;
struct CombatTargetSelector;
struct CombatTargetSelectorStandard;
struct FindTriangleForLocationFilter;
struct PathingRequest;
struct TESObjectREFR;

ENGINE_SIGNATURE(30875, PathingRequest*(PathingRequest*)); // PathingRequest::ctor
ENGINE_SIGNATURE(33235, void(CombatController*, Actor*)); // CombatController::SetTarget
ENGINE_SIGNATURE(44703, void(CombatGroup*)); // CombatGroup__Update
ENGINE_SIGNATURE(44705, void(CombatGroup*, TESObjectREFR*)); // CombatGroup__RemoveTarget
ENGINE_SIGNATURE(44706, bool(CombatGroup*, TESObjectREFR*));
ENGINE_SIGNATURE(46873, CombatController*(CombatManager*, Actor*, Actor* apTarget)); // CombatManager__StartCombatGroup
ENGINE_SIGNATURE(46874, CombatController*(CombatManager*, Actor*, CombatGroup*)); // CombatManager__JoinCombatGroup
ENGINE_SIGNATURE(46877, float(CombatManager*, Actor*)); // CombatManager__GetLowestStealthPointsOf
ENGINE_SIGNATURE(46899, CombatGroup*(CombatManager*)); // NiTPrimitiveArray_CombatGroup__::sub_46899
ENGINE_SIGNATURE(47191, uint32_t*(CombatTargetSelectorStandard*, uint32_t*)); // CombatTargetSelectorStandard::SelectTarget
ENGINE_SIGNATURE(47196, bool(CombatTargetSelector*, Actor*, Actor*, BGSEncounterZone*)); // CombatTargetSelectorStandard::IsValidTarget
ENGINE_SIGNATURE(67630, uint64_t(BSSoundHandle*)); // BSSoundHandle::GetDuration
ENGINE_SIGNATURE(68545, void(BSInputEnableManager*, uint32_t aFlags, bool aEnable, bool aStoreState)); // ControlMap::ToggleControls
ENGINE_SIGNATURE(90350, void(BSPathingLocation*));
ENGINE_SIGNATURE(90369, bool(BSPathingLocation*, FindTriangleForLocationFilter*)); // BSPathingLocation::ResolveToClosestNavmeshAndTriangle
ENGINE_SIGNATURE(90961, BSPathingSolution*(BSPathingSolution*)); // BSPathingSolution::ctor
ENGINE_SIGNATURE(90962, void(BSPathingSolution*)); // BSPathingSolution::dtor
