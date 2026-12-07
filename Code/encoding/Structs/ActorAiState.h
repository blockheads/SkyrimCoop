#pragma once

#include <Structs/GameId.h>
#include <Wire/Archive.h>

#include <array>
#include <cstdint>
#include <vector>

// An actor in the session (its session id) or a reference from the game's data; both empty: none.
struct AiTarget
{
    uint32_t SessionId{};
    GameId RefId{};

    bool operator==(const AiTarget&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(SessionId, RefId); }
};

// What an actor's AI is doing, as its owner's game has it; a copy holds its owner's (copy-contract.md, "AI state").
struct ActorAiState
{
    // Actor::GetCurrentPackage, from the game's data; empty: none, or one the engine made.
    GameId Package{};
    // Actor::GetCurrentScene; empty: none.
    GameId Scene{};
    // Actor::GetCombatState: 0 none, 1 fighting, 2 searching; and its target (Actor::currentCombatTarget).
    uint8_t Combat{};
    AiTarget CombatTarget{};
    // HighProcessData::headTrackTarget: what it looks at for each reason (default, action, script, combat, dialogue,
    // procedure); the engine looks at the highest set one. Most actors look at nothing: only the set ones are sent.
    std::array<AiTarget, 6> HeadTrack{};
    // The furniture it sits or sleeps in (Actor::GetOccupiedFurniture 38708); empty: none.
    AiTarget Furniture{};
    // Its combat group, unique across games (the owner's player session id << 32 | its group id; group ids start at
    // 0, session ids at 1), 0 none; and the session actors among the group's targets (44706), as many as one game
    // holds near its players. Its copies hold the same in a real group.
    uint64_t CombatGroup{};
    std::vector<uint32_t> GroupTargets{};
    // Commanding actor session id (MiddleProcess 0x218, SetCommandingActor 39950), 0 for none.
    uint32_t CommanderId{};

    bool operator==(const ActorAiState&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Package, Scene, Wire::Bits<8>(Combat), CombatTarget, Wire::Present(HeadTrack), Wire::Present(Furniture), CombatGroup,
                 Wire::List(GroupTargets, 1024), CommanderId);
    }
};
