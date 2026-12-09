#pragma once

#include <cstdint>

struct TESQuest;

// Our script and quest calls on engine objects (future hooks/scripts). Each lives beside the hook it depends on.
namespace ScriptCalls
{
// SetStage with each stage item's fragment skipped, as the VM skips an item without one (a guest
// applying the host's stage: the host's game ran it). docs/re/systems/quest-apply.md.
bool SetStageWithoutFragments(TESQuest& aQuest, uint16_t aStage) noexcept;
// Off: every story event is handled with no quest started (ProcessEvent 32372 is skipped).
void SetPicksQuests(bool aPicks) noexcept;
} // namespace ScriptCalls
