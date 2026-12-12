#pragma once

namespace Coop
{
[[nodiscard]] constexpr bool KeepHands(bool aPlayer, bool aPlaying)
{
    return aPlayer && aPlaying;
}

[[nodiscard]] constexpr bool ExcludeHeldBodies(bool aKept, bool aDead)
{
    return aKept && aDead;
}

enum class PlayerPrompt
{
    Native,
    None,
    Drag
};

[[nodiscard]] constexpr PlayerPrompt DecidePlayerPrompt(bool aPlayerCopy, bool aDead)
{
    return !aPlayerCopy ? PlayerPrompt::Native : aDead ? PlayerPrompt::Drag : PlayerPrompt::None;
}
} // namespace Coop
