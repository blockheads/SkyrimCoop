#pragma once
#include <NoCopyMove.h>
#include <ScopedSet.h>
#include <adapters/Saves/Ordinary.h>
#include <adapters/Saves/Scratch.h>
#include <atomic>
#include <functional>
#include <join/SavePublication.h>
#include <join/rules/CoSaveFiles.h>
#include <join/rules/Ordinary.h>
#include <utility>

namespace Coop
{
class PartyTools;
}

namespace Coop::Runtime
{
// Call Begin before changing a world and before each host capture. Publish at most once, then drain.
void WatchSaveRequests();
void BeginSaves(SaveMode aMode, uint64_t aWorld);
void WithdrawHostSaves();
[[nodiscard]] SavePublication::View PublishSaves(std::shared_ptr<const std::string> aRecords);
[[nodiscard]] SavePublication::View Access();
void DrainSaves(PartyTools* apParty = nullptr);

struct HostSave
{
    SaveReceipt receipt;
    Native::Ordinary files;
    std::shared_ptr<const std::string> records;
};

[[nodiscard]] std::optional<HostSave> TakeWritten(uint64_t aWorld);
[[nodiscard]] uint64_t LatestSave();
void ForgetWrites();

struct SaveRefusals
{
    uint64_t total{};
    uint64_t autosaves{};
};

// Cumulative since plugin load, including quiet repeats. Safe to read from status.
[[nodiscard]] SaveRefusals SaveRefusalCounts(SaveFailure aReason) noexcept;

[[nodiscard]] std::optional<NativeSave> TakePrivate(Native::Scratch& aSlot,
                                                    std::shared_ptr<const std::string> aRecords);
[[nodiscard]] bool LoadPrivate(Native::Scratch& aSlot, const NativeSave& aFiles);

[[nodiscard]] WorldRecord PinnedRecords();
void RecordWritten(bool aWritten);

// SKSE has one output stream. Its writer runs on the saving stack inside 35727.
class SaveWrite
{
  public:
    using Check = std::function<SaveFailure()>;

    template <class Save>
    [[nodiscard]] static SaveFailure Run(WorldRecord aRecords, Save aSave, Check aCheck = {})
    {
        if (s_writing.test_and_set())
            return SaveFailure::Busy;
        SaveWrite call(std::move(aRecords), std::move(aCheck));
        const ScopedSet current(s_current, &call);
        const bool saved = aSave();
        if (call.m_interrupted)
            return SaveFailure::Interrupted;
        return DecideSaveResult(saved, call.m_records.bytes != nullptr, call.m_written);
    }

    [[nodiscard]] static bool Active() noexcept
    {
        return s_current != nullptr;
    }

  private:
    SaveWrite(WorldRecord aRecords, Check aCheck) noexcept
        : m_records(std::move(aRecords)), m_check(std::move(aCheck))
    {
    }
    NO_COPY_MOVE(SaveWrite);
    ~SaveWrite()
    {
        s_writing.clear();
    }

    friend WorldRecord PinnedRecords();
    friend void RecordWritten(bool);

    inline static std::atomic_flag s_writing{};
    inline static thread_local SaveWrite* s_current{};
    WorldRecord m_records;
    Check m_check;
    bool m_interrupted{};
    std::optional<bool> m_written;
};

inline WorldRecord PinnedRecords()
{
    auto* call = SaveWrite::s_current;
    if (!call)
        return {};
    // Freezing Papyrus can run more callbacks after the initial save request.
    if (call->m_check && !call->m_interrupted)
        call->m_interrupted = call->m_check() != SaveFailure::None;
    // Skyrim may already have written the ESS. Mark this pair unusable even if the outer call returns false.
    return call->m_interrupted ? WorldRecord::Interrupted() : call->m_records;
}

inline void RecordWritten(bool aWritten)
{
    if (auto* call = SaveWrite::s_current)
        call->m_written = call->m_written.value_or(true) && aWritten;
}
} // namespace Coop::Runtime
