#pragma once

#include <Ui/UiSnapshot.h>
#include <vector>

namespace Coop
{
struct JoinPanel;

namespace Presentation
{
// Once per plugin, after the address database is ready and before hooks are installed.
void Initialize() noexcept;

// Main loop between frames, including menus. Keep the panel for DecideJoinAction.
[[nodiscard]] std::vector<Ui::Intent> Update(const JoinPanel& acPanel, Ui::Content aContent = {});

// Stop new callbacks. Retry between frames until true before removing hooks or unloading.
[[nodiscard]] bool Shutdown() noexcept;
} // namespace Presentation
} // namespace Coop
