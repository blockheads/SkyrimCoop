#include <CrashHandler.h>
#include <Havok/bhkCollision.h>
#include <NetImmerse/NiNode.h>
#include <ScopedSet.h>
#include <TESObjectREFR.h>
#include <TestHarness/Play/BodyReads.h>
#include <Intercepts/TraceDetours.h>
#include <TestHarness/Play/WakeWatch.h>
#include <array>
#include <atomic>
#include <chrono>
#include <format>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>
#include <windows.h>

namespace TestHarness
{
namespace
{
using Bodies::Error;
using Bodies::Json;

struct Event
{
    const char* what;
    uint32_t form;
    int64_t time = std::chrono::time_point_cast<std::chrono::microseconds>(std::chrono::system_clock::now())
                       .time_since_epoch()
                       .count();
    uint32_t thread{}, through{}, base{};
    int motion{-1}, depth{};
    std::array<void*, 48> frames{};
};

struct Body
{
    uint32_t form;
    bool awake;
};

struct Watch
{
    std::map<uint32_t, uint32_t> handles; // Frame thread only. A form number can be reused.
    std::mutex mutex;
    std::map<const void*, Body> bodies;
    std::map<const void*, uint32_t> islands;
    std::vector<Event> events;
    size_t dropped{};

    void Push(const Event& aEvent)
    {
        if (events.size() < 4096)
            events.push_back(aEvent);
        else
            ++dropped;
    }
};

std::atomic<std::shared_ptr<Watch>> s_watch;
thread_local const hkpRigidBody* s_activating{};

// Resolve modules between frames, never under the Havok write lock.
std::string Frame(void* apAddress)
{
    const auto address = reinterpret_cast<uintptr_t>(apAddress);
    HMODULE module{};
    char path[MAX_PATH]{};
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           static_cast<LPCSTR>(apAddress), &module))
    {
        const auto length = GetModuleFileNameA(module, path, MAX_PATH);
        if (length && length < MAX_PATH)
        {
            const std::string_view name(path, length);
            return std::format("{}+0x{:X}", name.substr(name.find_last_of("\\/") + 1),
                               address - reinterpret_cast<uintptr_t>(module));
        }
    }
    return std::format("0x{:X}", address);
}

Json Write(const Event& aEvent)
{
    Json result{{"t", aEvent.time}, {"ref", aEvent.form}, {"what", aEvent.what}};
    if (aEvent.thread)
    {
        result["thread"] = aEvent.thread;
        auto stack = Json::array();
        for (int i = 0; i < aEvent.depth; ++i)
            stack.push_back(Frame(aEvent.frames[static_cast<size_t>(i)]));
        result["stack"] = std::move(stack);
    }
    if (aEvent.motion >= 0)
        result["through"] = {{"ref", aEvent.through}, {"base", aEvent.base}, {"motion", aEvent.motion}};
    return result;
}

void Capture(const void* apKey, bool aIsland)
{
    const auto watch = s_watch.load();
    if (!watch)
        return;
    uint32_t form{};
    {
        const std::lock_guard guard(watch->mutex);
        if (aIsland)
        {
            if (const auto it = watch->islands.find(apKey); it != watch->islands.end())
                form = it->second;
        }
        else if (const auto it = watch->bodies.find(apKey); it != watch->bodies.end())
            form = it->second.form;
    }
    if (!form)
        return;
    Event event{aIsland ? "mark_island" : "activate", form};
    event.thread = GetCurrentThreadId();
    event.depth = CrashHandler::CaptureStack(event.frames.data(), static_cast<int>(event.frames.size()), 2);
    if (aIsland && s_activating)
    {
        const auto* ref = ReferenceOf(*s_activating);
        event.through = ref ? ref->formID : 0;
        event.base = ref && ref->baseForm ? ref->baseForm->formID : 0;
        event.motion = s_activating->motionType;
    }
    const std::lock_guard guard(watch->mutex);
    watch->Push(event);
}
} // namespace

