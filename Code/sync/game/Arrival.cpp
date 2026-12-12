#include <Messages/ArrivalMessages.h>
#include <Messages/CopyMessages.h>
#include <Messages/InventoryMessages.h>
#include <game/Game.h>

namespace Coop
{
std::vector<Character> Game::SavedCharacters(uint64_t aAccount) const
{
    std::vector<Character> records;
    if (m_live->host && aAccount && !Paused())
        for (const auto& [id, character] : m_live->host->visits.offline)
            if (character.account == aAccount)
                records.push_back(character);
    return records;
}

std::optional<Character> Game::Preview(const Character& aCharacter) const
{
    if (!m_live->host || Paused())
        return {};
    return m_live->host->visits.Preview(aCharacter);
}

bool Game::Enter(PlayerId aPlayer, const Character& aCharacter)
{
    auto selected = Preview(aCharacter);
    if (!m_live->host || !selected || !m_ports.saves || !m_live->host->actors.CanJoin(selected->body))
        return false;
    return m_live->host->visits.Enter(aPlayer, std::move(*selected), m_now);
}

void Game::Reply(Host& aHost, PlayerId aPlayer, const EntryStatus& aReply)
{
    auto* visitor = aHost.visits.Reply(aPlayer, aReply);
    if (!visitor)
        return;
    const auto& selected = visitor->selected;
    if (!aHost.actors.CanJoin(selected.body))
        return aHost.visits.Reject(aPlayer, EntryPhase::Failed);

    m_live->session.Activate(aPlayer);
    aHost.actors.Join(aPlayer, selected.body, selected.alive, true);
    aHost.inventory.Join(loop, aPlayer, {selected.body, selected.alive}, selected.bag, BagSource::HostImage);
    aHost.RestoreBody(*visitor);
    aHost.Present(aPlayer);
    aHost.visits.Ready(aPlayer, *visitor);
}

void Game::Install(const WorldSave& aRecords)
{
    const auto& selected = aRecords.characters.front();
    Replace(World(), selected.body);
    m_load.Install(selected, m_now);
    for (const auto& actor : aRecords.actors)
        Notice(MessageFrom<NotifyActorRecord>(actor));
    for (const auto& item : aRecords.inventory.objects)
        Notice(MessageFrom<NotifyLooseItem>(item));
    for (const auto& list : aRecords.inventory.aliases)
        Notice(MessageFrom<NotifyAlias>(list));
}
} // namespace Coop
