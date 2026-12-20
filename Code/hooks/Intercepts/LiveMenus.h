#pragma once

class UI;
struct IMenu;
struct MapMenu;
struct UIMessage;

namespace Hooks
{
struct LiveMenuCallbacks
{
    bool (*playing)();
    void (*opening)(UI&, IMenu&);
    bool (*mapOpen)();
    void (*model)(bool);
    void (*localMap)(MapMenu&);
    bool (*consume)(MapMenu&, const UIMessage&);
    bool (*sliders)();
};
[[nodiscard]] bool LiveMenusInstalled();
void SetLiveMenuCallbacks(LiveMenuCallbacks aCallbacks);
} // namespace Hooks
