#pragma once

#include <Wire/Archive.h>

#include "Faction.h"
#include <Wire/Buffer.h>

struct FactionsPart
{
    FactionsPart() = default;

    static constexpr uint64_t kMaxFactions = 0x1FF;
    bool operator==(const FactionsPart&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Wire::List(NpcFactions, kMaxFactions), Wire::List(ExtraFactions, kMaxFactions)); }


    std::vector<Faction> NpcFactions;
    std::vector<Faction> ExtraFactions;
};
