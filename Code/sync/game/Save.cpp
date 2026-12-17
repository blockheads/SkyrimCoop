#include <core/Lookup.h>
#include <game/Game.h>
#include <game/GameInput.h>
#include <game/Save.h>
#include <join/PartyArchive.h>
#include <join/rules/Arrival.h>
#include <join/rules/Equipment.h>
#include <join/rules/Restore.h>
#include <join/rules/SaveRequests.h>
#include <party/rules/Rewards.h>
#include <tools/rules/Chat.h>
#include <utility>

namespace Coop
{
SaveBlock CheckHostSave(const SavePublication& aPublication, const SavePublication::View& aPinned,
                        const GameInput* apInput, std::optional<SaveRequest> aRequest)
{
    if (!aPinned || aPinned->mode != SaveMode::Host || !aPinned->world || aPublication.Read() != aPinned ||
        !apInput || !apInput->CanAct())
        return {SaveFailure::NotReady};
    if (const auto screens = apInput->screens.load())
        if (const auto chooser = screens->WaitingFor())
            return {SaveFailure::Question, *chooser};
    const auto scripts = apInput->scripts.load();
    if (!scripts || scripts->SavePending())
    {
        if (scripts && MayCloseGift(aRequest))
            scripts->RequestGiftClose();
        return {SaveFailure::NotReady};
    }
    return {};
}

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

std::optional<PoolDamage> Game::Host::SampleDamage(PlayerId aPlayer, const Taker& aActor,
                                                   const PartyRecords::Progress& aProgress) const
{
    if (!aProgress.actorPoolsNewer || !aProgress.sheet || !aActor.alive || aPlayer == session.Local())
        return {};
    return GuestDamage(aPlayer, aActor.body, *aProgress.sheet, actors.Record(aActor.body.actor));
}

Character Game::Host::Current(PlayerId aPlayer) const
{
    auto result = Reported(aPlayer);
    const auto& progress = visits.records.Read().playing.at(aPlayer);
    if (const auto damage = SampleDamage(aPlayer, inventory.Player(aPlayer), progress); damage && result.sheet)
        result.sheet->personal.damage = *damage;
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
    const auto image = visits.capture && visits.capture->loaded ? InventoryImage::Loaded : InventoryImage::Fresh;
    (void)ApplyGuestSamples(records, Samples(image));
    records.inventory = inventory.Snapshot(loop, image);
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
    return Grant(std::move(aGift), GrantCause::Story);
}

bool Game::Grant(Gift aGift, GrantCause aCause, std::optional<std::string> aFormName)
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
    if (AnnounceGift(aCause, stack.base, *credits))
    {
        if (!aFormName)
            aFormName = m_ports.inventory.DescribeItem(stack.base, ItemNames::All).name;
        host.tools.PartyItem(loop, stack, *aFormName, {});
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
    return !m_live->NativeSettled() || (m_ports.copies && m_ports.copies->Deleting());
}

bool Game::ReadyToSave(const Host& aHost, const Capture* apCapture) const
{
    if (Paused() || m_leaveAfterTransfer || !aHost.visits.Playing(m_hostId))
        return false;
    if (apCapture && !apCapture->records.empty())
        return false;
    // Only a fresh private capture needs Skyrim's scratch slot. Visits expires the wait on the serial update.
    const SaveBoundary boundary{!aHost.inventory.Accounted(loop, m_live->inventory), NativeChangesPending(),
                                !apCapture || apCapture->loaded || m_ports.saves->CanSave()};
    return DecideSave(boundary, apCapture ? apCapture->since.value_or(m_now) : m_now, m_now) == SaveStep::Capture;
}

std::optional<WorldSave> Game::SavePoint()
{
    if (!m_live->host)
        return {};
    m_live->scripts.Input()->InterruptGifts();
    auto& host = *m_live->host;
    const auto& batch = host.visits.capture;
    if (!ReadyToSave(host, batch ? &*batch : nullptr) || m_live->scripts.Input()->SavePending())
        return {};
    auto point = host.Snapshot(batch ? batch->key : SaveKey{World(), HostOutput(m_live->session).NewAction()});
    if (!ValidSave(point))
    {
        host.visits.Abort(EntryPhase::Failed);
        return {};
    }
    return point;
}

GuestSamples Game::Host::Samples(InventoryImage aImage) const
{
    const bool ordinarySave = aImage == InventoryImage::Ordinary;
    GuestSamples samples;
    for (const auto& [player, progress] : visits.records.Read().playing)
    {
        if (player == session.Local())
            continue;
        const auto& actor = inventory.Player(player);
        const auto place = actor.alive || !ordinarySave ? motion.Position(actor.body) : std::nullopt;
        const float played = progress.sheet && HasActorTimers(*progress.sheet) ? time.PlayedSinceSheet(player) : 0.f;
        const auto damage = SampleDamage(player, actor, progress);
        // Private captures already copy the live pose in inventory.Snapshot.
        const auto heldDrop = ordinarySave ? inventory.HeldDropPose(loop, player) : std::nullopt;
        if (place || played > 0 || damage || heldDrop)
            samples.push_back({progress.character, progress.account, actor.body, place, played, damage, heldDrop});
    }
    return samples;
}

GuestSamples Game::SaveSamples() const
{
    return m_live->host && !Paused() ? m_live->host->Samples(InventoryImage::Ordinary) : GuestSamples{};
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
    if (aLeaving)
        aHost.ScriptInput()->InterruptGifts();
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
    if (!m_live->host || !m_live->scripts.Input()->PreparePublication(ReadyToSave(*m_live->host)))
        return {};
    auto& host = *m_live->host;
    auto& records = host.visits.records;
    const auto version = host.inventory.SaveVersion();
    if (auto cached = records.Cached(version))
        return cached;
    // A save pins the guest's position, held object, pool damage and timers separately from these records.
    auto point = host.Party({World(), HostOutput(m_live->session).NewAction()});
    point.inventory = host.inventory.Snapshot(loop, InventoryImage::Ordinary);
    if (!ValidSave(point))
        return {};
    for (auto& character : point.characters)
        character.position.reset();
    return records.Publish(version, WriteRecords(point));
}

// The journal and screen describe the ESS the guest will open. A reused save can
// predate the first host update. Projection can wait for native changes to settle.
void Game::Host::RememberStory(const Capture& aSave, const std::vector<uint32_t>& aImages, uint32_t aControls)
{
    const auto revision = quests.Revision();
    for (const auto& [player, _] : aSave.guests)
    {
        auto& visitor = visits.visitors.at(player);
        visitor.journalRevision = revision;
        visitor.screenImages = aImages;
        visitor.screenControls = aControls;
    }
}

void Game::CaptureSave(Host& aHost)
{
    auto& visits = aHost.visits;
    auto& batch = visits.capture;
    if (!batch)
        return;
    // Rebuilding ordinary counts cannot recreate a quest list that moved out of a chest.
    if (batch->loaded && (!aHost.inventory.CanReuseLoadedDrops(loop) ||
                          WorldBindings(aHost.inventory.Contents(m_hostId)) != batch->loadedBindings))
        batch->loaded.reset();
    const auto records = SavePoint();
    if (!records)
        return;
    const auto key = records->key;
    if (!batch->loaded)
        aHost.RememberStory(*batch, aHost.scenes.CaptureImages(loop), Screen()->SavedControls());
    for (auto& [player, projection] : batch->guests)
    {
        auto& visitor = visits.visitors.at(player);
        auto& selected = visitor.selected;
        const auto* saved = Find(visits.records.Read().offline, selected.id);
        std::set<ItemId> keys;
        for (const auto& [item, _] : selected.bag)
            if (!item.HasBinding() && m_ports.inventory.DescribeItem(item.base, ItemNames::None).key)
                keys.insert(item.base);
        RetainKeys(selected.bag, saved ? &saved->bag : nullptr,
                   std::span(records->rewards).first(selected.receivedThrough), std::move(keys));
        auto bag = ArrivalBag(std::move(selected.bag), aHost.inventory.Contents(m_hostId), saved != nullptr);
        if (!bag)
            return visits.Abort(EntryPhase::Failed);
        visitor.selected.bag = std::move(*bag);
        projection = ForGuest(*records, visitor.selected, visitor.status.key);
        projection.bodies = aHost.physics.PendingRests();
        m_live->session.Retain(player);
    }
    // An earlier visitor may still be loading its own file. Keep everything after its key.
    auto oldest = key.action;
    for (const auto& [_, visitor] : visits.visitors)
        if (visitor.status.key.action < oldest)
            oldest = visitor.status.key.action;
    aHost.objects.Saved(loop, oldest);
    if (batch->loaded)
        return visits.Stage(std::move(batch->loaded));
    batch->records = WriteRecords(*records);
    if (!m_ports.saves->Save(key, batch->records) && batch && batch->key == key)
        visits.Abort(EntryPhase::Refused);
}
} // namespace Coop
