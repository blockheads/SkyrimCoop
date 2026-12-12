#pragma once

namespace Coop
{
// Only Game can start a frame, deliver an ordered notice or replace a world.
// Passing this empty key grants no access to a feature's private state.
class GameLoop final
{
    friend class Game;
    explicit constexpr GameLoop() = default;
};
} // namespace Coop
