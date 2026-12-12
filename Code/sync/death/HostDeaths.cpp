#include <Messages/DeathMessages.h>
#include <Messages/PairMessages.h>
#include <algorithm>
#include <death/HostDeaths.h>
#include <death/rules/Life.h>
#include <death/rules/Recovery.h>

namespace Coop
{
bool HostDeaths::EndLife(const ActorFacts& aCurrent, ActorLife aVictim, const Fatality* apCredit, ActorLife aKiller)
{
    if (!CanEndLife(aCurrent, aVictim, apCredit))
        return false;
    // Late arrivals get the actor's dead state. This one-time event is only for current games.
    if (apCredit)
        m_out.Broadcast(MessageFrom<NotifyPairDeath>(*apCredit));
    else if (aCurrent.player)
        m_out.Broadcast(MessageFrom<NotifyPlayerFall>({aVictim, aKiller}));
    if (aCurrent.player)
        Life(aCurrent.owner, aVictim, false);
    return true;
}

void HostDeaths::Life(PlayerId aPlayer, ActorLife aBody, bool aAlive)
{
    if (aAlive)
        return Leave(aPlayer);
    auto& fall = m_down[aPlayer];
    if (fall.body != aBody)
        fall = {aBody};
}

void HostDeaths::Leave(PlayerId aPlayer)
{
    m_down.erase(aPlayer);
}

void HostDeaths::Pause()
{
    for (auto& [player, fall] : m_down)
        fall.clock.previous.reset();
}

std::vector<ReturnOrder> HostDeaths::Update(std::span<const PartyLife> aParty, uint64_t aNow, bool aPaused)
{
    std::vector<ReturnOrder> orders;
    if (!Active())
        return orders;
    std::vector<Survivor> standing;
    bool combat = false;
    bool alive = false;
    for (const auto& member : aParty)
        if (member.alive)
        {
            alive = true;
            combat |= member.fighting;
            if (member.place)
                standing.push_back({member.player, member.place});
        }
    // A loading survivor is still alive. Only replacing the world ends a wipe.
    m_wiped |= !alive && !aParty.empty();
    for (const auto& player : aParty)
    {
        if (player.alive)
            continue;
        auto& fall = m_down.at(player.player);
        fall.clock = AdvanceRecovery(fall.clock, aNow, combat, aPaused);
        const auto status = DescribeRecovery(fall.body, fall.clock, combat, m_wiped);
        if (fall.shown != status)
        {
            m_out.SendTo(player.player, MessageFrom<NotifyRecovery>(status));
            fall.shown = status;
        }
        const auto step = DecideRecovery(status, player, standing, aPaused);
        switch (step)
        {
        case RecoveryStep::Wait:
            break;
        case RecoveryStep::Cancel:
            if (player.returning)
                orders.push_back({player.player, step, player.body, player.returning->move});
            break;
        case RecoveryStep::Travel: {
            const auto anchor = ChooseSurvivor(m_host, player.place, standing);
            const auto target = std::ranges::find(standing, anchor, &Survivor::player);
            if (target == standing.end() || !target->place)
                break;
            orders.push_back({player.player,
                              step,
                              player.body,
                              {m_out.NewAction(), anchor, 0, TravelOrder::Recall, *target->place}});
            break;
        }
        case RecoveryStep::Stand:
            if (const auto next = NextLife(fall.body); next && player.returning)
                orders.push_back({player.player, step, *next, player.returning->move});
            break;
        }
    }
    return orders;
}
} // namespace Coop
