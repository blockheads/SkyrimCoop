#pragma once
#include <EngineFunction.h>

// Skyrim's story event sources. The sinks only need notification, so the payloads stay opaque.
template <class T> struct EventDispatcher;
struct DragonSoulsGainedEvent;
struct SpellsLearnedEvent;
struct LevelIncreaseEvent;
struct SkillIncreaseEvent;

ENGINE_SIGNATURE(38520, EventDispatcher<DragonSoulsGainedEvent>*()); // DragonSoulsGained::GetEventSource
ENGINE_SIGNATURE(38874, EventDispatcher<SpellsLearnedEvent>*());     // SpellsLearned::GetEventSource
ENGINE_SIGNATURE(40319, EventDispatcher<LevelIncreaseEvent>*());     // LevelIncrease::GetEventSource
ENGINE_SIGNATURE(40320, EventDispatcher<SkillIncreaseEvent>*());     // SkillIncrease::GetEventSource
