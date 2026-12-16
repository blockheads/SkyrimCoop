#include <Messages/ArrivalMessages.h>
#include <Messages/BodyMessages.h>
#include <Messages/CharacterSheetMessages.h>
#include <Messages/CopyMessages.h>
#include <Messages/InventoryMessages.h>
#include <core/Lookup.h>
#include <game/Game.h>
#include <join/rules/Arrival.h>
#include <join/rules/Seats.h>
#include <join/rules/Talents.h>
#include <map>
#include <utility>

namespace Coop
{
bool Game::OpenHost(const Character& aCharacter, const WorldSave* apRecords)
{
    const auto seats = Active();
    return seats && seats->OpenHost(aCharacter, apRecords);
}

bool Game::Seats::OpenHost(const Character& aCharacter, const WorldSave* apRecords) const
{
    if (!m_live.host)
        return false;
    auto offline = OpenHostRoster(m_live.session.World(), m_live.copies.View(loop).local, aCharacter, apRecords);
    if (!offline || !aCharacter.sheet)
        return false;

    // Skyrim already applied the host's inventory, equipment and all rewards in this save.
    const auto player = m_live.session.Local();
    if (!Join(player, {aCharacter.body, aCharacter.alive}, aCharacter.bag, aCharacter.id, BagSource::AlreadyLoaded))
        return false;
    m_live.inventory.ResumeLocal(aCharacter.bag, aCharacter.bag);
    auto& localHost = *m_live.host;
    auto& roster = localHost.visits.records.Edit();
    if (apRecords)
    {
        localHost.inventory.RestoreDrops(loop, apRecords->inventory);
        localHost.followers.Restore(*apRecords);
        roster.story = apRecords->story;
        roster.rewards = apRecords->rewards;
        roster.offline = std::move(*offline);
    }
    roster.playing.at(player) = {aCharacter.id, roster.rewards.size(), aCharacter.account, aCharacter.sheet};
    localHost.tools.Sheet(loop, player, *aCharacter.sheet, aCharacter.alive);
    return true;
}

void Game::ReportPractice(CharacterId aId, ActorLife aBody, SkillUpdates aSkills)
{
    if (AcceptingInput())
        m_live->session.Send(MessageFrom<RequestSkillPractice>({aId, aBody, std::move(aSkills)}));
}

const PartyRecords::Progress* Game::Host::ProgressFor(PlayerId aSender, CharacterId aId, ActorLife aBody) const
{
    const auto* progress = Find(visits.records.Read().playing, aSender);
    const auto* player = inventory.FindPlayer(aSender);
    if (!progress || !player || !AcceptProgress(progress->account, progress->character, player->body, aId, aBody))
        return nullptr;
    return progress;
}

void Game::Host::RecordPractice(PlayerId aSender, CharacterId aId, ActorLife aBody, const SkillUpdates& aSkills)
{
    const auto* progress = ProgressFor(aSender, aId, aBody);
    if (progress && rewards.Accept(aSender, 0, progress->receivedThrough))
        visits.records.Practice(aSender, aSkills);
}

void Game::Host::RecordFields(PlayerId aSender, const ScriptFieldUpdate& aFields, uint64_t aNow)
{
    const auto* progress = ProgressFor(aSender, aFields.id, aFields.body);
    const bool settled = progress && rewards.Accept(aSender, 0, progress->receivedThrough);
    const auto result =
        progress ? visits.records.ScriptFields(aSender, aFields.quests, settled) : Personal::FieldResult::Invalid;
    if (result == Personal::FieldResult::Invalid || result == Personal::FieldResult::NeedSheet)
        rewards.RefusedFields(session, aSender, result == Personal::FieldResult::NeedSheet ? &aFields : nullptr, aNow);
}

void Game::ReportCharacter(CharacterId aId, ActorLife aBody, CharacterSheet aSheet)
{
    if (!CanApplyTalents(aSheet))
        return;
    RequestCharacterSheet request;
    request.id = aId;
    request.body = aBody;
    request.sheet = std::move(aSheet);
    if (m_live->session.AcceptingInput() &&
        m_live->rewards.Checkpoint(loop, request, m_live->scripts.Input()->pendingFields))
        m_live->session.Send(request);
}

void Game::Host::RecordCharacter(PlayerId aSender, CharacterId aId, ActorLife aBody, const CharacterSheet& aSheet,
                                 uint64_t aThrough)
{
    const auto* progress = ProgressFor(aSender, aId, aBody);
    if (!progress || !CanApplyTalents(aSheet) || !rewards.Accept(aSender, aThrough, progress->receivedThrough))
        return;
    visits.records.UseActorPools(aSender, false);
    // The native base is opaque to the host and can only return to this Steam account.
    // The owning game validates its contents before it touches Skyrim.
    const bool changed = progress->sheet != aSheet;
    if (changed || aThrough)
    {
        auto& record = visits.records.Edit().playing.at(aSender);
        if (aThrough)
            record.receivedThrough = aThrough;
        if (changed)
        {
            record.SetSheet(aSheet);
            time.RecordedSheet(loop, aSender);
            tools.Sheet(loop, aSender, aSheet, inventory.Player(aSender).alive);
        }
    }
}

std::optional<Character> Game::PlayingCharacter(PlayerId aPlayer) const
{
    if (!m_live->host || Paused() || !m_live->host->visits.Playing(aPlayer))
        return {};
    return m_live->host->Current(aPlayer);
}

std::vector<Character> Game::SavedCharacters(uint64_t aAccount) const
{
    std::vector<Character> records;
    if (m_live->host && aAccount && !Paused())
        for (const auto& [id, character] : m_live->host->visits.records.Read().offline)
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
    if (!m_live->host || !selected)
        return false;
    const auto path = SelectAdmission(m_ports.saves != nullptr, m_live->host->actors.CanJoin(selected->body),
                                      m_live->host->crime.Returning(aCharacter.id), m_live->host->Wiped());
    if (path == AdmissionPath::Refuse)
        return false;
    if (path == AdmissionPath::Wait)
        return m_live->host->Wait(aPlayer, aCharacter);
    if (!m_live->host->visits.Enter(aPlayer, std::move(*selected), m_now))
        return false;
    m_live->host->time.Interrupt(loop);
    m_live->host->tools.Enter(loop, aPlayer);
    return true;
}

void Game::Host::Reply(PlayerId aPlayer, const EntryStatus& aReply)
{
    auto* visitor = visits.Reply(aPlayer, aReply);
    if (!visitor)
        return;
    const auto& selected = visitor->selected;
    if (const auto failure = SeatFailure(actors.CanJoin(selected.body)))
        return visits.Leave(aPlayer, failure);

    session.Activate(aPlayer);
    actors.Join(aPlayer, selected.body, selected.alive, true);
    inventory.Join(loop, aPlayer, {selected.body, selected.alive}, selected.bag, BagSource::HostImage);
    tools.Join(loop, aPlayer, selected.body, selected.alive, selected.sheet, actors.Record(selected.body.actor), false);
    // A rewind already placed this character. A voluntary join follows the host even if it moved during transfer.
    Present(aPlayer, visitor);
    visits.Ready(aPlayer, *visitor);
    rewards.Arrived(aPlayer, visits.records.Read().rewards.size());
}

void Game::Install(const WorldSave& aRecords)
{
    const auto& selected = aRecords.characters.front();
    ReplaceGuest(World(), selected.body);
    m_live->rewards.Installed(loop, selected.id, m_live->scripts.Input()->checkpoint);
    const auto seat = RestoreSeat(selected);
    if (seat.fallen)
        m_live->deaths.RestoreDeath(loop, selected.body);
    m_load.Install(selected, m_now);
    for (const auto& actor : aRecords.actors)
        Notice(MessageFrom<NotifyActorRecord>(actor));
    for (const auto& item : aRecords.inventory.objects)
        Notice(MessageFrom<NotifyLooseItem>(item));
    for (const auto& sample : aRecords.bodies)
        if (const auto writer = RestoredBodyWriter(sample.phase, m_hostId))
            Notice(MessageFrom<NotifyBodyTrack>({sample, *writer, true}));
}

bool Game::CanReceivePlayer(CharacterId aCharacter) const
{
    const auto& host = m_live->host;
    return host && CanReceiveSeat(Paused(), host->crime.Returning(aCharacter), host->visits.capture.has_value(),
                                  host->Wiped());
}
} // namespace Coop
