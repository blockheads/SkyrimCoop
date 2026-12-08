#pragma once

#include <join/SaveList.h>

struct BGSSaveLoadManager;

// Our save and load calls (future hooks/join). Each lives beside the hook it depends on.
namespace JoinCalls
{
// The party's load through Load_Impl (35728) past our player-load hook (SaveLoadManager.cpp): only JoinBridge calls
// it, the party having authorized the transfer. TESLoadGameEvent follows.
bool Load(BGSSaveLoadManager& aManager, const char* apName) noexcept;
// The Journal's save lists from now on (SaveListHooks.cpp: BuildSaveList 35743, the character rows 52917).
void LimitSaveList(SaveList::Limit aLimit) noexcept;
} // namespace JoinCalls
