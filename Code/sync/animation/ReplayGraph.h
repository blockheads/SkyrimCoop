#pragma once

#include <string_view>

namespace ReplayGraph
{
// A copy that refused its owner's action takes the state the action carries, never on its owner's stream: the load
// (63602) clears outputs the stream never generates (docs/re/systems/audio.md, The full mute).
template <class Load> bool Recover(bool aTaken, std::string_view acState, bool aOnStream, Load&& aLoad)
{
    return aTaken || (!aOnStream && !acState.empty() && aLoad(acState));
}
} // namespace ReplayGraph
