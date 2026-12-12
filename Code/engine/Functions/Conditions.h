#pragma once
#include <EngineFunction.h>

struct BGSScene;
struct BGSScenePhase;
struct TESCondition;
struct ConditionCheckParams;
struct TESObjectREFR;

// 29924 supplies the resolved subject, two untyped arguments and the raw result at 1404A81CA.
using ConditionCommand = bool(TESObjectREFR*, void*, void*, double*);
ENGINE_SIGNATURE(24304, bool(BGSScenePhase*, BGSScene*, uint32_t)); // BGSScenePhase start
ENGINE_SIGNATURE(29895, bool(const TESCondition*, ConditionCheckParams&)); // TESCondition::IsTrue(params)
ENGINE_SIGNATURE(19823, float(TESObjectREFR*, TESObjectREFR*, bool, bool)); // TESObjectREFR::GetDistance
ENGINE_SIGNATURE(21402, ConditionCommand); // GetInZone
ENGINE_SIGNATURE(21405, ConditionCommand); // GetDistance
ENGINE_SIGNATURE(21406, ConditionCommand); // GetWithinDistance
ENGINE_SIGNATURE(21422, ConditionCommand); // GetLineOfSight
ENGINE_SIGNATURE(21474, ConditionCommand); // GetInCell and GetInCellParam
ENGINE_SIGNATURE(21475, ConditionCommand); // GetInWorldspace
ENGINE_SIGNATURE(21476, ConditionCommand); // GetInSameCell
ENGINE_SIGNATURE(21577, ConditionCommand); // IsInInterior
ENGINE_SIGNATURE(21649, ConditionCommand); // LocationHasKeyword
ENGINE_SIGNATURE(21652, ConditionCommand); // GetInCurrentLoc
ENGINE_SIGNATURE(21653, ConditionCommand); // GetInCurrentLocFormList
ENGINE_SIGNATURE(21654, ConditionCommand); // GetInCurrentLocAlias
ENGINE_SIGNATURE(21709, ConditionCommand); // GetWithinPackageLocation
ENGINE_SIGNATURE(21801, bool(TESObjectREFR*, TESObjectREFR*, void*)); // IsInSameCurrentLocAsRef, after alias resolution
