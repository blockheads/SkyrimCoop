#include <dialogue/rules/Participation.h>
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
    const auto& view = copies.View(loop);
    const bool playing = session.AcceptingInput();
    auto frame = PlanTalk(apPort != nullptr, playing);
    if (frame.bind)
        frame = PlanTalk(true, playing, apPort->Bind(view, copies.Sources(loop), dialogue.Current().speaker));
    const auto requests = frame.drain && host ? host->dialogue.Drain(loop) : std::vector<DialogueRequest>{};
    if (!frame.present)
        return dialogue.MissedFrame(loop);
    if (host && (!requests.empty() || host->dialogue.Current().turn.conversation != ActionId{}))
    {
        std::vector<Talker> party;
        for (const auto& [id, member] : host->tools.Members())
        {
            const auto actor = host->Facts(member.body.actor);
            if (CanTalk(actor, member.body))
                party.push_back({id, member.body, member.name});
        }
        auto& writer = host->dialogue;
        writer.Observe(loop, *apPort, party, host->Facts(writer.Current().speaker.actor));
        for (const auto& request : requests)
        {
            const auto speaker = host->Facts(request.vote.speaker.actor);
            if (writer.Act(loop, *apPort, party, request, speaker) == VoteResult::Force)
            {
                // The host presents this turn directly. Retire both its pending writes and its
                // own unsent menu input before the local native gift can reach the next frame.
                host->holders.InterruptMenus(loop);
                holders.InterruptMenus(loop, view.local);
                scripts.Input()->InterruptGifts();
            }
        }
    }
    if (dialogue.Present(loop, view.local, host ? &host->dialogue.Current() : nullptr))
        tools.Refuse("Dialogue is waiting. Close any open menus to see the current choices.");
}
} // namespace Coop
