#include <Intercepts/Loading.h>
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
};

Storage s_storage;
Posted<LoadEvent> s_events;
std::atomic<std::shared_ptr<const std::string>> s_snapshot;

uint64_t Now()
{
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

void Started(const BGSSaveLoadFile* apFile)
{
    s_events.Post({LoadEvent::Started, apFile && apFile->fileName ? apFile->fileName : ""});
}

void Records(CoSave::LoadStatus aStatus, std::string aData)
{
    s_events.Post({LoadEvent::Records, std::move(aData), aStatus == CoSave::LoadStatus::Present});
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
                return Access()->mode == SaveMode::Solo ? s_snapshot.load() : nullptr;
            },
            &Records, [] { s_events.Post({LoadEvent::Revert}); }, &RecordWritten};
}

void WatchStorage()
{
    WatchSaveRequests();
    Hooks::WatchLoads({&Started, [] { s_events.Post({LoadEvent::Preparing}); },
                       [](bool aSuccess) { s_events.Post({LoadEvent::Finished, {}, aSuccess}); }});
}

void ObservedWorld()
{
    s_events.Post({LoadEvent::World});
}

bool Storage::Idle() const
{
    return !m_transfer && !m_pickup && m_files.BaseName().empty();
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

void Storage::Pump(Game* apGame)
{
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
            if (event.kind == LoadEvent::Revert)
                s_snapshot.store(nullptr);
            if (event.kind == LoadEvent::Records && event.success)
                s_snapshot.store(std::make_shared<const std::string>(std::move(event.text)));
            continue;
        }
        auto& proof = m_transfer->proof;
        switch (event.kind)
        {
        case LoadEvent::Started:
            spdlog::info("Party load entered file '{}' for '{}'", event.text, m_files.BaseName());
            proof.nameMatches = MatchesTransfer(event.text, m_files.BaseName());
            if (!proof.nameMatches)
                spdlog::warn("Unexpected native load during world transfer");
            break;
        case LoadEvent::Preparing:
            proof.prepared = true;
            break;
        case LoadEvent::Finished:
            proof.finished = event.success;
            break;
        case LoadEvent::Records:
            proof.recordsMatch = event.success && event.text == m_transfer->expected;
            break;
        case LoadEvent::World:
            proof.world = true;
            break;
        case LoadEvent::Revert:
            break;
        }
    }
    if (m_transfer)
    {
        auto& transfer = *m_transfer;
        if (!apGame)
            transfer.detached = true;
        const auto& proof = transfer.proof;
        const auto result = CheckTransfer(proof, ReadyAfterLoad(), Expired(transfer.started, Now()));
        if (result == transfer.last)
            return;
        transfer.last = result;
        spdlog::info("Party load {} after {} ms, name {} prepare {} return {} world {} records {}",
                     static_cast<unsigned>(result), Now() - transfer.started, proof.nameMatches, proof.prepared,
                     proof.finished.value_or(false), proof.world, proof.recordsMatch.value_or(false));
        if (!transfer.detached)
            apGame->Loaded({transfer.key, result});
        if (result == LoadResult::Pending || result == LoadResult::Reverting)
            return;
        m_transfer.reset();
    }
    if (!m_files.BaseName().empty())
        static_cast<void>(m_files.Clear());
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
