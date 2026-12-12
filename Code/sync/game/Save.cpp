#include <core/Lookup.h>
#include <game/Game.h>
#include <join/rules/Arrival.h>
#include <party/rules/Rewards.h>

namespace Coop
{
Character Game::Host::Current(PlayerId aPlayer) const
{
    const auto& progress = visits.playing.at(aPlayer);
    const auto& taker = inventory.Player(aPlayer);
    return {progress.character,       taker.body, inventory.Contents(aPlayer), visits.story,
            progress.receivedThrough, taker.alive};
}

WorldSave Game::Host::Snapshot(SaveKey aKey) const
{
    WorldSave records;
    records.key = aKey;
    records.story = visits.story;
    records.rewards = visits.rewards;
    for (const auto& [id, character] : visits.offline)
        records.characters.push_back(character);
    for (const auto& [player, progress] : visits.playing)
        records.characters.push_back(Current(player));
    records.inventory = inventory.Snapshot(loop);
    records.actors = actors.Snapshot();
    records.motion = motion.Snapshot();
    records.graphs = graphs.Snapshot();
    return records;
}

bool Game::Grant(Gift aGift)
{
    if (!m_live->host || Paused())
        return false;
    auto& host = *m_live->host;
    auto& visits = host.visits;
    auto holdings = host.inventory.Holdings(aGift.item);
    for (const auto& [player, visitor] : visits.visitors)
    {
        const auto* count = Find(visitor.selected.bag, aGift.item);
        holdings.push_back({player, count ? *count : 0});
    }

    const auto credits = DecideReward(aGift, holdings);
    if (!credits)
        return false;
    visits.rewards.push_back(aGift);
    for (const auto& [player, amount] : *credits)
    {
        if (auto* visitor = Find(visits.visitors, player))
        {
            visitor->selected.bag[aGift.item] += amount;
            ++visitor->selected.receivedThrough;
            continue;
        }
        if (amount)
            host.inventory.Reward(loop, player, {aGift.item, amount});
        ++visits.playing.at(player).receivedThrough;
    }
    return true;
}

SaveResult Game::Saving() const
{
    return m_live->host ? m_live->host->visits.saving : SaveResult::Refused;
}

bool Game::Save()
{
    if (!m_live->host || Paused() || !m_ports.saves)
        return false;
    auto& visits = m_live->host->visits;
    if (visits.capture || !visits.playing.contains(m_hostId))
        return false;
    const SaveKey key{World(), HostOutput(m_live->session).NewAction()};
    visits.capture = Capture{key, {}, m_now};
    visits.saving = SaveResult::Waiting;
    return true;
}

void Game::CaptureSave(Host& aHost)
{
    auto& visits = aHost.visits;
    auto& batch = visits.capture;
    if (!batch || visits.saving == SaveResult::Writing)
        return;
    const SaveBoundary boundary{!aHost.inventory.Accounted(loop, m_live->inventory), !m_live->inventory.Settled(loop),
                                m_ports.saves->CanSave()};
    switch (DecideSave(boundary, batch->since, m_now))
    {
    case SaveStep::Wait:
        visits.saving = SaveResult::Busy;
        return;
    case SaveStep::Expire:
        visits.saving = SaveResult::TimedOut;
        return visits.Reject(batch->recipient, EntryPhase::TimedOut);
    case SaveStep::Capture:
        break;
    }

    const auto key = batch->key;
    const auto records = aHost.Snapshot(key);
    if (!ValidSave(records))
    {
        visits.saving = SaveResult::Failed;
        return visits.Reject(batch->recipient, EntryPhase::Failed);
    }
    if (batch->recipient != PlayerId{})
    {
        const auto& visitor = visits.visitors.at(batch->recipient);
        batch->projection = ForGuest(records, visitor.selected, key);
        m_live->session.Retain(batch->recipient);
    }
    batch->records = WriteRecords(records);
    visits.saving = SaveResult::Writing;
    if (!m_ports.saves->Save(key, batch->records) && batch && batch->key == key)
    {
        visits.saving = SaveResult::Refused;
        visits.Reject(batch->recipient, EntryPhase::Refused);
    }
}
} // namespace Coop
