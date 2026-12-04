#pragma once

#include <string_view>

namespace ReplayGraph
{
// A copy that refused its owner's action takes the graph state the action carries. Never on its owner's stream: its
// graph is the stream's, and a saved state's load (63602) clears its outputs for a generate pass the stream does not
// run (docs/re/systems/audio.md, The full mute).
template <class Load> bool Recover(bool aTaken, std::string_view acState, bool aOnStream, Load&& aLoad)
{
    return aTaken || (!aOnStream && !acState.empty() && aLoad(acState));
}
} // namespace ReplayGraph
