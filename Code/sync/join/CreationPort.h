#pragma once
#include <join/CreationTypes.h>

namespace Coop
{
// One active start. Calls run between frames. A submitted operation can finish in a later frame.
struct CreationPort
{
    virtual ~CreationPort() = default;
    [[nodiscard]] virtual CreationMenus Menus() const = 0;
    [[nodiscard]] virtual bool Available() const = 0;
    [[nodiscard]] virtual bool ReturnToMenu() = 0;
    [[nodiscard]] virtual bool EnterRoom() = 0;
    [[nodiscard]] virtual bool InRoom() const = 0;
    [[nodiscard]] virtual bool Dress() = 0;
    [[nodiscard]] virtual bool Dressed() const = 0;
    [[nodiscard]] virtual bool OpenMenu() = 0;
    [[nodiscard]] virtual bool WatchName() = 0;
    [[nodiscard]] virtual bool Named() const = 0;
    [[nodiscard]] virtual bool AddRaceSpells() = 0;
    [[nodiscard]] virtual bool SpellsGiven() const = 0;
    // Copies perk and spell lists only while settling in the creation room (5-15 seconds).
    [[nodiscard]] virtual StartupProgress Startup() const = 0;
    virtual void End() = 0;
};
} // namespace Coop
