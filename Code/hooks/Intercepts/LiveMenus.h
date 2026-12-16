#pragma once
#include <optional>

class UI;
struct IMenu;
struct MapMenu;
struct UIMessage;

namespace Hooks
{
struct LiveMenuCallbacks
{
    std::optional<bool> (*menuMode)();
    void (*opening)(UI&, IMenu&);
    bool (*modelPresent)(bool);
    bool (*skipFreeze)();
    void (*model)(bool);
    void (*localMap)(MapMenu&);
    bool (*consume)(MapMenu&, const UIMessage&);
};
[[nodiscard]] bool LiveMenusInstalled();
void SetLiveMenuCallbacks(LiveMenuCallbacks aCallbacks);
} // namespace Hooks
