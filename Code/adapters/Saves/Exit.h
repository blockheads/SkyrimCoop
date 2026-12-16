#pragma once

namespace Coop::Native
{
// Between frames. A successful request starts the fade. Only MainMenuOpen confirms the return.
[[nodiscard]] bool MainMenuOpen();
[[nodiscard]] bool RequestMainMenu();
// Between frames after a refused direct load, before starting another fade.
void ClearRefusedLoad();
} // namespace Coop::Native
