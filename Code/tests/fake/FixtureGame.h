#pragma once
#include <game/Game.h>
#include <utility>

namespace Coop::Tests
{
// Start with seated players when a flow does not exercise the save transfer.
struct FixtureGame final : Game
{
    using Game::Game;

    [[nodiscard]] bool Join(PlayerId aPlayer, Taker aTaker, Bag aBag = {}, CharacterId aId = {})
    {
        if (aId == CharacterId{})
            aId = static_cast<CharacterId>(aTaker.body.actor);
        const auto seats = Active();
        return seats && seats->Join(aPlayer, aTaker, std::move(aBag), aId, BagSource::Selected);
    }
};
} // namespace Coop::Tests
