#pragma once
#include <join/PartyArchive.h>
#include <join/SavePort.h>
#include <join/rules/Arrival.h>
#include <join/rules/LoadProof.h>
#include <join/rules/SaveRequests.h>
#include <utility>
#include <vector>

namespace Coop
{
struct LoadFrame
{
    uint64_t now{};
    bool ready{};
    bool mainMenu{};
    bool attached{};
};

struct LoadUpdate
{
    LoadResult ordinary{LoadResult::Playing};
    std::optional<LoadObservation> transfer;
    bool recoveredParty{};
};

struct SoloBackup
{
    NativeSave files;
    SaveIdentity identity;
    PartyArchive::Record original;
};

// One native load at a time. Private loads retain their identity until their last callback,
// even if the game that requested one has gone away.
class SaveObservations
{
  public:
    [[nodiscard]] PartyArchive& Archive()
    {
        return m_archive;
    }
    [[nodiscard]] bool InvalidRecords() const
    {
        return m_archive.Solo().Status() == LoadStatus::Invalid;
    }
    [[nodiscard]] bool Transferring() const
    {
        return m_load && !m_load->stem.empty();
    }
    [[nodiscard]] bool ChangingWorld() const
    {
        return m_load && !Transferring();
    }
    [[nodiscard]] bool Displaced() const
    {
        return m_displaced;
    }
    [[nodiscard]] std::optional<Character> TakeGuest()
    {
        return std::exchange(m_guest, {});
    }
    void EndVisit()
    {
        m_displaced = false;
        m_guest.reset();
        ForgetBackup();
        if (m_load && DetachTransfer(m_load->stem))
            m_load->detached = true;
    }

    [[nodiscard]] bool HasBackup() const
    {
        return m_backup.has_value();
    }
    void ForgetBackup()
    {
        m_backup.reset();
    }
    // Failed returns stay separate from every subsequent visit. Only explicit recovery consumes them.
    [[nodiscard]] std::vector<SoloBackup> TakeRecovery()
    {
        return std::exchange(m_recovery, {});
    }
    [[nodiscard]] static std::optional<SaveIdentity> PrepareIdentity(SaveCataloguePort& aCatalogue)
    {
        const auto read = aCatalogue.ReadCatalogue();
        if (!read)
            return {};
        const auto identity = IdentityForSave(read->current, read->gameModded);
        // Moving catalogue entries inside 35727 can invalidate its lastQuicksave pointer.
        if (identity != read->current && !aCatalogue.SelectIdentity(read->current, identity))
            return {};
        return identity;
    }
    [[nodiscard]] bool BackUp(SaveCataloguePort& aCatalogue, auto aTake)
    {
        const auto source =
            PlanBackup(m_backup.has_value(), m_load.has_value(), m_displaced, m_archive.Solo().Status());
        if (source == BackupSource::Refuse)
            return false;
        const auto identity = PrepareIdentity(aCatalogue);
        if (!identity)
            return false;
        auto original = m_archive.Current();
        // A solo game without WRLD needs proof of its own private load, too.
        const auto records = BackupProof(original);
        auto files = aTake(records);
        if (!files || !ConfirmBackup(&*files, *records))
            return false;
        m_backup = Backup{{std::move(*files), *identity, std::move(original)}};
        return true;
    }
    [[nodiscard]] LoadResult RestoreBackup(SavePort& aPort, bool aIdle, uint64_t aNow, SaveCataloguePort& aCatalogue)
    {
        if (!m_backup)
            return LoadResult::Failed;
        auto& backup = *m_backup;
        if (!backup.since)
            backup.since = aNow;
        const auto step = PlanReturn(backup.result, aIdle, *backup.since, aNow);
        if (step == ReturnAction::Expire)
            backup.result = LoadResult::Failed;
        else if (step == ReturnAction::Wait)
            return LoadResult::Pending;
        else if (step == ReturnAction::Submit)
            backup.result = aPort.Load({}, backup.solo.files);
        if (AwaitingLoad(backup.result))
            return backup.result;

        auto finished = std::move(backup.solo);
        const auto result = backup.result;
        ForgetBackup();
        const bool restored = result == LoadResult::Loaded && RestoreIdentity(aCatalogue, finished.identity);
        const auto outcome = CompleteReturn(result, restored);
        if (outcome == LoadResult::Loaded)
            m_archive.Replace(std::move(finished.original));
        else
            m_recovery.push_back(std::move(finished));
        return outcome;
    }

