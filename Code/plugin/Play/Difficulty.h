#pragma once
#include <optional>
#include <tools/rules/Difficulty.h>

namespace Coop
{
class Game;
namespace Runtime
{
// One owner per process. Call all three methods between frames, including menu frames.
class Difficulty
{
  public:
    void Begin() noexcept; // Guest only, before any character creation or world transfer.
    void Update(Game* apGame, bool aHost);
    void Stop() noexcept; // After any backup restore, including a failed join.

  private:
    std::optional<uint32_t> m_personal;
    DifficultyUpdate m_last;
};
} // namespace Runtime
} // namespace Coop
