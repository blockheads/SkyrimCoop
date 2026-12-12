#include <game/Game.h>

namespace Coop
{
void Game::Spoken(NpcSpeech aSpeech)
{
    if (!Paused() && m_live->host)
    {
        auto& host = *m_live->host;
        const auto speaker = host.Facts(aSpeech.speaker.actor);
        host.dialogue.Speech(loop, std::move(aSpeech), speaker);
    }
}

void Game::Live::Talk(DialoguePort* apPort)
{
    const auto requests = host ? host->dialogue.Drain(loop) : std::vector<DialogueRequest>{};
    const auto& view = copies.View(loop);
    if (!apPort || !session.AcceptingInput() || !apPort->Bind(view, copies.Sources(loop), dialogue.Current().speaker))
        return dialogue.MissedFrame(loop);
    if (host && (!requests.empty() || host->dialogue.Current().turn.conversation != ActionId{}))
    {
        apPort->PartyGold(host->inventory.QuantityFor(session.Local(), kGold, {Operation::WorldScript}));
        std::vector<Talker> party;
        for (const auto& [id, member] : host->tools.Members())
        {
            const auto actor = host->Facts(member.body.actor);
            if (actor.body == member.body && actor.alive)
                party.push_back({id, member.body, member.name});
        }
        auto& writer = host->dialogue;
        writer.Observe(loop, *apPort, party, host->Facts(writer.Current().speaker.actor));
        for (const auto& request : requests)
            writer.Act(loop, *apPort, party, request, host->Facts(request.vote.speaker.actor));
    }
    if (dialogue.Present(loop, view.local, host ? &host->dialogue.Current() : nullptr))
        tools.Refuse("Dialogue is waiting. Close any open menus to see the current choices.");
}
} // namespace Coop
