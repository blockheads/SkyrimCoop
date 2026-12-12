#include <algorithm>
#include <game/Game.h>
#include <utility>

namespace Coop
{
void Game::Live::UpdateCrime()
{
    auto& input = crime.Input(loop);
    auto& bags = host->inventory;
    host->crime.Update(loop, input);
    for (const auto& fine : input.fines.Drain())
    {
        if (fine.gold)
        {
            const auto picker = host->dialogue.Current().target;
            bags.Charge(bags.FindPlayer(picker) ? picker : session.Local(), kGold, fine.gold, {Operation::Fine});
        }
        combat.Pardoned(loop, fine.fighters);
    }
    for (const auto& order : input.confiscations.Drain())
        for (const auto player : bags.JoinOrder())
            host->crime.Collect(loop, order, player, bags.Player(player).body, bags.Contents(player));
}

void Game::ReturnEvidence()
{
    auto& host = *m_live->host;
    for (int n = 0; n < 32; ++n)
    {
        const auto* next = host.crime.Next(loop);
        if (!next)
            break;
        const auto& item = next->due.item;
        const auto count = std::min(next->due.count, host.inventory.CountStack(next->player, item));
        // As for a menu move, an engine callback may announce a departure inside Change.
        m_leaveAfterTransfer.emplace();
        const auto moved = host.holders.Deposit(loop, next->destination, item, count);
        if (moved)
        {
            if (*moved)
                host.inventory.Reward(loop, next->player, {item, -*moved});
            host.crime.Returned(loop, *moved);
        }
        if (const auto leaving = std::exchange(m_leaveAfterTransfer, {}))
            for (const auto id : *leaving)
                Leave(id);
        if (!moved)
            break;
    }
}
} // namespace Coop
