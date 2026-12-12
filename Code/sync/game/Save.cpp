#include <core/Lookup.h>
#include <game/Game.h>
#include <join/PartyArchive.h>
#include <join/rules/Arrival.h>
#include <join/rules/Equipment.h>
#include <join/rules/Restore.h>
#include <join/rules/SaveRequests.h>
#include <party/rules/Rewards.h>
#include <utility>

namespace Coop
{
Character Game::Host::Reported(PlayerId aPlayer) const
{
    const auto& roster = visits.records.Read();
    const auto& progress = roster.playing.at(aPlayer);
    const auto& taker = inventory.Player(aPlayer);
    return {progress.character,
            taker.body,
            inventory.Contents(aPlayer),
            roster.story,
            progress.receivedThrough,
            taker.alive,
            progress.account,
            progress.sheet};
}

Character Game::Host::Current(PlayerId aPlayer) const
{
    auto result = Reported(aPlayer);
    (void)AdvanceActorTimers(result, time.PlayedSinceSheet(aPlayer));
    return result;
}

WorldSave Game::Host::Party(SaveKey aKey) const
{
    const auto& roster = visits.records.Read();
    WorldSave records;
    records.key = aKey;
    records.story = roster.story;
    records.player = roster.playing.at(session.Local()).character;
    records.rewards = roster.rewards;
    for (const auto& [id, character] : roster.offline)
        records.characters.push_back(character);
    for (const auto& [player, _] : roster.playing)
        records.characters.push_back(Reported(player));
    followers.Save(records);
    return records;
}

WorldSave Game::Host::Snapshot(SaveKey aKey) const
{
    auto records = Party(aKey);
    (void)ApplyGuestSamples(records, Samples(false));
    records.inventory = inventory.Snapshot(loop);
    records.actors = actors.Snapshot();
    records.motion = motion.Snapshot();
    records.graphs = graphs.Snapshot();
    records.bodies = physics.Snapshot();
    return records;
}

std::optional<SharedImage> Game::Distribution() const
{
    if (!m_live->host || Paused())
        return {};
    return m_live->host->visits.Distribution();
}

TransferStats Game::Transfer() const
{
    auto result = m_load.Transfer();
    if (m_live->host)
    {
        result.superseded = m_live->host->visits.Superseded();
        result.deferred = m_live->host->visits.Deferred();
    }
    return result;
}

void Game::Distribute(PreparedWorld aSave)
{
    if (m_live->host && !Paused())
        m_live->host->visits.Distribute(std::move(aSave));
}

bool Game::Grant(Gift aGift)
{
    if (!m_live->host || Paused())
        return false;
    auto& host = *m_live->host;
    auto& visits = host.visits;
    const auto& before = visits.records.Read();
    if (before.rewards.size() >= 1000000 || !before.playing.contains(m_hostId) || !ValidGift(aGift))
        return false;

    if (aGift.change)
    {
        // The original world call ran once on the host's own player, even for a guest's quest.
        auto& roster = visits.records.Edit();
        roster.rewards.push_back(std::move(aGift));
        auto& local = roster.playing.at(m_hostId);
        ++local.receivedThrough;
        if (m_ports.rewards && local.account)
            host.rewards.Changed();
        return true;
    }

    std::vector<Holding> holdings;
    for (const auto player : host.inventory.JoinOrder())
    {
        const auto cursor = before.playing.at(player).receivedThrough;
        holdings.push_back({player, PendingBalance(host.inventory.Contents(player), aGift, before.rewards, cursor)});
    }
    for (const auto& [player, visitor] : visits.visitors)
    {
        const auto& arriving = visitor.selected;
        holdings.push_back({player, PendingBalance(arriving.bag, aGift, before.rewards, arriving.receivedThrough)});
    }

    const auto credits = DecideReward(aGift, holdings);
    if (!credits)
        return false;
    auto& roster = visits.records.Edit();
    const auto index = roster.rewards.size();
    const StackKey stack{aGift.item};
    const bool dress = aGift.dress;
    roster.rewards.push_back(std::move(aGift));
    for (const auto& [player, credit] : *credits)
    {
        auto* visitor = Find(visits.visitors, player);
        auto& cursor = visitor ? visitor->selected.receivedThrough : roster.playing.at(player).receivedThrough;
        if (cursor != index)
            continue; // An earlier award needs this player's installed character first.
        const auto amount = static_cast<int32_t>(credit);
        if (visitor && amount)
            visitor->selected.bag[stack] += amount;
        else if (!visitor && (amount || dress))
            host.inventory.Reward(loop, player, {stack, amount}, dress);
        ++cursor;
    }
    return true;
}

void Game::Host::DeliverRewards()
{
    const auto& roster = visits.records.Read();
    for (const auto& [player, progress] : roster.playing)
    {
        // Bound a long item tail after a native grant. Never walk already applied history.
        for (unsigned i = 0; i < 32 && progress.receivedThrough < roster.rewards.size(); ++i)
        {
            const auto index = progress.receivedThrough;
            const auto& gift = roster.rewards[index];
            if (gift.change)
            {
                rewards.Offer(session, player, inventory.Player(player).body, progress.character, index, roster.rewards);
                break;
            }
            const auto count = RewardBalance(inventory.Contents(player), gift);
            const auto next = RewardCount(count, gift);
            if (!next)
                break;
            if (*next != count || gift.dress)
                inventory.Reward(loop, player, {StackKey{gift.item}, *next - count}, gift.dress);
            ++visits.records.Edit().playing.at(player).receivedThrough;
        }
    }
}

bool Game::NativeChangesPending() const
{
    return !m_live->Settled() || (m_ports.copies && m_ports.copies->Deleting());
}

std::optional<WorldSave> Game::SaveBase(const Host& aHost)
{
    if (!aHost.visits.Playing(m_hostId) || !aHost.inventory.Accounted(loop, m_live->inventory) || NativeChangesPending())
        return {};
    auto records = aHost.Party({World(), HostOutput(m_live->session).NewAction()});
    if (!ValidSave(records))
        return {};
    return records;
}

std::optional<WorldSave> Game::SavePoint()
{
    if (!m_live->host || Paused() || m_leaveAfterTransfer)
        return {};
    const auto& host = *m_live->host;
    auto point = SaveBase(host);
    if (point)
        (void)ApplyGuestSamples(*point, host.Samples(false));
    return point;
}

GuestSamples Game::Host::Samples(bool aLivingPositionsOnly) const
{
    GuestSamples samples;
    for (const auto& [player, progress] : visits.records.Read().playing)
    {
        if (player == session.Local())
            continue;
        const auto& actor = inventory.Player(player);
        const auto place = actor.alive || !aLivingPositionsOnly ? motion.Position(actor.body) : std::nullopt;
        const float played = progress.sheet && HasActorTimers(*progress.sheet) ? time.PlayedSinceSheet(player) : 0.f;
        if (place || played > 0)
            samples.push_back({progress.character, progress.account, actor.body, place, played});
    }
    return samples;
}

GuestSamples Game::SaveSamples() const
{
    return m_live->host && !Paused() ? m_live->host->Samples(true) : GuestSamples{};
}

namespace
{
PartyArchive::Record DepartureRecords(SaveAccess aPoint)
{
    // A later solo save copies this version verbatim. Keep timers as of departure, without a live position.
    for (auto& sample : aPoint.samples)
        sample.place.reset();
    return WriteParty(aPoint);
}
} // namespace

PartyArchive::Record PartyArchive::Publish(Game& aHost, bool aLeaving)
{
    auto bytes = aHost.SavingRecords();
    m_samples = bytes ? aHost.SaveSamples() : GuestSamples{};
    if (bytes && aLeaving)
        bytes = DepartureRecords({SaveMode::Host, static_cast<uint64_t>(aHost.World()), bytes, TakeSamples()});
    if (bytes && bytes != Current())
        Replace(bytes);
    return bytes;
}

bool PartyArchive::KeepTimers(const SaveAccess& aLast)
{
    // A voluntary exit already folded the samples into its bytes. Never overwrite a replacement archive.
    if (aLast.samples.empty() || aLast.records != Current())
        return true;
    auto bytes = DepartureRecords(aLast);
    if (!bytes)
        return false;
    if (bytes != aLast.records)
        Replace(std::move(bytes));
    return true;
}

std::shared_ptr<const std::string> Game::SavingRecords()
{
    if (!m_live->host || Paused() || m_leaveAfterTransfer)
        return {};
    auto& host = *m_live->host;
    auto& records = host.visits.records;
    const auto version = host.inventory.RosterVersion();
    if (auto cached = records.Cached(version))
    {
        if (!NativeChangesPending() && host.inventory.Accounted(loop, m_live->inventory))
            return cached;
        return {};
    }
    // Movement and elapsed time are pinned separately. The cache always holds the reported timers.
    auto point = SaveBase(host);
    if (!point)
        return {};
    for (auto& character : point->characters)
        character.position.reset();
    return records.Publish(version, WriteRecords(*point));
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
    if (visits.capture || !visits.Playing(m_hostId))
        return false;
    const SaveKey key{World(), HostOutput(m_live->session).NewAction()};
    visits.capture = Capture{key, m_now};
    visits.saving = SaveResult::Waiting;
    return true;
}

void Game::CaptureSave(Host& aHost)
{
    auto& visits = aHost.visits;
    auto& batch = visits.capture;
    if (!batch || visits.saving == SaveResult::Writing)
        return;
    const SaveBoundary boundary{!aHost.inventory.Accounted(loop, m_live->inventory), NativeChangesPending(),
                                batch->loaded || m_ports.saves->CanSave()};
    switch (DecideSave(boundary, batch->since.value_or(m_now), m_now))
    {
    case SaveStep::Wait:
        visits.saving = SaveResult::Busy;
        return;
    case SaveStep::Expire:
        return visits.Abort(SaveResult::TimedOut, EntryPhase::TimedOut);
    case SaveStep::Capture:
        break;
    }

    const auto key = batch->key;
    const auto records = aHost.Snapshot(key);
    if (!ValidSave(records))
        return visits.Abort(SaveResult::Failed, EntryPhase::Failed);
    for (auto& [player, projection] : batch->guests)
    {
        auto& visitor = visits.visitors.at(player);
        auto& selected = visitor.selected;
        const auto* saved = Find(visits.records.Read().offline, selected.id);
        std::set<ItemId> keys;
        for (const auto& [item, _] : selected.bag)
            if (!item.HasBinding() && m_ports.inventory.IsKey(item.base))
                keys.insert(item.base);
        RetainKeys(selected.bag, saved ? &saved->bag : nullptr,
                   std::span(records.rewards).first(selected.receivedThrough), std::move(keys));
        auto bag = ArrivalBag(std::move(selected.bag), aHost.inventory.Contents(m_hostId), saved != nullptr);
        if (!bag)
            return visits.Abort(SaveResult::Failed, EntryPhase::Failed);
        visitor.selected.bag = std::move(*bag);
        projection = ForGuest(records, visitor.selected, visitor.status.key);
        projection.bodies = aHost.physics.PendingRests();
        visitor.journalRevision = aHost.quests.Revision();
        m_live->session.Retain(player);
    }
    if (!batch->guests.empty())
    {
        // An earlier visitor may still be loading its own file. Keep everything after its key.
        auto oldest = key.action;
        for (const auto& [_, visitor] : visits.visitors)
            if (visitor.status.key.action < oldest)
                oldest = visitor.status.key.action;
        aHost.objects.Saved(loop, oldest);
    }
    if (batch->loaded)
        return visits.Stage(std::move(batch->loaded));
    batch->records = WriteRecords(records);
    visits.saving = SaveResult::Writing;
    if (!m_ports.saves->Save(key, batch->records) && batch && batch->key == key)
        visits.Abort(SaveResult::Refused, EntryPhase::Refused);
}
} // namespace Coop
