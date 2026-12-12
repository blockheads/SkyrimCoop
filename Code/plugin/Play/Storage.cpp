#include <Intercepts/Loading.h>
#include <LoadGameEvents.h>
#include <Play/Runtime.h>
#include <Play/SaveGate.h>
#include <Play/Storage.h>
#include <SaveLoad.h>
#include <SaveLoadManager.h>
#include <adapters/Saves/Equipment.h>
#include <atomic>
#include <chrono>
#include <core/Posted.h>
#include <game/Game.h>
#include <join/rules/Arrival.h>
#include <join/rules/CoSaveFiles.h>
#include <spdlog/spdlog.h>

namespace Coop::Runtime
{
namespace
{
struct LoadEvent
{
    enum Kind : uint8_t
    {
        Started,
        Preparing,
        Finished,
        World,
        Records,
        Revert
    } kind;
    std::string text;
    bool success{};
    bool invalid{};
};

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
    s_events.Post({LoadEvent::Started, apFile && apFile->fileName ? apFile->fileName : ""});
}

void Records(CoSave::LoadStatus aStatus, std::string aData)
{
    s_events.Post({LoadEvent::Records, std::move(aData), aStatus == CoSave::LoadStatus::Present,
                   aStatus == CoSave::LoadStatus::Invalid});
}

bool ReadyAfterLoad()
{
    auto* game = BGSSaveLoadGame::Get();
    return game && !game->IsSavingOrLoading() && Ready();
}
} // namespace

Storage& Saves()
{
    return s_storage;
}

CoSave::Callbacks Serialization()
{
    return {[] {
                if (auto pinned = PinnedRecords())
                    return pinned;
                return Access()->mode == SaveMode::Solo ? Saves().Archive().Current() : nullptr;
            },
            &Records, [] { s_events.Post({LoadEvent::Revert}); }, &RecordWritten};
}

void WatchStorage()
{
    WatchSaveRequests();
    Hooks::WatchLoads({&Started,
                       [] {
                           PreparingLoad();
                           s_events.Post({LoadEvent::Preparing});
                       },
                       [](bool aSuccess) { s_events.Post({LoadEvent::Finished, {}, aSuccess}); }});
}

void ObservedWorld()
{
    s_events.Post({LoadEvent::World});
}

bool Storage::Idle() const
{
    return !m_transfer && !ChangingWorld() && !m_pickup && m_files.BaseName().empty();
}

bool Storage::CanSave() const
{
    return Idle() && m_files.CanSave();
}

bool Storage::Save(SaveKey aKey, const std::string& aRecords)
{
    if (!Idle() || aRecords.empty())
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
    const auto expected = ReadCoSave(aFiles.coSave);
    if (!expected || !Idle())
        return LoadResult::Refused;
    m_transfer = Transfer{aKey, std::string(*expected), Now()};
    if (LoadPrivate(m_files, aFiles))
        return LoadResult::Pending;
    m_transfer.reset();
    return LoadResult::Refused;
}

bool Storage::ChangingWorld() const
{
    return m_ordinary || (!m_transfer && s_started);
}

std::optional<Character> Storage::TakeGuest()
{
    return std::exchange(m_guest, {});
}

void Storage::EndVisit()
{
    m_displaced = false;
    m_guest.reset();
    ForgetBackup();
}

bool Storage::BackUp()
{
    if (m_backup || !CanSave() || m_invalid)
        return false;
    auto original = m_archive.Current();
    // An unmodded solo game has no party. Its private marker must come back byte for byte,
    // and is never promoted to a real character record or written into an ordinary save.
    auto bytes = original ? original : std::make_shared<const std::string>("Solo");
    auto files = TakePrivate(m_files, std::move(bytes));
    if (!files)
        return false;
    m_backup = Backup{std::move(*files), std::move(original)};
    return true;
}

LoadResult Storage::RestoreBackup()
{
    if (!m_backup)
        return LoadResult::Failed;
    auto& backup = *m_backup;
    if (backup.result == LoadResult::Playing)
    {
        if (!Idle())
            return LoadResult::Pending;
        backup.result = Load({}, backup.files);
    }
    return backup.result;
}

