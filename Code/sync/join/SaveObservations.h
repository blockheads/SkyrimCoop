#pragma once
#include <join/PartyArchive.h>
#include <join/SavePort.h>
#include <join/rules/Arrival.h>
#include <join/rules/LoadProof.h>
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
        if (m_load && !m_load->stem.empty())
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
    [[nodiscard]] bool BackUp(auto aTake)
    {
        if (m_backup || m_load || InvalidRecords())
            return false;
        auto original = m_archive.Current();
        // A solo game without WRLD needs proof of its own private load, too.
        const auto records = original ? original : std::make_shared<const std::string>("Solo");
        auto files = aTake(records);
        if (!files || ReadCoSave(files->coSave) != *records)
            return false;
        m_backup = Backup{std::move(*files), std::move(original)};
        return true;
    }
    [[nodiscard]] LoadResult RestoreBackup(SavePort& aPort, bool aIdle)
    {
        if (!m_backup)
            return LoadResult::Failed;
        auto& backup = *m_backup;
        if (backup.result == LoadResult::Playing)
        {
            if (!aIdle)
                return LoadResult::Pending;
            backup.result = aPort.Load({}, backup.files);
        }
        return backup.result;
    }

    // The submitter returns the actual scratch stem or an empty name on refusal.
    [[nodiscard]] LoadResult Load(SaveKey aKey, const NativeSave& aFiles, uint64_t aNow, auto aSubmit)
    {
        if (m_load || (aKey == SaveKey{} && !m_backup))
            return LoadResult::Refused;
        const auto expected = ReadCoSave(aFiles.coSave);
        if (!expected)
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
        }
        if (load.last != LoadResult::Pending && load.last != LoadResult::Reverting)
            m_load.reset();
        return update;
    }

  private:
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
        NativeSave files;
        PartyArchive::Record original;
        LoadResult result{LoadResult::Playing};
    };

    void Observe(const LoadEvent& aEvent, uint64_t aNow)
    {
        if (!Transferring())
        {
            if (aEvent.kind == LoadEvent::Started)
                m_load = Attempt{aNow};
            // A standalone revert starts a new game. A file load can still refuse before preparation.
            if (aEvent.kind == LoadEvent::Preparing || (aEvent.kind == LoadEvent::Revert && !m_load))
            {
                m_archive.Replace({});
                m_guest.reset();
            }
        }
        if (!m_load)
            return;
        auto& load = *m_load;
        // Never charge native loading against the time left for the player to become usable.
        if (aEvent.kind == LoadEvent::Finished && !load.proof.finished)
            load.since = aNow;
        load.proof = ObserveLoad(load.proof, aEvent, load.stem, load.expected);
        if (aEvent.kind == LoadEvent::Preparing && load.key != SaveKey{})
            m_displaced = true;
        if (aEvent.kind == LoadEvent::Records && load.proof.prepared && !Transferring())
        {
            m_archive.Load(aEvent.record);
            load.proof.recordsMatch = !InvalidRecords();
        }
    }

    [[nodiscard]] std::optional<LoadObservation> Report(Attempt& aLoad, LoadResult aResult, bool aAttached)
    {
        if (aLoad.key == SaveKey{})
        {
            if (m_backup)
            {
                m_backup->result = aResult;
                if (aResult == LoadResult::Loaded)
                    m_archive.Replace(m_backup->original);
            }
            return {};
        }
        if (!aAttached)
            aLoad.detached = true;
        if (aLoad.detached || aResult == aLoad.last)
            return {};
        if (aResult == LoadResult::Loaded)
        {
            auto projection = ReadRecords(aLoad.expected);
            if (projection && projection->key == aLoad.key && projection->characters.size() == 1 &&
                projection->player == projection->characters.front().id)
                m_guest = std::move(projection->characters.front());
        }
        return LoadObservation{aLoad.key, aResult};
    }

    PartyArchive m_archive;
    std::optional<Attempt> m_load;
    std::optional<Backup> m_backup;
    std::optional<Character> m_guest;
    bool m_displaced{};
};
} // namespace Coop
