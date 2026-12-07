#pragma once

#include <Structs/GameId.h>
#include <Wire/Archive.h>

// The spells in an actor's hands and its shout; empty: none.
struct MagicEquipment
{
    GameId LeftHandSpell{};
    GameId RightHandSpell{};
    GameId Shout{};

    bool operator==(const MagicEquipment&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Wire::Present(LeftHandSpell, RightHandSpell, Shout)); }
};
