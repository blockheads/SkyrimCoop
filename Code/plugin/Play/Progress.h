#pragma once
#include <join/rules/Progress.h>

namespace Coop
{
class Game;
namespace Runtime
{
class Travelers;

// Between frames, for one installed character. Stop before replacing the world or leaving the session.
class Progress
{
  public:
    void Start(Character aSelected);
    void Stop();

    // False while inactive or a read or guest checkpoint is outstanding. Reports have no acknowledgement.
    [[nodiscard]] bool Capture(Game& aGame, Travelers& aTravelers, bool aHosting,
                               ProgressBoundary aBoundary = ProgressBoundary::Playing);

  private:
    // The current record doubles as a guest's retry buffer. Keep the old sheet only across file-only changes.
    std::optional<Character> m_last;
    std::optional<CharacterSheet> m_reported;
    uint64_t m_handled{};
    ProgressFile m_file{};
    ProgressBoundary m_boundary{};
};
} // namespace Runtime
} // namespace Coop