void Storage::ForgetBackup()
{
    m_backup.reset();
}

LoadResult Storage::Pump(Game* apGame)
{
    LoadGameEvents::Start();
    s_started = false;
    LoadResult ordinary = LoadResult::Playing;
    if (m_pickup)
    {
        if (apGame)
            apGame->Files(std::move(*m_pickup));
        m_pickup.reset();
    }
    for (auto& event : s_events.Drain())
    {
        if (!m_transfer)
        {
            if (event.kind == LoadEvent::Started)
                m_ordinary = Ordinary{Now()};
            if (event.kind == LoadEvent::Revert || event.kind == LoadEvent::Preparing)
            {
                m_archive.Replace({});
                m_invalid = false;
                m_guest.reset();
            }
            if (event.kind == LoadEvent::Records)
            {
                m_invalid = event.invalid || (event.success && !ReadRecords(event.text));
                if (!m_invalid && event.success)
                    m_archive.Replace(std::make_shared<const std::string>(std::move(event.text)));
                if (m_ordinary)
                    m_ordinary->proof.recordsMatch = !m_invalid;
                continue;
            }
            if (!m_ordinary)
                continue;
        }
        auto& proof = m_transfer ? m_transfer->proof : m_ordinary.value().proof;
        switch (event.kind)
        {
        case LoadEvent::Started:
            spdlog::info("Party load entered file '{}' for '{}'", event.text, m_files.BaseName());
            if (!m_transfer)
                break;
            proof.nameMatches = MatchesTransfer(event.text, m_files.BaseName());
            if (!proof.nameMatches)
                spdlog::warn("Unexpected native load during world transfer");
            break;
        case LoadEvent::Preparing:
            if (m_transfer && m_transfer->key != SaveKey{})
                m_displaced = true;
            proof.prepared = true;
            break;
        case LoadEvent::Finished:
            proof.finished = event.success;
            break;
        case LoadEvent::Records:
            if (m_transfer)
                proof.recordsMatch = event.success && event.text == m_transfer->expected;
            break;
        case LoadEvent::World:
            proof.world = true;
            break;
        case LoadEvent::Revert:
            break;
        }
    }
    if (m_ordinary)
    {
        ordinary = CheckHostLoad(m_ordinary->proof, ReadyAfterLoad(), Expired(m_ordinary->started, Now()));
        if (ordinary != LoadResult::Pending && ordinary != LoadResult::Reverting)
            m_ordinary.reset();
    }
    if (m_transfer)
    {
        auto& transfer = *m_transfer;
        if (!apGame)
            transfer.detached = true;
        const auto& proof = transfer.proof;
        const auto result = CheckTransfer(proof, ReadyAfterLoad(), Expired(transfer.started, Now()));
        if (result == transfer.last)
            return ordinary;
        transfer.last = result;
        spdlog::info("Party load {} after {} ms, name {} prepare {} return {} world {} records {}",
                     static_cast<unsigned>(result), Now() - transfer.started, proof.nameMatches, proof.prepared,
                     proof.finished.value_or(false), proof.world, proof.recordsMatch.value_or(false));
        if (transfer.key == SaveKey{} && m_backup)
        {
            m_backup->result = result;
            if (result == LoadResult::Loaded)
            {
                m_archive.Replace(m_backup->original);
                m_invalid = false;
            }
        }
        else if (!transfer.detached && apGame)
        {
            if (result == LoadResult::Loaded)
            {
                auto projection = ReadRecords(transfer.expected);
                if (projection && projection->characters.size() == 1)
                    m_guest = std::move(projection->characters.front());
            }
            apGame->Loaded({transfer.key, result});
        }
        if (result == LoadResult::Pending || result == LoadResult::Reverting)
            return ordinary;
        m_transfer.reset();
    }
    if (!m_files.BaseName().empty())
        static_cast<void>(m_files.Clear());
    return ordinary;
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
