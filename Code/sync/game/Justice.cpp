#include <algorithm>
#include <core/Lookup.h>
#include <crime/rules/Alarms.h>
#include <game/Game.h>
#include <utility>

namespace Coop
{
void Game::Live::UpdateCrime(Host& aHost)
{
    auto& input = crime.Input(loop);
    auto& bags = aHost.inventory;
    auto& records = aHost.visits.records;
    for (const auto sentence : aHost.crime.Update(loop, input))
        for (const auto& [id, player] : records.Read().playing)
            if (id != session.Local() && player.sheet)
                records.Practice(id, SentenceLoss(*player.sheet, sentence.losses));
    for (const auto& fine : input.fines.Drain())
    {
        if (fine.gold)
        {
            const auto picker = aHost.dialogue.Current().target;
            bags.Charge(bags.FindPlayer(picker) ? picker : session.Local(), kGold, fine.gold, {Operation::Fine});
        }
        combat.Pardoned(loop, fine.fighters);
    }
    for (const auto& order : input.confiscations.Drain())
        for (const auto player : bags.JoinOrder())
            aHost.crime.Collect(loop, order, player, records.Read().playing.at(player).character,
                                bags.Player(player).body, bags.Contents(player));
}

void Game::ReturnEvidence(Host& aHost)
{
    for (int n = 0; n < 32; ++n)
    {
        const auto* next = aHost.crime.Next(loop);
        if (!next)
            break;
        const auto& item = next->due.item;
        // The connection can disappear while a menu borrows the chest. Its character then lives in the roster.
        auto& records = aHost.visits.records;
        const auto* away = Find(records.Read().offline, next->character);
        const auto& bag = away ? away->bag : aHost.inventory.Contents(next->player);
        const auto* held = Find(bag, item);
        const auto count = held ? std::min(next->due.count, *held) : 0;
        const auto target = next->destination.id;
        if (!EvidenceTarget(target, aHost.Facts(target.object)))
        {
            aHost.crime.Returned(loop, count, 0);
            continue;
        }
        // As for a menu move, an engine callback may announce a departure inside Change.
        m_leaveAfterTransfer.emplace();
        const auto moved = aHost.holders.Deposit(loop, next->destination, item, count);
        if (moved)
        {
            if (*moved && away)
                records.Edit().offline.at(next->character).bag.at(item) -= *moved;
            else if (*moved)
                aHost.inventory.Reward(loop, next->player, {item, -*moved});
            aHost.crime.Returned(loop, count, *moved);
        }
        if (const auto leaving = std::exchange(m_leaveAfterTransfer, {}))
            for (const auto id : *leaving)
                Leave(id);
        if (!moved)
            break;
    }
}
} // namespace Coop