    // The submitter returns the actual scratch stem or an empty name on refusal.
    [[nodiscard]] LoadResult Load(SaveKey aKey, const NativeSave& aFiles, uint64_t aNow, auto aSubmit)
    {
        const auto expected = ReadCoSave(aFiles.coSave);
        if (!CanSubmitLoad(m_load.has_value(), aKey, m_backup.has_value(), expected.has_value()) || !expected)
            return LoadResult::Refused;
        const auto stem = aSubmit(aFiles);
        if (stem.empty())
            return LoadResult::Refused;
        m_guest.reset();
        m_load = Attempt{aNow, aKey, std::string(stem), std::string(*expected)};
        return LoadResult::Pending;
    }

    [[nodiscard]] LoadUpdate Pump(const std::vector<LoadEvent>& aEvents, LoadFrame aFrame)
    {
        for (const auto& event : aEvents)
            Observe(event, aFrame.now);
        LoadUpdate update;
        if (!m_load)
            return update;
        auto& load = *m_load;
        const bool expired = Expired(load.since, aFrame.now);
        if (Transferring())
        {
            const auto result = CheckTransfer(load.proof, aFrame.ready, expired, aFrame.mainMenu);
            update.transfer = Report(load, result, aFrame.attached);
            load.last = result;
        }
        else
        {
            load.last = CheckHostLoad(load.proof, aFrame.ready, expired, aFrame.mainMenu);
            update.ordinary = load.last;
            if (load.last == LoadResult::Loaded)
            {
                const auto record = m_archive.Solo();
                if (RecoverArchive(load.last, record.version))
                {
                    update.recoveredParty = true;
                    m_archive.Replace(record.bytes); // Future saves describe their own capture.
                }
            }
        }
        if (!AwaitingLoad(load.last))
            m_load.reset();
        return update;
    }

  private:
    [[nodiscard]] static bool RestoreIdentity(SaveCataloguePort& aCatalogue, SaveIdentity aIdentity)
    {
        const auto read = aCatalogue.ReadCatalogue();
        return read && CanRestoreIdentity(read->current, aIdentity, read->gameModded) &&
               aCatalogue.SelectIdentity(read->current, aIdentity);
    }

    struct Attempt
    {
        uint64_t since{};
        SaveKey key;
        std::string stem;
        std::string expected;
        LoadProof proof;
        LoadResult last{LoadResult::Pending};
        bool detached{};
    };
    struct Backup
    {
        SoloBackup solo;
        LoadResult result{LoadResult::Playing};
        std::optional<uint64_t> since;
    };

    void Observe(const LoadEvent& aEvent, uint64_t aNow)
    {
        const auto effects = OnLoadEvent(aEvent.kind, Transferring(), m_load ? m_load->key : SaveKey{},
                                         m_load ? &m_load->proof : nullptr);
        if (effects.start)
            m_load = Attempt{aNow};
        if (effects.forget)
            ForgetBackup();
        if (effects.clear)
        {
            m_archive.Replace({});
            m_guest.reset();
        }
        if (!m_load)
            return;
        auto& load = *m_load;
        if (effects.restartTimer)
            load.since = aNow;
        load.proof = ObserveLoad(load.proof, aEvent, load.stem, load.expected);
        if (effects.displace)
            m_displaced = true;
        if (effects.archive)
        {
            m_archive.Load(aEvent.record);
            load.proof.recordsMatch = !InvalidRecords();
        }
    }

    [[nodiscard]] std::optional<LoadObservation> Report(Attempt& aLoad, LoadResult aResult, bool aAttached)
    {
        const auto report = ReportLoad(aLoad.key, aLoad.last, aResult, aAttached, aLoad.detached);
        if (report.backup && m_backup)
            m_backup->result = aResult;
        if (report.detach)
            aLoad.detached = true;
        if (!report.publish)
            return {};
        if (report.project)
        {
            auto projection = ReadRecords(aLoad.expected);
            if (projection && AdoptGuest(aLoad.key, &*projection))
                m_guest = std::move(projection->characters.front());
        }
        return LoadObservation{aLoad.key, aResult};
    }

    PartyArchive m_archive;
    std::optional<Attempt> m_load;
    std::optional<Backup> m_backup;
    std::vector<SoloBackup> m_recovery;
    std::optional<Character> m_guest;
    bool m_displaced{};
};
} // namespace Coop
