#include <core/Lookup.h>
#include <game/Game.h>
#include <game/GameInput.h>
#include <game/Save.h>
#include <join/PartyArchive.h>
#include <join/rules/Arrival.h>
#include <join/rules/Capture.h>
#include <join/rules/Equipment.h>
#include <join/rules/Restore.h>
#include <join/rules/SaveRequests.h>
#include <party/rules/Delivery.h>
#include <party/rules/Rewards.h>
#include <tools/rules/Chat.h>
#include <utility>

namespace Coop
{
SaveBlock CheckHostSave(const SavePublication& aPublication, const SavePublication::View& aPinned,
                        const GameInput* apInput, std::optional<SaveRequest> aRequest)
{
    if (!CanInspectSave(aPinned.get(), aPublication.Read() == aPinned, apInput && apInput->CanAct()))
        return {SaveFailure::NotReady};
    const auto screens = apInput->screens.load();
    const auto chooser = screens ? screens->WaitingFor() : std::nullopt;
    const auto scripts = apInput->scripts.load();
    const auto result =
        DecideHostSave(chooser, scripts ? std::optional{scripts->SavePending()} : std::nullopt, aRequest);
    if (result.closeGift)
        scripts->RequestGiftClose();
    return result;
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
    if (!SamplePools(aPlayer, session.Local(), aProgress.actorPoolsNewer, aProgress.sheet.has_value(), aActor.alive) ||
        !aProgress.sheet)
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
    const auto image = CaptureImage(visits.capture && visits.capture->loaded);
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
    const auto* current = Find(before.playing, m_hostId);
    const auto grant = PlanGrant(aGift, before.rewards.size(), current != nullptr, current ? current->account : 0,
                                 m_ports.rewards != nullptr);
    if (grant == StoryGrantStep::Reject)
        return false;

    if (grant != StoryGrantStep::CalculateCredits)
    {
        auto& roster = visits.records.Edit();
        roster.rewards.push_back(std::move(aGift));
        auto& local = roster.playing.at(m_hostId);
        ++local.receivedThrough;
        if (grant == StoryGrantStep::RecordAndRead)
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
        const auto apply = CreditReward(cursor, index, visitor != nullptr, static_cast<int32_t>(credit), dress);
        if (apply.step == RewardCreditStep::Wait)
            continue;
        if (apply.step == RewardCreditStep::Project)
            visitor->selected.bag[stack] += apply.amount;
        else if (apply.step == RewardCreditStep::Apply)
            host.inventory.Reward(loop, player, {stack, apply.amount}, dress);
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
        for (unsigned i = 0;; ++i)
        {
            const auto index = progress.receivedThrough;
            const auto step = NextItemCredit(roster.rewards, index, i);
            if (step == RewardCreditStep::Wait)
                break;
            if (step == RewardCreditStep::Offer)
            {
                rewards.Offer(session, player, inventory.Player(player).body, progress.character, index,
                              roster.rewards);
                break;
            }
            const auto& gift = roster.rewards[index];
            const auto credit = PriceItemCredit(gift, inventory.Contents(player));
            if (credit.step == RewardCreditStep::Wait)
                break;
            if (credit.step == RewardCreditStep::Apply)
            {
                inventory.Reward(loop, player, {StackKey{gift.item}, credit.amount}, gift.dress);
            }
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
    const auto slot =
        DecideSlot(Paused(), m_leaveAfterTransfer.has_value(), aHost.visits.Playing(m_hostId),
                   apCapture && !apCapture->records.empty(), apCapture != nullptr, apCapture && apCapture->loaded);
    if (slot == CaptureSlot::Block)
        return false;
    const SaveBoundary boundary{!aHost.inventory.Accounted(loop, m_live->inventory), NativeChangesPending(),
                                slot == CaptureSlot::Bypass || m_ports.saves->CanSave()};
    return DecideSave(boundary, apCapture ? apCapture->since.value_or(m_now) : m_now, m_now) == SaveStep::Capture;
}

std::optional<WorldSave> Game::SavePoint()
{
    if (!m_live->host)
        return {};
    if (PlanArchive(ArchiveUse::Private).interruptGifts)
        m_live->scripts.Input()->InterruptGifts();
    auto& host = *m_live->host;
    const auto& batch = host.visits.capture;
    const bool ready = ReadyToSave(host, batch ? &*batch : nullptr);
    if (!TakeSnapshot(ready, ready && m_live->scripts.Input()->SavePending()))
        return {};
    auto point = host.Snapshot(batch ? batch->key : SaveKey{World(), HostOutput(m_live->session).NewAction()});
    if (const auto failure = CheckSnapshot(point))
    {
        host.visits.Abort(*failure);
        return {};
    }
    return point;
}

GuestSamples Game::Host::Samples(InventoryImage aImage) const
{
    GuestSamples samples;
    for (const auto& [player, progress] : visits.records.Read().playing)
    {
        const auto& actor = inventory.Player(player);
        const auto sample =
            PlanSample(player, session.Local(), aImage, actor.alive, progress.sheet ? &*progress.sheet : nullptr);
        if (!sample.guest)
            continue;
        const auto place = sample.position ? motion.Position(actor.body) : std::nullopt;
        const float played = sample.timers ? time.PlayedSinceSheet(player) : 0.f;
        const auto damage = SampleDamage(player, actor, progress);
        const auto heldDrop = sample.heldDrop ? inventory.HeldDropPose(loop, player) : std::nullopt;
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
    StripDeparturePositions(aPoint.samples);
    return WriteParty(aPoint);
}
} // namespace

PartyArchive::Record PartyArchive::Publish(Game& aHost, bool aLeaving)
{
    const auto archive = PlanArchive(aLeaving ? ArchiveUse::Departure : ArchiveUse::Ordinary);
    if (archive.interruptGifts)
        aHost.ScriptInput()->InterruptGifts();
    auto bytes = aHost.SavingRecords();
    m_samples = bytes ? aHost.SaveSamples() : GuestSamples{};
    if (bytes && archive.foldSamples)
        bytes = DepartureRecords({SaveMode::Host, static_cast<uint64_t>(aHost.World()), bytes, TakeSamples()});
    if (bytes && bytes != Current())
        Replace(bytes);
    return bytes;
}

bool PartyArchive::KeepTimers(const SaveAccess& aLast)
{
    // A voluntary exit already folded the samples into its bytes. Never overwrite a replacement archive.
    if (!PreserveSamples(aLast, Current().get()))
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
    StripPartyPositions(point);
    return records.Publish(version, WriteRecords(point));
}

// The journal and screen describe the ESS the guest will open. A reused save can
// predate the first host update. Projection can wait for native changes to settle.
void Game::Host::RememberStory(const Capture& aSave, const std::vector<uint32_t>& aImages)
{
    const auto revision = quests.Revision();
    for (const auto& [player, _] : aSave.guests)
    {
        auto& visitor = visits.visitors.at(player);
        visitor.journalRevision = revision;
        visitor.screenImages = aImages;
    }
}

void Game::CaptureSave(Host& aHost)
{
    auto& visits = aHost.visits;
    auto& batch = visits.capture;
    if (!batch)
        return;
    if (batch->loaded && !ReuseCapture(aHost.inventory.CanReuseLoadedDrops(loop), aHost.inventory.Contents(m_hostId),
                                       batch->loadedBindings))
        batch->loaded.reset();
    const auto records = SavePoint();
    if (!records)
        return;
    const auto key = records->key;
    if (!batch->loaded)
        aHost.RememberStory(*batch, aHost.scenes.CaptureImages(loop));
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
        if (const auto failure = CheckProjection(bag))
            return visits.Abort(*failure);
        if (bag)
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
    const bool accepted = m_ports.saves->Save(key, batch->records);
    if (const auto failure = CaptureSubmitted(key, accepted, batch ? std::optional{batch->key} : std::nullopt))
        visits.Abort(*failure);
}
} // namespace Coop
