#include <Intercepts/Loading.h>
#include <LoadGameEvents.h>
#include <Play/Runtime.h>
#include <Play/SaveGate.h>
#include <Play/Storage.h>
#include <SaveLoad.h>
#include <SaveLoadManager.h>
#include <adapters/Saves/Creation.h>
#include <adapters/Saves/Equipment.h>
#include <atomic>
#include <chrono>
#include <core/Posted.h>
#include <game/Game.h>
#include <join/rules/Ordinary.h>
#include <spdlog/spdlog.h>
#include <utility>

namespace Coop::Runtime
{
namespace
{
Storage s_storage;
Posted<LoadEvent> s_events;
std::atomic_bool s_started{};

uint64_t Now()
{
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

void Started(const BGSSaveLoadFile* apFile)
{
    s_started = true;
    const auto* name = apFile && apFile->fileName ? apFile->fileName : "";
    Saves().StartingLoad(name);
    s_events.Post({LoadEvent::Started, name});
}

void Records(WorldRecord aRecord)
{
    s_events.Post({.kind = LoadEvent::Records, .record = std::move(aRecord)});
}
} // namespace

Storage& Saves()
{
    return s_storage;
}

CoSave::Callbacks Serialization()
{
    return {[] {
                if (SaveWrite::Active())
                    return PinnedRecords();
                return Access()->mode == SaveMode::Solo ? Saves().Archive().Solo() : WorldRecord{};
            },
            &Records, [] { s_events.Post({LoadEvent::Revert}); }, &RecordWritten};
}

void WatchStorage()
{
    WatchSaveRequests();
    Hooks::WatchLoads({&Started,
                       [] {
                           PreparingLoad(true);
                           s_events.Post({LoadEvent::Preparing});
                       },
                       [](bool aSuccess) { s_events.Post({LoadEvent::Finished, {}, aSuccess}); }});
}

void ObservedWorld()
{
    s_events.Post({LoadEvent::World});
}

// 442580 runs on the main thread before SKSE reads the sidecar. Overlap file reads with the load.
void Storage::StartingLoad(std::string_view aFile)
{
    m_resumed = false;
    m_loading.reset();
    ForgetWrites();
    if (Access()->mode != SaveMode::Host || Transferring())
        return;
    auto files = Native::Ordinary::Locate(OrdinaryStem(aFile, true));
    if (!files || !CompletePair(files->stamp))
        return;
    m_loading = std::move(files);
    Collect(nullptr, 0);
    if (!m_worker.valid() && (!m_recent || m_recent->job.files != *m_loading))
        Start({*m_loading});
}

Storage::Result Storage::Read(ImageJob aJob)
{
    const auto pair = aJob.files.Read();
    if (!pair || !CompleteGame(pair->game))
        return {};
    const auto section = OrdinaryRecords(pair->coSave);
    if (!section)
        return {};
    if (aJob.serial)
    {
        if (!aJob.records || !MatchesOrdinary(section, aJob.records.get()))
            return {};
        auto prepared = PrepareWorld(*pair);
        if (!aJob.files.Unchanged())
            return {};
        return {std::move(aJob), std::move(prepared)};
    }
    // The ordinary load can finish reading before SKSE. Compare to its archive only at resume.
    if (!section->empty())
        aJob.records = std::make_shared<const std::string>(*section);
    return {std::move(aJob), {ShareWorld(*pair), {}}};
}

void Storage::Start(ImageJob aJob)
{
    try
    {
        m_worker = std::async(std::launch::async, &Storage::Read, std::move(aJob));
    }
    catch (const std::exception& error)
    {
        spdlog::warn("Could not start background save read: {}", error.what());
    }
}

void Storage::Collect(Game* apGame, uint64_t aHost)
{
    if (!m_worker.valid() || m_worker.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    Result result;
    try
    {
        result = m_worker.get();
    }
    catch (const std::exception& error)
    {
        spdlog::warn("Background save read failed: {}", error.what());
        return;
    }
    const auto& job = result.job;
    if (!result.prepared.image)
    {
        spdlog::debug("Could not verify an ordinary save pair for sharing");
        return;
    }
    const bool publish = apGame && MayDistribute(job.serial, job.world, LatestSave(), aHost);
    if (!publish && (!m_loading || job.files != *m_loading))
        return;
    // Keep just the immutable image. The game owns the compressed stream after delivery.
    m_recent = Result{std::move(result.job), {result.prepared.image, {}}};
    if (publish)
        apGame->Distribute(std::move(result.prepared));
}

SharedImage Storage::LoadedWorld()
{
    if (!std::exchange(m_resumed, false) || !m_loading || InvalidRecords() || ChangingWorld() || Transferring())
        return {};
    Collect(nullptr, 0);
    if (!m_recent || m_recent->job.files != *m_loading || !m_loading->Unchanged())
        return {};
    const auto& records = m_recent->job.records;
    const std::string_view section = records ? std::string_view(*records) : std::string_view{};
    if (!MatchesOrdinary(section, Archive().Current().get()))
        return {};
    return m_recent->prepared.image;
}

bool Storage::Idle() const
{
    // Hot reload must not unload a worker's code. Private saves and loads use a separate slot.
    return FreeSlot() && !m_worker.valid();
}

bool Storage::FreeSlot() const
{
    return !Transferring() && !ChangingWorld() && !m_pickup && m_files.BaseName().empty();
}

bool Storage::CanSave() const
{
    return FreeSlot() && !NativeDeletionPending() && m_files.CanSave();
}

bool Storage::Save(SaveKey aKey, const std::string& aRecords)
{
    if (!FreeSlot() || aRecords.empty())
        return false;
    const auto start = Now();
    auto files = TakePrivate(m_files, std::make_shared<const std::string>(aRecords));
    spdlog::info("Party save took {} ms, ESS {} bytes, SKSE {} bytes, wrote records {}", Now() - start,
                 files ? files->game.size() : 0, files ? files->coSave.size() : 0, files.has_value());
    if (!files)
        return false;
    m_pickup = FilePickup{aKey, std::move(files)};
    return true;
}

LoadResult Storage::Load(SaveKey aKey, const NativeSave& aFiles)
{
    if (!FreeSlot())
        return LoadResult::Refused;
    spdlog::debug("Submitting private load, ESS {} bytes, SKSE {} bytes", aFiles.game.size(), aFiles.coSave.size());
    return m_loads.Load(aKey, aFiles, Now(), [this](const NativeSave& aPair) {
        return LoadPrivate(m_files, aPair) ? m_files.BaseName() : std::string_view{};
    });
}

bool Storage::ChangingWorld() const
{
    return m_loads.ChangingWorld() || (!Transferring() && s_started);
}

std::optional<Character> Storage::TakeGuest()
{
    return m_loads.TakeGuest();
}

void Storage::EndVisit()
{
    m_loads.EndVisit();
}

bool Storage::BackUp()
{
    if (!CanSave())
        return false;
    const auto identity = Native::Scratch::CurrentIdentity();
    return identity && m_loads.BackUp(*identity, [this](PartyArchive::Record aRecords) {
        return TakePrivate(m_files, std::move(aRecords));
    });
}

LoadResult Storage::RestoreBackup()
{
    return m_loads.RestoreBackup(*this, FreeSlot(), Now(), &Native::Scratch::RestoreIdentity);
}

void Storage::ForgetBackup()
{
    m_loads.ForgetBackup();
}

LoadResult Storage::Pump(Game* apGame)
{
    LoadGameEvents::Start();
    static bool checkedLoads{};
    if (!checkedLoads && !ChangingWorld() && !Transferring() && Native::Creation::MainMenu() &&
        !Native::Creation::Loading() && BGSSaveLoadManager::Get())
    {
        Native::Scratch::RecoverLoads();
        checkedLoads = true;
    }
    s_started = false;
    if (m_pickup)
    {
        if (apGame)
            apGame->Files(std::move(*m_pickup));
        m_pickup.reset();
    }
    const auto events = s_events.Drain();
    for (const auto& event : events)
    {
        if (event.kind == LoadEvent::Started)
            spdlog::debug("Native load entered, private={}, name matches={}", Transferring(),
                          MatchesTransfer(event.file, m_files.BaseName()));
        else if (event.kind == LoadEvent::Preparing)
            spdlog::debug("Native load preparing");
        else if (event.kind == LoadEvent::Records)
            spdlog::debug("Native load read {} party bytes", event.record.bytes ? event.record.bytes->size() : 0);
        else if (event.kind == LoadEvent::Finished)
            spdlog::debug("Native load returned {}", event.success);
        else if (event.kind == LoadEvent::World)
            spdlog::debug("Native load entered world");
    }
    LoadUpdate update;
    if (!events.empty() || ChangingWorld() || Transferring())
    {
        const auto* game = BGSSaveLoadGame::Get();
        const bool settled = (!game || !game->IsSavingOrLoading()) && !Native::Creation::Loading();
        update = m_loads.Pump(events, {.now = Now(),
                                       .ready = settled && game && Ready(),
                                       .mainMenu = settled && Native::Creation::MainMenu(),
                                       .attached = apGame != nullptr});
        if (update.ordinary == LoadResult::Failed && InvalidRecords())
            spdlog::warn("Party records are unreadable. This save can only be played alone.");
        if (apGame && update.transfer)
            apGame->Loaded(*update.transfer);
    }
    if (!Transferring() && !m_files.BaseName().empty())
        static_cast<void>(m_files.Clear());
    const auto view = Access();
    m_resumed = update.ordinary == LoadResult::Loaded && view->mode == SaveMode::Host;
    if (!m_resumed && !ChangingWorld())
        m_loading.reset();
    if (view->mode != SaveMode::Host)
        m_recent.reset();
    uint64_t host{};
    if (apGame && view->mode == SaveMode::Host && update.ordinary == LoadResult::Playing && !ChangingWorld() &&
        !Transferring() && apGame->World() == WorldId{view->world})
        host = view->world;
    Collect(apGame, host);
    if (host && !m_worker.valid())
    {
        if (auto save = TakeWritten(host))
            Start({std::move(save->files), std::move(save->records), save->receipt.serial, host});
    }
    return update.ordinary;
}

EquipmentRead Storage::Equipment()
{
    return Native::ReadEquipment();
}

EquipmentAccess Storage::Unequip(const Quantity& aWorn)
{
    return Native::UnequipStack(aWorn);
}

EquipmentAccess Storage::Supply(const Quantity& aCarried, const Quantity& aWorn)
{
    return Native::SupplyStack(aCarried, aWorn);
}

EquipmentAccess Storage::Equip(const Quantity& aCarried, const Quantity& aWorn)
{
    return Native::EquipStack(aCarried, aWorn);
}

void Storage::ClearFade()
{
    Native::Scratch::ClearFade();
}
} // namespace Coop::Runtime
