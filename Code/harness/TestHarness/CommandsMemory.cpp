#include "TestHarness/Commands.h"
#include "TestHarness/UpdateTrace.h"

#include <Actor.h>
#include <CrashHandler.h>
#include <Diagnostics/Snapshot.h>
#include <HeapHistory.h>
#include <core/HostNetwork.h>
#include <game/HostService.h>
#include <core/World.h>

#include <cstdint>
#include <format>

namespace TestHarness
{
namespace
{
std::string Address(const void* apObject)
{
    return std::format("{:#x}", reinterpret_cast<uintptr_t>(apObject));
}

// Addresses for an attached debugger's watchpoints, resolved afresh after a cold start or actor replacement.
nlohmann::json MemorySites(Harness&, const nlohmann::json& acRequest)
{
    if (!entt::locator<World>::has_value())
        return Error("the plugin world is not initialized");
    auto& world = World::Get();
    nlohmann::json sites = {{"world", Address(&world)},
                            {"world_size", sizeof(World)},
                            {"transport", Address(&world.GetTransport())},
                            {"transport_size", sizeof(TransportService)},
                            {"runner", Address(&world.GetRunner())},
                            {"host_network", Address(world.GetHostService().GetNetwork())},
                            {"host_network_size", sizeof(HostNetwork)}};
    const uint32_t cActorId = acRequest.value("actor", 0u);
    if (cActorId)
    {
        const Actor* pActor = Cast<Actor>(TESForm::GetById(cActorId));
        if (!pActor)
            return Error("no such actor");
        sites["actor"] = Address(pActor);
        sites["actor_base_slot"] = Address(&pActor->baseForm);
        sites["actor_base"] = Address(pActor->baseForm);
    }
    const auto cUpdates = UpdateTrace::Read();
    return {{"ok", true},
            {"thread", GetCurrentThreadId()},
            {"sites", std::move(sites)},
            {"updates",
             {{"total", cUpdates.Updates},
              {"frozen", cUpdates.Frozen},
              {"saving", cUpdates.Saving},
              {"loading", cUpdates.Loading},
              {"poll_overlaps", cUpdates.PollOverlaps},
              {"poll_concurrent", cUpdates.PollConcurrent},
              {"update_overlaps", cUpdates.UpdateOverlaps}}}};
}

// {"cmd": "perf", "window_ms"?: 60000}: that window's frames and messages, memory and CPU time, and every hook's
// calls so far.
nlohmann::json Perf(Harness&, const nlohmann::json& acRequest)
{
    return {{"ok", true}, {"perf", Diagnostics::PerfStatus(true, acRequest.value("window_ms", int64_t{60000}))}};
}

struct WalkResult
{
    void* Frames[16];
    int Count;
    bool Ntdll;
};

__declspec(noinline) void WalkUnderStub(WalkResult* apResult) noexcept
{
    apResult->Count = apResult->Ntdll ? RtlCaptureStackBackTrace(0, 16, apResult->Frames, nullptr)
                                      : CrashHandler::CaptureStack(apResult->Frames, 16);
}

// {"cmd": "stack_walk_check", "ntdll"?: true}: a stack walk under a stub shaped like SKSE's camera hook (a frame
// of its own, no unwind data; docs/re/systems/stack-walk.md). "ntdll": the system's walk instead, which may crash.
nlohmann::json StackWalkCheck(Harness&, const nlohmann::json& acRequest)
{
    constexpr uint8_t cCode[] = {0x41, 0x54,             // push r12
                                 0x41, 0x55,             // push r13
                                 0x48, 0x83, 0xEC, 0x28, // sub rsp, 28h
                                 0x48, 0x89, 0xC8,       // mov rax, rcx
                                 0x48, 0x89, 0xD1,       // mov rcx, rdx
                                 0xFF, 0xD0,             // call rax
                                 0x48, 0x83, 0xC4, 0x28, // add rsp, 28h
                                 0x41, 0x5D,             // pop r13
                                 0x41, 0x5C,             // pop r12
                                 0xC3};                  // ret
    constexpr size_t cReturnOffset = 16;
    auto* pStub = static_cast<uint8_t*>(VirtualAlloc(nullptr, sizeof(cCode), MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!pStub)
        return Error("no page for the stub");
    std::memcpy(pStub, cCode, sizeof(cCode));
    FlushInstructionCache(GetCurrentProcess(), pStub, sizeof(cCode));
    WalkResult result{.Ntdll = acRequest.value("ntdll", false)};
    reinterpret_cast<void (*)(void (*)(WalkResult*) noexcept, WalkResult*)>(pStub)(&WalkUnderStub, &result);

    nlohmann::json frames = nlohmann::json::array();
    for (int i = 0; i < result.Count; ++i)
        frames.push_back(Address(result.Frames[i]));
    // The walk's own caller, then the stub's return address, and nothing guessed past it.
    const bool cEndsAtStub = result.Count == 2 && result.Frames[1] == pStub + cReturnOffset;
    nlohmann::json reply = {{"ok", true}, {"ends_at_stub", cEndsAtStub}, {"stub_return", Address(pStub + cReturnOffset)}, {"frames", std::move(frames)}};
    VirtualFree(pStub, 0, MEM_RELEASE);
    return reply;
}

// {"cmd": "heap"}: whether the heap history counts double frees (SKYRIMCOOP_HEAP_HISTORY or _QUARANTINE at boot), and
// how many it caught: frees of an engine block freed already and not allocated since.
nlohmann::json Heap(Harness&, const nlohmann::json&)
{
    return {{"ok", true}, {"recording", HeapHistory::Recording()}, {"double_frees", HeapHistory::DoubleFrees()}};
}

// {"cmd": "flush_log"}: writes the plugin log's buffered lines (it flushes on warnings and each second), so a reader
// of the file sees every line logged so far.
nlohmann::json FlushLog(Harness&, const nlohmann::json&)
{
    spdlog::default_logger()->flush();
    return {{"ok", true}};
}

constexpr Command cCommands[] = {{"memory_sites", false, &MemorySites}, {"perf", false, &Perf},
                                 {"stack_walk_check", false, &StackWalkCheck}, {"heap", false, &Heap},
                                 {"flush_log", false, &FlushLog}};
} // namespace

std::span<const Command> MemoryCommands()
{
    return cCommands;
}
} // namespace TestHarness
