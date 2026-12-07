#pragma once

#include <Structs/PlayerOwnState.h>

#include <string_view>

// What a save keeps of its player beside the character, between saves (PlayerOwnState).
namespace PlayerOwn
{
// aSeconds of play later: effects ran longer, cooldowns counted down, the finished ones gone.
void Age(PlayerOwnState& aState, float aSeconds) noexcept;
// One of the player's save globals, whose loader for aType reads acData within its bytes (it checks no bounds: 36004,
// 36002, 36000 ours).
[[nodiscard]] bool GlobalReadable(uint32_t aType, std::string_view acData) noexcept;
} // namespace PlayerOwn
