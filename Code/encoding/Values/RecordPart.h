#pragma once

#include <Wire/Archive.h>

#include <cstdint>
#include <string>
#include <vector>

// The kinds of part a copy record holds (docs/design/one-simulator.md, piece 1); each registered once, by its service.
enum class RecordKind : uint8_t
{
    kNone = 0,    // no part: a default RecordPart's
    kAiState = 1, // AiStatePart (AiStateService)
    kActorState = 2, // ActorStatePart (ActorStateService)
    kFactions = 3,   // FactionsPart (a row: Code/engine/Copy/Factions.cpp)
    kName = 4,       // its display name (a row: Code/engine/Copy/Names.cpp)
    kItems = 5,      // ItemsPart (InventoryService): a change carries only the stacks that changed
    kRide = 6,       // RidePart (CharacterService): a passenger's horse
    kCast = 7,       // CastPart (MagicService): the casts it holds
    kRagdoll = 8,    // RagdollPart (BodyService): where its ragdoll last came to rest
    kPerks = 9,      // Perks (a row: Code/engine/Copy/Perks.cpp)
};

// One part of an actor's record as its owner last declared it: the owner's own counter and the part's bytes.
struct RecordPart
{
    RecordKind Kind{};
    uint32_t Version{};
    std::string Bytes; // its own length: a full items part can pass WriteString's 64 KB

    bool operator==(const RecordPart&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Wire::Bits<8>(Kind), Version, Wire::Blob(Bytes, 0xFFFFFF)); }
};

// Every part an actor's spawn carries.
struct RecordParts
{
    bool operator==(const RecordParts&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Wire::List(Parts, 0xFF)); }

    std::vector<RecordPart> Parts;
};
