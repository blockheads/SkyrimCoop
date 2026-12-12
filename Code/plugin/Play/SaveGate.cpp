#include <Intercepts/SaveRequests.h>
#include <Play/Inputs.h>
#include <Play/Runtime.h>
#include <Play/SaveGate.h>
#include <Play/Storage.h>
#include <ScopedSet.h>
#include <Utils.h>
#include <adapters/Saves/Exit.h>
#include <adapters/Saves/SaveList.h>
#include <array>
#include <core/Posted.h>
#include <game/GameInput.h>
#include <join/Images.h>
#include <mutex>
#include <scenes/SceneCallbacks.h>
#include <spdlog/spdlog.h>
#include <tools/PartyTools.h>

namespace Coop::Runtime
{
namespace
{
struct Refusal
{
    SaveRequest request;
    uint64_t world;
    SaveMode mode;
    SaveFailure reason;
    PlayerId chooser{};
};

struct Counts
{
    std::atomic<uint64_t> autosaves;
    std::atomic<uint64_t> other;
};

struct PrivateCall
{
    Native::Scratch& slot;
    std::shared_ptr<const std::string> records;
    bool written{};
};

thread_local PrivateCall* s_private{};
SavePublication s_access;
Posted<Hooks::DeferredSave> s_deferred;
Posted<Refusal> s_denied;
std::array<Counts, static_cast<size_t>(SaveFailure::Count)> s_counts{};

// Only one SKSE writer. Its file can finish on the save thread after that writer has returned.
std::mutex s_lock;
uint64_t s_latest{};
std::optional<HostSave> s_pending;
thread_local uint64_t s_observing{};

void Created(uintptr_t aFile, const char* apName, bool aTemporary, int32_t aDevice)
{
    if (!s_observing || !apName || !aTemporary || aDevice < 2 || aDevice > 5)
    {
        // A recycled address cannot complete an earlier, abandoned file.
        const std::lock_guard lock(s_lock);
        if (s_pending && AwaitsWrite(s_pending->receipt, aFile))
            s_pending.reset();
        return;
    }
    auto files = Native::Ordinary::Locate(OrdinaryStem(apName, false));
    const std::lock_guard lock(s_lock);
    if (!s_pending || s_pending->receipt.serial != s_observing)
        return;
    if (!files || s_pending->receipt.file)
    {
        s_pending.reset();
        return;
    }
    s_pending->receipt.file = aFile;
    s_pending->files = std::move(*files);
}

void Written(uintptr_t aFile)
{
    HostSave save;
    {
        const std::lock_guard lock(s_lock);
        if (!s_pending || !AwaitsWrite(s_pending->receipt, aFile))
            return;
        save = *s_pending;
    }
    const auto after = save.files.Inspect();
    const std::lock_guard lock(s_lock);
    if (!s_pending || s_pending->receipt.serial != save.receipt.serial)
        return;
    if (!after || !ReplacedPair(save.files.stamp, *after))
    {
        s_pending.reset();
        return;
    }
    s_pending->files.stamp = *after;
    s_pending->receipt.written = true;
}

SaveRequest Request(Hooks::SaveCall aCall)
{
    using enum Hooks::SaveCall;
    switch (aCall)
    {
    case Manual:
        return SaveRequest::Save;
    case Console:
        return SaveRequest::Console;
    case Autosave:
        return SaveRequest::Autosave;
    case Quicksave:
        return SaveRequest::Quicksave;
    case QueueAutosave:
        return SaveRequest::QueueAutosave;
    case QueueQuicksave:
        return SaveRequest::QueueQuicksave;
    case Load:
        return SaveRequest::Load;
    case QueuedLoad:
        return SaveRequest::QueuedLoad;
    }
    return SaveRequest::Save;
}

bool Refuse(SaveRequest aRequest, const SaveAccess& aAccess, SaveFailure aReason, PlayerId aChooser = {})
{
    auto& counts = s_counts[static_cast<size_t>(aReason)];
    auto& count = IsAutosave(aRequest) ? counts.autosaves : counts.other;
    count.fetch_add(1, std::memory_order_relaxed);
    s_denied.Post({aRequest, aAccess.world, aAccess.mode, aReason, aChooser});
    return false;
}

bool Forward(Hooks::SaveCall aCall, const char* apName)
{
    if (aCall == Hooks::SaveCall::Load && s_private && !s_private->records && apName &&
        s_private->slot.BaseName() == apName)
        return true;

    const auto view = s_access.Read();
    const auto request = Request(aCall);
    if (DecideSaveRequest(request, *view) == SaveAction::Forward)
        return true;
    return Refuse(request, *view, DeniedSave(request, view->mode));
}

bool Save(Hooks::SaveCall aCall, const Hooks::SaveInvocation& aSave, std::optional<uint64_t> aDeferredWorld)
{
    const auto view = s_access.Read();
    const auto request = Request(aCall);
    const auto* name = aSave.FileName();
    const bool transfer = aCall == Hooks::SaveCall::Manual && s_private && s_private->records && name &&
                          s_private->slot.BaseName() == name;
    const auto action = transfer ? SaveAction::Write : DecideSaveRequest(request, *view, aDeferredWorld);
    if (action == SaveAction::Cancel)
        return false;
    // The last party may already have ended. This also protects ordinary solo saves.
    if (NativeDeletionPending())
        return Refuse(request, *view, SaveFailure::CleaningUp);
    if (SaveWrite::Active())
        return Refuse(request, *view, SaveFailure::Busy);
    if (action == SaveAction::Defer)
    {
        if (!name)
            return Refuse(request, *view, SaveFailure::NativeFailed);
        s_deferred.Post({view->world, aSave.outputStats, name});
        return true;
    }

    // A latent call or deduction can start after the last publication. Only read the installed inbox here.
    if (view->mode == SaveMode::Host)
    {
        const auto input = ActionInput();
        if (const auto screens = input ? input->screens.load() : nullptr)
            if (const auto chooser = screens->WaitingFor())
                return Refuse(request, *view, SaveFailure::Question, *chooser);
        const auto scripts = input ? input->ActiveScripts() : nullptr;
        if (scripts && scripts->PaymentPending())
            return Refuse(request, *view, SaveFailure::Busy);
    }
    if (action == SaveAction::Refuse)
        return Refuse(request, *view, DeniedSave(request, view->mode));

    // A solo save after hosting still carries the whole party. Pin the exact version
    // and require its SKSE write before the Journal may retire an older pair.
    WorldRecord record{transfer ? s_private->records : view->records};
    bool omittedPositions{};
    if (!transfer && view->mode == SaveMode::Solo)
        record = Saves().Archive().Solo();
    if (!transfer && view->mode == SaveMode::Host)
    {
        auto party = WriteParty(*view);
        if (!party.bytes)
            return Refuse(request, *view, SaveFailure::RecordFailed);
        record.bytes = std::move(party.bytes);
        omittedPositions = party.omittedPositions;
    }
    uint64_t serial{};
    const auto reason = SaveWrite::Run(std::move(record), [&] {
        if (!transfer && view->mode == SaveMode::Host)
        {
            const std::lock_guard lock(s_lock);
            serial = ++s_latest;
            s_pending = HostSave{{serial, view->world}, {}, PinnedRecords().bytes};
        }
        const ScopedSet observing(s_observing, serial);
        return aSave.Run();
    });
    if (serial)
    {
        const std::lock_guard lock(s_lock);
        if (s_pending && s_pending->receipt.serial == serial)
        {
            if (reason == SaveFailure::None && s_pending->receipt.file)
                s_pending->receipt.accepted = true;
            else
                s_pending.reset();
        }
    }
    if (reason != SaveFailure::None)
        return Refuse(request, *view, reason);
    if (omittedPositions && s_access.RecordPositionFallback())
        spdlog::warn("Party record exceeded {} bytes. Saved guest timers without the latest positions.",
                     kMaxCoSaveRecordSize);
    if (transfer)
        s_private->written = true;
    return true;
}
} // namespace

std::optional<HostSave> TakeWritten(uint64_t aWorld)
{
    const std::lock_guard lock(s_lock);
    if (s_pending && ReadyToPrepare(s_pending->receipt, aWorld))
        return std::exchange(s_pending, {});
    return {};
}

uint64_t LatestSave()
{
    const std::lock_guard lock(s_lock);
    return s_latest;
}

void ForgetWrites()
{
    const std::lock_guard lock(s_lock);
    ++s_latest;
    s_pending.reset();
}

SaveRefusals SaveRefusalCounts(SaveFailure aReason) noexcept
{
    const auto index = static_cast<size_t>(aReason);
    if (index >= s_counts.size())
        return {};
    const auto& counts = s_counts[index];
    const auto autosaves = counts.autosaves.load(std::memory_order_relaxed);
    return {autosaves + counts.other.load(std::memory_order_relaxed), autosaves};
}

uint64_t SavePositionFallbacks() noexcept
{
    return s_access.PositionFallbacks();
}

void WatchSaveRequests()
{
    Native::SetSaveRowSource([] noexcept { return s_access.Read()->mode == SaveMode::Guest; });
    Hooks::SetSaveRequestCallbacks({&Save, &Created, &Written, &Forward});
}

SavePublication::View Access()
{
    return s_access.Read();
}

void BeginSaves(SaveMode aMode, uint64_t aWorld)
{
    const auto previous = Access();
    const bool changed = previous->mode != aMode || previous->world != aWorld;
    if (changed)
        ForgetWrites();
    if (changed || previous->records)
        s_access.Begin(aMode, aWorld);
}

void PublishSaves(std::shared_ptr<const std::string> aRecords)
{
    // The serial owner calls BeginSaves before each host capture. Only the first publication can win.
    const auto frame = Access();
    if (aRecords && !s_access.Publish(frame, std::move(aRecords), Saves().Archive().TakeSamples()))
        spdlog::warn("Rejected a party record outside an open host save boundary");
}

void DrainSaves(PartyTools* apParty)
{
    for (const auto& save : s_deferred.Drain())
        Hooks::RunDeferredSave(save);

    const auto view = Access();
    for (const auto& refusal : s_denied.Drain())
    {
        if (refusal.world != view->world || refusal.mode != view->mode)
            continue;
        const auto name = apParty && refusal.chooser != PlayerId{} ? apParty->Name(refusal.chooser) : std::string{};
        const auto answer = s_access.Refusal(refusal.request, refusal.reason, name);
        if (answer.clearFade)
            Native::ClearRefusedLoad();
        if (answer.notice.empty())
            continue;
        if (apParty && refusal.reason == SaveFailure::Question)
            apParty->Refuse(answer.notice);
        else
            Utils::ShowHudMessage(answer.notice);
        spdlog::info("Save or load declined: {}", answer.notice);
    }
}

std::optional<NativeSave> TakePrivate(Native::Scratch& aSlot, std::shared_ptr<const std::string> aRecords)
{
    if (s_private || !aRecords || aRecords->empty())
        return {};
    PrivateCall call{aSlot, std::move(aRecords)};
    const ScopedSet active(s_private, &call);
    auto files = aSlot.Take();
    if (!call.written)
        return {};
    return files;
}

bool LoadPrivate(Native::Scratch& aSlot, const NativeSave& aFiles)
{
    if (s_private)
        return false;
    PrivateCall call{aSlot, {}};
    const ScopedSet active(s_private, &call);
    return aSlot.Load(aFiles.game, aFiles.coSave);
}
} // namespace Coop::Runtime
