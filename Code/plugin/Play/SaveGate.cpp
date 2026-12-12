#include <Intercepts/SaveRequests.h>
#include <Play/SaveGate.h>
#include <ScopedSet.h>
#include <Utils.h>
#include <adapters/Saves/Exit.h>
#include <adapters/Saves/SaveList.h>
#include <core/Posted.h>
#include <spdlog/spdlog.h>

namespace Coop::Runtime
{
namespace
{
struct Refusal
{
    SaveRequest request;
    uint64_t world;
};
struct PrivateCall
{
    Native::Scratch& slot;
    Hooks::SaveRecords records;
    bool written{};
};

thread_local PrivateCall* s_private{};
SavePublication s_access;
Posted<Hooks::DeferredSave> s_deferred;
Posted<Refusal> s_denied;
bool s_toldAutosave{};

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

Hooks::SavePermission Permission(Hooks::SaveCall aCall, const char* apName, std::optional<uint64_t> aWorld)
{
    using Result = Hooks::SavePermission;
    if (s_private && apName && s_private->slot.BaseName() == apName)
    {
        if (aCall == Hooks::SaveCall::Load && !s_private->records)
            return {Result::Forward};
        if (aCall == Hooks::SaveCall::Manual && s_private->records)
            return {Result::Write, 0, s_private->records};
    }
    const auto view = s_access.Read();
    switch (DecideSaveRequest(Request(aCall), *view, aWorld))
    {
    case SaveAction::Write:
        return {Result::Write, view->world, view->records};
    case SaveAction::Refuse:
        return {Result::Refuse, view->world};
    case SaveAction::Forward:
        return {Result::Forward};
    case SaveAction::Defer:
        return {Result::Defer, view->world};
    case SaveAction::Cancel:
        return {Result::Cancel};
    }
    return {Result::Cancel};
}
} // namespace

void WatchSaveRequests()
{
    Native::SetSaveRowSource([]() noexcept { return s_access.Read()->mode == SaveMode::Guest; });
    Hooks::SetSaveRequestCallbacks(
        {Permission, [](Hooks::SaveCall aCall, uint64_t aWorld) { s_denied.Post({Request(aCall), aWorld}); },
         [](Hooks::DeferredSave aSave) {
             s_deferred.Post(std::move(aSave));
             return true;
         }});
}

SavePublication::View Access()
{
    return s_access.Read();
}

void BeginSaves(SaveMode aMode, uint64_t aWorld)
{
    const auto previous = Access();
    if (previous->mode != aMode)
        s_toldAutosave = false;
    if (previous->world != aWorld || previous->mode != aMode || previous->records)
        s_access.Begin(aMode, aWorld);
}

void PublishSaves(std::shared_ptr<const std::string> aRecords)
{
    const auto frame = Access();
    if (frame->records != aRecords && aRecords)
        static_cast<void>(s_access.Publish(frame, std::move(aRecords)));
}

void DrainSaves()
{
    const auto view = Access();
    for (const auto& save : s_deferred.Drain())
    {
        using enum Hooks::DeferredSaveResult;
        switch (Hooks::RunDeferredSave(save))
        {
        case Refused:
            s_denied.Post({SaveRequest::Console, save.world});
            break;
        case Failed:
            Utils::ShowHudMessage("Skyrim couldn't write the save. Try again.");
            break;
        case Saved:
        case Cancelled:
            break;
        }
    }
    for (const auto& refusal : s_denied.Drain())
    {
        if (refusal.world != view->world)
            continue;
        const auto answer = ExplainRefusal(refusal.request, view->mode, s_toldAutosave);
        if (answer.clearFade)
            Native::ClearRefusedLoad();
        if (answer.notice.empty())
            continue;
        if (refusal.request == SaveRequest::Autosave || refusal.request == SaveRequest::QueueAutosave)
            s_toldAutosave = true;
        Utils::ShowHudMessage(std::string(answer.notice));
        spdlog::info("Save or load declined: {}", answer.notice);
    }
}

std::shared_ptr<const std::string> PinnedRecords()
{
    return Hooks::SavingRecords();
}

void RecordWritten(bool aWritten)
{
    if (s_private && s_private->records && Hooks::SavingRecords() == s_private->records)
        s_private->written = aWritten;
    else if (!aWritten)
        spdlog::error("SKSE could not write the ordinary party record");
}

std::optional<NativeSave> TakePrivate(Native::Scratch& aSlot, std::shared_ptr<const std::string> aRecords)
{
    if (s_private || !aRecords)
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
