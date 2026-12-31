#include <Intercepts/Loading.h>
#include <LoadGameEvents.h>
#include <Play/Inputs.h>
#include <Play/Runtime.h>
#include <Play/SaveGate.h>
#include <Play/Storage.h>
#include <PluginOwner.h>
#include <SaveLoad.h>
#include <SaveLoadManager.h>
#include <Utils.h>
#include <adapters/Saves/Creation.h>
#include <adapters/Saves/Equipment.h>
#include <adapters/Scenes/PlayerScreen.h>
#include <atomic>
#include <chrono>
#include <core/Posted.h>
#include <game/Game.h>
#include <join/Images.h>
#include <join/rules/Ordinary.h>
#include <scenes/rules/Screen.h>
#include <spdlog/spdlog.h>
#include <utility>

namespace Coop::Runtime
{
namespace
{
auto s_storage = MakePluginOwner<Storage>();
Posted<LoadEvent> s_events;
std::atomic_bool s_started{};

// A callback from a retiring world must never write into the next load's observations.
struct LoadChanges
{
    Posted<uint32_t> resets;
    std::atomic_bool playerTransfer;
};
std::atomic<std::shared_ptr<LoadChanges>> s_changes;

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

void LoadingQuestReset(uint32_t aQuest)
{
    if (const auto changes = s_changes.load())
        changes->resets.Post(aQuest);
}

void LoadingPlayerTransfer()
{
    if (const auto changes = s_changes.load())
        changes->playerTransfer = true;
}

Storage& Saves()
{
    return *s_storage;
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
                           WithdrawHostSaves();
                           PreparingLoad(true);
                           s_events.Post({LoadEvent::Preparing});
                       },
                       [](bool aSuccess) { Saves().FinishedLoad(aSuccess); }});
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
    s_changes.store(nullptr);
    ForgetWrites();
    if (Access()->mode != SaveMode::Host || Transferring())
        return;
    m_loading.emplace();
    s_changes.store(std::make_shared<LoadChanges>());
    auto files = Native::Ordinary::Locate(OrdinaryStem(aFile, true));
    if (!files || !CompletePair(files->stamp))
        return;
    m_loading->files = std::move(files);
    Collect(nullptr, 0);
    ReadLoading();
}

void Storage::FinishedLoad(bool aSuccess)
{
    // 442580 has restored the image list on the main thread. A hold can end before Ready().
    if (aSuccess && m_loading && m_loading->files)
        m_loading->screenImages = CapturedImages(Native::ReadScreenImages());
    s_events.Post({LoadEvent::Finished, {}, aSuccess});
}

void Storage::ReadLoading()
{
    if (!m_loading || !m_loading->files || m_worker.valid() || m_loading->attempted)
        return;
    m_loading->attempted = true;
    Start({*m_loading->files}, {}, {});
}

Storage::Result Storage::Read(ImageJob aJob, const PartyArchive::Record& aRecords, SharedImage aBase)
{
    const auto pair = aJob.files.Read();
    if (!pair)
        return {};
    // File stamps guard the duration of this read. Only the bytes can identify
    // an older world, including changes made by another plugin in the co-save.
    if (!aJob.serial)
        return {std::move(aJob), ReadOrdinaryImage(*pair)};

    if (!aRecords || !CompleteGame(pair->game) || !MatchesOrdinary(OrdinaryRecords(pair->coSave), aRecords.get()))
        return {};
    auto prepared = PrepareWorld(*pair, aBase);
    if (!prepared.image || !aJob.files.Unchanged())
        return {};
    if (aBase && prepared.image->Id == aBase->Id)
        prepared = {std::move(aBase), {}};
    return {std::move(aJob), {std::move(prepared.image), {}}, std::move(prepared.stream)};
}

void Storage::Start(ImageJob aJob, PartyArchive::Record aRecords, SharedImage aBase)
{
    try
    {
        m_worker = std::async(std::launch::async, &Storage::Read, std::move(aJob), std::move(aRecords),
                              std::move(aBase));
    }
    catch (const std::exception& error)
    {
        spdlog::warn("Could not start background save read: {}", error.what());
    }
}

PendingImage Storage::UnpackWorld(SaveTransfer::Stream aStream, SharedImage aBase)
{
    if (m_unpack.valid())
        return {};
    // The worker owns only bytes. Closing a visit drops its interest without waiting for the decode.
    try
    {
        m_unpack = std::async(std::launch::async, [stream = std::move(aStream), base = std::move(aBase)] {
            try
            {
                return OpenWorld(stream, base);
            }
            catch (const std::exception& error)
            {
                spdlog::warn("Background save verification failed: {}", error.what());
                return DecodedWorld{};
            }
        });
    }
    catch (const std::exception& error)
    {
        spdlog::warn("Could not start background save verification: {}", error.what());
    }
    return m_unpack;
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
    if (!result.source.world)
    {
        spdlog::debug("Could not verify an ordinary save pair for sharing");
        return;
    }
    if (job.serial)
    {
        if (apGame && MayDistribute(job.serial, job.world, LatestSave(), aHost))
            apGame->Distribute({std::move(result.source.world), std::move(result.stream)});
        return;
    }
    // There is one worker. A load waiting for an older read has not started its own yet.
    if (m_loading && m_loading->attempted && job.files == m_loading->files)
        m_loading->read = std::move(result.source);
}

