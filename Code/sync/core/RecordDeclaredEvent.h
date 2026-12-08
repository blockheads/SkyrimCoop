#pragma once

#include <Structs/RecordPart.h>

#include <cstdint>

// One of this game's actors declared a row's part that changed (CopyRecordsService): aPlayer, this game's player.
struct RecordDeclaredEvent
{
    uint32_t FormId{};
    RecordKind Kind{};
    bool Player{};
};