void WatchActivation(void* apEntity, Engine::SignatureOf<60849>* apReal)
{
    Capture(apEntity, false);
    // An unwatched body can wake a watched island.
    const ScopedSet active(s_activating, static_cast<const hkpRigidBody*>(apEntity));
    apReal(apEntity);
}

void WatchIsland(const void* apIsland)
{
    Capture(apIsland, true);
}

void PollWakeWatch()
{
    const auto watch = s_watch.load();
    if (!watch)
        return;
    // Collect before taking the recorder lock. Activation can already hold the world's write lock.
    std::map<const void*, Body> bodies;
    std::map<const void*, uint32_t> islands;
    for (const auto& [form, handle] : watch->handles)
    {
        auto* ref = Bodies::Reference(form);
        auto* root = ref && ref->GetHandle().handle.iBits == handle ? ref->GetNiNode() : nullptr;
        if (!root)
            continue;
        for (const auto* part : RigidBodiesOf(*root))
        {
            const auto* body = part ? part->referencedObject : nullptr;
            auto* world = body ? WorldOf(*body) : nullptr;
            if (!world)
                continue;
            const hkpSimulationIsland* island{};
            bool awake{};
            {
                const BSReadLockGuard read(world->worldLock);
                island = body->simulationIsland;
                awake = body->IsActive();
            }
            bodies[body] = {form, awake};
            if (island)
                islands.try_emplace(island, form);
        }
    }

    const std::lock_guard guard(watch->mutex);
    for (const auto& [address, body] : bodies)
    {
        const auto it = watch->bodies.find(address);
        if (it != watch->bodies.end() && it->second.form == body.form && it->second.awake != body.awake)
            watch->Push({body.awake ? "woke" : "slept", body.form});
    }
    watch->bodies.swap(bodies);
    watch->islands.swap(islands);
}

void StopWakeWatch()
{
    s_watch.store(nullptr);
}

std::optional<Json> WakeWatch(std::string_view aCommand, const Json& aRequest)
{
    if (aCommand != "activate_watch")
        return {};
    if (aRequest.contains("stop") && !aRequest["stop"].is_boolean())
        return Error("activate_watch expects a boolean stop");

    auto watch = s_watch.load();
    if (const auto it = aRequest.find("refs"); it != aRequest.end())
    {
        if (!it->is_array() || it->empty() || it->size() > 128)
            return Error("activate_watch expects 1 to 128 references");
        if (!watch)
            watch = std::make_shared<Watch>();
        auto handles = watch->handles;
        for (const auto& id : *it)
        {
            const auto form = Bodies::Number(id);
            const auto* ref = Bodies::Reference(form);
            if (!ref)
                return Error("activate_watch reference unavailable");
            const auto handle = ref->GetHandle().handle.iBits;
            if (!handle || handle == *TESObjectREFR::GetNullHandle())
                return Error("activate_watch reference has no handle");
            handles[form] = handle;
        }
        if (handles.size() > 128)
            return Error("too many watched references");
        watch->handles = std::move(handles);
        s_watch.store(watch);
        PollWakeWatch();
    }
    if (!watch)
        return Error("no active wake watch");
    if (aRequest.value("stop", false))
        StopWakeWatch();
    std::vector<Event> events;
    size_t dropped{};
    {
        const std::lock_guard guard(watch->mutex);
        events.swap(watch->events);
        dropped = std::exchange(watch->dropped, 0);
    }
    char disabled[2048]{};
    if (GetEnvironmentVariableA("SKYRIMCOOP_DISABLE_HOOKS", disabled, sizeof(disabled)) >= sizeof(disabled))
        disabled[0] = '\0';
    Json result{{"ok", true}, {"dropped", dropped}, {"disabled_hooks", std::string(disabled)},
                {"callers_available", Hooks::Trace::ActivateBody::Installed() && Hooks::Trace::ActivateIsland::Installed()}, {"events", Json::array()}};
    for (const auto& event : events)
        result["events"].push_back(Write(event));
    return result;
}
} // namespace TestHarness