LoadedWorldImage Storage::LoadedWorld()
{
    if (!std::exchange(m_resumed, false) || !m_loading || InvalidRecords() || ChangingWorld() || Transferring())
        return {};
    Collect(nullptr, 0);
    auto loaded = std::exchange(m_loading, {});
    const auto changes = s_changes.exchange(nullptr);
    LoadedWorldImage image;
    if (loaded && loaded->files && loaded->files->Unchanged())
    {
        image.world = loaded->read.Match(Archive().Current().get());
        image.screenImages = std::move(loaded->screenImages);
    }
    image.resetQuests = changes->resets.Drain();
    image.playerTransfer = changes->playerTransfer;
    return image;
}

bool Storage::Idle() const
{
    // Hot reload must not unload a worker's code. Private saves and loads use a separate slot.
    return FreeSlot() && !m_worker.valid() && !m_unpack.valid();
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
    {
        spdlog::warn("Private load refused: the save slot is busy");
        return LoadResult::Refused;
    }
    spdlog::debug("Submitting private load, ESS {} bytes, SKSE {} bytes", aFiles.game.size(), aFiles.coSave.size());
    const auto result = m_loads.Load(aKey, aFiles, Now(), [this](const NativeSave& aPair) {
        return LoadPrivate(m_files, aPair) ? m_files.BaseName() : std::string_view{};
    });
    if (result == LoadResult::Refused)
        spdlog::warn("Private load refused before the engine's load began");
    return result;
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
    return m_loads.BackUp(m_files, [this](PartyArchive::Record aRecords) {
        return TakePrivate(m_files, std::move(aRecords));
    });
}

LoadResult Storage::RestoreBackup()
{
    return m_loads.RestoreBackup(*this, FreeSlot(), Now(), m_files);
}

void Storage::ForgetBackup()
{
    m_loads.ForgetBackup();
}

LoadResult Storage::Pump(Game* apGame)
{
    LoadGameEvents::Start();
    if (m_unpack.valid() && m_unpack.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
        m_unpack = {};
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
        const bool busy = game && game->IsSavingOrLoading();
        const bool screen = Native::Creation::Loading();
        const bool settled = !busy && !screen;
        const bool ready = settled && game && Ready();
        const bool mainMenu = settled && Native::Creation::MainMenu();
        update = m_loads.Pump(events,
                              {.now = Now(), .ready = ready, .mainMenu = mainMenu, .attached = apGame != nullptr});
        // A warning flushes the log, so the load events above are kept.
        if (update.transfer &&
            (update.transfer->result == LoadResult::Failed || update.transfer->result == LoadResult::Refused))
            spdlog::warn("The host's world did not load ({}): save system busy {}, loading screen {}, playable {}, "
                         "main menu {}",
                         update.transfer->result == LoadResult::Failed ? "failed" : "refused", busy, screen, ready,
                         mainMenu);
        if (update.recoveredParty)
        {
            Utils::ShowHudMessage("Party progress may be a moment behind this save. Check your last reward.");
            spdlog::warn("Loaded the last complete party record from an interrupted save.");
        }
        if (update.ordinary == LoadResult::Failed && InvalidRecords())
            spdlog::warn("Party records are unreadable. This save cannot host a party.");
        if (apGame && update.transfer)
            apGame->Loaded(*update.transfer);
    }
    if (!Transferring() && !m_files.BaseName().empty())
        static_cast<void>(m_files.Clear());
    const auto view = Access();
    m_resumed = update.ordinary == LoadResult::Loaded && view->mode == SaveMode::Host;
    if (m_loading && !m_resumed && !ChangingWorld())
    {
        m_loading.reset();
        s_changes.store(nullptr);
    }
    uint64_t host{};
    if (apGame && view->mode == SaveMode::Host && update.ordinary == LoadResult::Playing && !ChangingWorld() &&
        !Transferring() && apGame->World() == WorldId{view->world})
        host = view->world;
    Collect(apGame, host);
    // An older write may have occupied the worker at 442580. Never start a read after resume.
    if (ChangingWorld())
        ReadLoading();
    if (host && !m_worker.valid())
    {
        if (auto save = TakeWritten(host))
        {
            if (auto base = apGame->Distribution())
                Start({std::move(save->files), save->receipt.serial, host}, std::move(save->records), std::move(*base));
        }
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
