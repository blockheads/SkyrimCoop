#pragma once
#include <cstdint>

namespace Coop
{
[[nodiscard]] constexpr bool KeepHands(bool aPlayer, bool aPlaying)
{
    return aPlayer && aPlaying;
}

// A kill empties the magic slots by selecting nothing. Any other change of spell or shout is the player's own.
[[nodiscard]] constexpr bool KeepMagic(bool aKept, bool aDying, bool aEmptying)
{
    return aKept && aDying && aEmptying;
}

[[nodiscard]] constexpr bool ExcludeHeldBodies(bool aKept, bool aDead)
{
    return aKept && aDead;
}

enum class PlayerUse : uint8_t
{
    Native,
    None,
    Drag
};

[[nodiscard]] constexpr PlayerUse DecidePlayerUse(bool aPlayerCopy, bool aDead)
{
    return !aPlayerCopy ? PlayerUse::Native : aDead ? PlayerUse::Drag : PlayerUse::None;
}
} // namespace Coop
