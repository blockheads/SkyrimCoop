#include <Messages/ArrivalMessages.h>
#include <chrono>
#include <join/WorldLoad.h>
#include <join/rules/Arrival.h>
#include <join/rules/Ordinary.h>
#include <join/rules/Restore.h>
#include <utility>

namespace Coop
{
bool WorldLoad::Paused() const
{
    if (m_install && m_install->Current() != Installation::Step::Inventory &&
        m_install->Current() != Installation::Step::Finished)
        return true;
    return m_loading == LoadResult::Requested || m_loading == LoadResult::Pending ||
           m_loading == LoadResult::Reverting || m_loading == LoadResult::Failed;
}

bool WorldLoad::CanEnter(WorldId aWorld) const
{
    // A later transition in the same receive pass can still replace an unsubmitted guest image.
    const bool queued = !m_host && m_loading == LoadResult::Requested;
    return (queued || !Paused()) && aWorld != WorldId{} && !m_used.contains(aWorld);
}

bool WorldLoad::CanFollow(const Session& aSession, const Reload& aOrder, ActorLife aLocal) const
{
    if (m_host || !CanEnter(aOrder.world) || aOrder.body != aLocal)
        return false;
    if (!m_choice)
        return true;
    // The seat stays fixed. A respawn may advance its life only after admission.
    if (aLocal.actor != m_body.actor || aLocal.life == LifeId{})
        return false;
    if (m_entry.phase == EntryPhase::Ready)
        return true;
    if (aLocal != m_body)
        return false;
    // The host can accept Installed and move on before Ready reaches the guest.
    if (m_entry.phase == EntryPhase::Installed)
        return true;
    // Before installation only wipe waiters and guests already following a load can change worlds.
    return (m_entry.phase == EntryPhase::Waiting || m_entry.phase == EntryPhase::Transfer) &&
           (aSession.ChatOnly() || aSession.World() != m_choice->world);
}

bool WorldLoad::Request(Session& aSession, WorldId aNext, NativeSave aFiles, const CharacterRoster& aPlaying,
                        ReloadContext aContext)
{
    if (!m_host || !m_port || !CanEnter(aNext) || !CompleteGame(aFiles.game))
        return false;
    auto records = ReadRecords(aFiles);
    if (!records || records->key.world == aNext)
        return false;
    auto roster = ResolveRoster(*records, aPlaying, aContext);
    if (!roster)
        return false;
    const SaveKey key{aSession.World(), HostOutput(aSession).NewAction()};
    m_load = LoadJob{key, aNext, std::move(aFiles), std::move(*records), std::move(*roster)};
    aSession.SetPlaying(false);
    m_loading = LoadResult::Requested;
    return true;
}

std::optional<BagInstall> WorldLoad::BetweenFrames(Session& aSession, uint64_t aNow)
{
    if (std::exchange(m_clearFade, false))
        m_port->ClearFade();
    if (m_loading == LoadResult::Requested && m_load)
    {
        m_loading = LoadResult::Pending;
        Observe({m_load->key, m_port->Load(m_load->key, m_load->files)});
    }
    if (!m_install || m_loading != LoadResult::Loaded)
        return {};
    auto bag = m_install->Apply(*m_port, aNow, m_placement);
    if (m_install->Current() == Installation::Step::Failed)
    {
        m_problem = m_install->Problem();
        Fail();
        if (!m_host)
        {
            Respond(aSession, EntryPhase::Failed);
            Depart(aSession);
        }
        m_install.reset();
    }
    return bag;
}

std::optional<LoadJob> WorldLoad::Complete(Session& aSession)
{
    FinishAhead(aSession);
    for (const auto& report : m_observations.Drain())
    {
        if (!m_load || m_load->key != report.key || m_loading == LoadResult::Requested)
            continue;
        switch (ResolveLoad(m_loading, report.result))
        {
        case LoadStep::Ignore:
            continue;
        case LoadStep::Wait:
            m_loading = report.result;
            continue;
        case LoadStep::Resume:
            m_clearFade = true;
            m_loading = LoadResult::Refused;
            if (m_host)
                aSession.SetPlaying(true);
            else
                Respond(aSession, EntryPhase::Refused);
            break;
        case LoadStep::Stop:
            Fail();
            if (!m_host)
            {
                static_cast<void>(aSession.Outgoing());
                Respond(aSession, EntryPhase::Failed);
                Depart(aSession);
            }
            break;
        case LoadStep::Replace:
            m_loading = LoadResult::Loaded;
            return std::exchange(m_load, {});
        }
        m_load.reset();
    }
    return {};
}

void WorldLoad::Depart(Session& aSession)
{
    // Two host loads can finish before the transport sends either world transition.
    for (auto& packet : aSession.Outgoing())
        m_departing.push_back(std::move(packet));
}

std::vector<Packet> WorldLoad::Outgoing(Session& aSession, uint64_t aNow)
{
    auto result = std::exchange(m_departing, {});
    if (!m_host && ReportLoading(m_entry.phase, m_loading, m_lastReport, aNow))
    {
        // Echo this image's Transfer while Skyrim loads. Only Installed can admit the guest.
        aSession.Send(MessageFrom<RequestEntry>(m_entry));
        m_lastReport = aNow;
    }
    else if (Paused())
        return result;
    for (auto& packet : aSession.Outgoing())
        result.push_back(std::move(packet));
    return result;
}

void WorldLoad::Replaced(WorldId aWorld)
{
    m_used.insert(aWorld);
    m_prefetch = {};
    m_lastReport.reset();
    m_install.reset();
    m_assembly = {};
}

void WorldLoad::Offer(Session& aSession)
{
    aSession.Send(MessageFrom<SaveHeldRequest>({m_library.Held()}));
}

void WorldLoad::Begin(Session& aSession, const std::optional<GuestChoice>& aChoice)
{
    if (aChoice)
        m_choice = aChoice;
    aSession.SetPlaying(false);
    Offer(aSession);
}

void WorldLoad::AwaitImage(Session& aSession, ActorLife aBody)
{
    m_load.reset();
    m_body = aBody;
    Offer(aSession);
    m_loading = LoadResult::Playing;
    m_entry = {{aSession.World(), {}}};
    Respond(aSession, EntryPhase::Waiting);
}

void WorldLoad::Install(Character aSelected, uint64_t aNow)
{
    // Skyrim has already restored the host's own character from the chosen save.
    if (m_host)
    {
        aSelected.sheet.reset();
        aSelected.position.reset();
    }
    m_problem = {};
    m_install.emplace(std::move(aSelected), aNow);
}

void WorldLoad::Finish(Session& aSession, bool aSettled)
{
    if (!m_install || !aSettled)
        return;
    m_install->InventorySettled();
    if (m_install->Current() == Installation::Step::Finished)
    {
        m_install.reset();
        if (!m_host)
            Respond(aSession, EntryPhase::Installed);
    }
}

void WorldLoad::Respond(Session& aSession, EntryPhase aPhase)
{
    m_entry.phase = aPhase;
    aSession.Send(MessageFrom<RequestEntry>(m_entry));
}

void WorldLoad::Receive(Session& aSession, const EntryStatus& aStatus)
{
    if (m_host || aSession.ChatOnly())
        return;
    switch (DecideEntry(aSession.World(), m_entry, aStatus))
    {
    case EntryStep::Ignore:
        return;
    case EntryStep::Advance:
        if (aStatus.phase == EntryPhase::Transfer)
        {
            m_stats.payloadBytes = 0;
            m_stats.fromStore = m_stats.againstHeld = m_stats.retried = false;
            m_assembly = {};
        }
        aSession.SetPlaying(aStatus.phase == EntryPhase::Ready);
        m_entry = aStatus;
        if (aStatus.phase == EntryPhase::Ready)
            Offer(aSession);
        return;
    case EntryStep::Discard:
        aSession.SetPlaying(false);
        // The last chunk and a timeout can be waiting in the very same receive queue.
        if (m_loading == LoadResult::Requested)
        {
            m_load.reset();
            m_loading = LoadResult::Playing;
        }
        m_entry = aStatus;
        m_assembly = {};
        m_install.reset();
        return;
    }
}

void WorldLoad::ReceiveAhead(const NotifySaveChunk& aChunk)
{
    if (!aChunk.Offset && !m_assembly.Get().Data.empty())
        ++m_stats.aheadDropped;
    if (!m_assembly.Add(aChunk))
    {
        if (!aChunk.Offset || !m_assembly.Get().Data.empty())
            ++m_stats.aheadDropped;
        m_assembly = {};
        return;
    }
    if (!m_assembly.Complete())
        return;
    auto stream = m_assembly.Take();
    if (!m_port || m_prefetch.result.valid())
    {
        ++m_stats.aheadDropped;
        return;
    }
    auto base = m_library.Lookup(stream.Base);
    const auto bytes = stream.Data.size();
    auto result = m_port->UnpackWorld(std::move(stream), base);
    if (result.valid())
        m_prefetch = {std::move(result), std::move(base), bytes};
    else
        ++m_stats.aheadDropped;
}

void WorldLoad::FinishAhead(Session& aSession)
{
    if (!m_prefetch.result.valid() || m_prefetch.result.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    const auto finished = std::exchange(m_prefetch, {});
    const auto& result = finished.result.get();
    if (result.image)
    {
        m_library.Keep(result.image);
        m_stats.aheadBytes += finished.bytes;
        ++m_stats.ahead;
    }
    else
    {
        const auto& base = finished.base;
        if (result.invalidBase && base && m_library.Lookup(base->Id) == base)
            m_library.Forget(base->Id);
        ++m_stats.aheadDropped;
    }
    if (aSession.AcceptingInput() && !m_load && !m_install)
        Offer(aSession);
}

void WorldLoad::Receive(Session& aSession, const NotifySaveChunk& aChunk)
{
    if (m_host || aSession.ChatOnly())
        return;
    if (aChunk.Ahead)
    {
        if (aSession.AcceptingInput() && !m_load && !m_install)
            return ReceiveAhead(aChunk);
        if (!aChunk.Offset)
            ++m_stats.aheadDropped;
        return;
    }
    if (m_load || m_install || m_entry.phase != EntryPhase::Transfer || aChunk.Save != m_entry.digest)
        return;
    if (!m_port || !m_assembly.Add(aChunk))
        return Respond(aSession, EntryPhase::Failed);
    if (!m_assembly.Complete())
        return;
    ReceiveImage(aSession, m_assembly.Get());
    m_assembly = {};
}

void WorldLoad::ReceiveImage(Session& aSession, const SaveTransfer::Stream& aStream)
{
    const auto base = m_library.Verified(aStream.Base);
    auto image = OpenImage(aStream, base);
    if (!image)
    {
        if (aStream.Base.empty() || m_stats.retried)
            return Respond(aSession, EntryPhase::Failed);
        m_stats.retried = true;
        aSession.Send(MessageFrom<RequestEntry>({m_entry.key, EntryPhase::MissingBase, m_entry.digest}));
        return;
    }
    auto records = ReadRecords(image->files);
    if (!records || !MatchesGuest(*records, m_entry.key, m_body, m_choice) || !CompleteGame(image->files.game))
        return Respond(aSession, EntryPhase::Failed);
    m_stats.fromStore = image->reused;
    m_stats.againstHeld = !image->reused && base != nullptr;
    m_stats.payloadBytes = image->reused ? 0 : aStream.Data.size();
    m_library.Keep(std::move(image->shared));
    m_load = LoadJob{m_entry.key, aSession.World(), std::move(image->files), std::move(*records)};
    m_loading = LoadResult::Requested;
}
} // namespace Coop
