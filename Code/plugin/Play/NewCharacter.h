#pragma once
#include <adapters/Saves/Creation.h>
#include <join/CreationRun.h>

namespace Coop::Runtime
{
// One per plugin. Install before enabling hooks. Run the other calls between frames.
class NewCharacter final
{
  public:
    using State = CreationRun::State;

    void Install();
    [[nodiscard]] bool Start(); // The caller has secured the player's original game.
    [[nodiscard]] State Pump();
    void Cancel();
    void Shutdown(); // With the naming hook quiescent, before releasing the plugin.

  private:
    [[nodiscard]] CreationFacts Observe();
    [[nodiscard]] bool Perform(CreationStep aStep);

    bool m_installed{};
    CreationRun m_run;
    Native::Creation m_creation;
};
} // namespace Coop::Runtime
