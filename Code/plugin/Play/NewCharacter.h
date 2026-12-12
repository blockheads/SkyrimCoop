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
    void Cancel(); // Keep pumping until the native menus and load have finished.
    [[nodiscard]] bool Displaced() const
    {
        return m_run.Displaced();
    }
    // With the naming hook quiescent. On false, keep the plugin alive and retry next frame.
    [[nodiscard]] bool Shutdown();

  private:
    Native::Creation m_creation;
    CreationRun m_run{m_creation};
};
} // namespace Coop::Runtime
