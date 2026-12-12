#pragma once

namespace Coop::Native
{
// Both UI passes borrow item lists. Their callbacks can also run on the main thread.
void MenuReader(bool aBegin);
[[nodiscard]] bool ReadingMenu();
[[nodiscard]] bool CanEditPlayerBag();
[[nodiscard]] bool PlayerBagAvailable();
} // namespace Coop::Native
