#pragma once
#include <Values/Identity.h>
#include <optional>

namespace Coop
{
// Capture the line's player and character while the script still knows who spoke.
// A forced conversation can dismiss a trade without knowing which shop is on screen.
struct TradeOrder
{
    PlayerId player{};
    ActorLife character;
    std::optional<ActorLife> merchant;
};
} // namespace Coop
