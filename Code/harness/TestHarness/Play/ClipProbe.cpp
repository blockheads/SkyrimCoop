#include <AI/AIProcess.h>
#include <AnimationFileManager.h>
#include <Intercepts/TraceDetours.h>
#include <Misc/MiddleProcess.h>
#include <PlayerCharacter.h>
#include <TES.h>
#include <TestHarness/Play/ClipLine.h>
#include <TestHarness/Play/ClipProbe.h>
#include <TestHarness/Play/LocalPlay.h>
#include <adapters/Actors/Reference.h>
#include <atomic>
#include <chrono>
#include <map>
#include <vector>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;

struct Load
{
    const AnimationFileLoad* address;
    const char* stage;
    uint32_t kind;
    bool live;
    const BSRecursiveLock* lock;
    const void* callback;
    uint32_t priority;
};

// 63997 takes the caller locks before the manager lock. Copy just the fields here.
// Never resolve an actor, take a second lock or follow a borrowed pointer under this lock.
std::vector<Load> Snapshot(AnimationFileManager& aManager)
{
    std::vector<Load> loads;
    const auto add = [&](const AnimationFileLoad* apLoad, const char* apStage, uint32_t aPriority = 0) {
        if (apLoad)
            loads.push_back(
                {apLoad, apStage, apLoad->kind, apLoad->live, apLoad->lock, apLoad->callback, aPriority});
    };
    const BSScopedLock guard(aManager.lock);
    if (aManager.pending.data)
        for (const auto& row : aManager.pending)
            add(row.load, "pending", row.priority);
    add(aManager.loading, "loading");
    if (aManager.finished.data)
        for (const auto* load : aManager.finished)
            add(load, "finished");
    return loads;
}

struct Owner
{
    uint32_t form{};
    uint32_t handle{};
    uint64_t reader{};
    const void* callback{};
};

struct Witness
{
    const BSRecursiveLock* lock;
    Owner owner;
};

using Locks = std::map<const BSRecursiveLock*, Owner>;
std::atomic_bool s_held{}; // Only this flag crosses threads.
std::chrono::steady_clock::time_point s_release; // Commands and PollClipProbe both run on the game thread.
uint64_t s_next{};
Locks s_readers;
std::map<const AnimationFileLoad*, Witness> s_seen;
ClipLine s_line;

uint64_t WallClock()
{
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count());
}

void AddProcess(Locks& aOwners, const Actor* apActor, uint32_t aHandle)
{
    const auto* process = apActor ? apActor->currentProcess : nullptr;
    if (const auto* middle = process ? process->middleProcess : nullptr)
        aOwners[&middle->animationLock] = {apActor->formID, aHandle};
}

Locks ProcessLocks()
{
    Locks owners;
    if (const auto* player = PlayerCharacter::Get())
        AddProcess(owners, player, 0);
    if (const auto* lists = ProcessLists::Get())
        for (const auto* list : {&lists->highActorHandleArray, &lists->middleHighActorHandleArray})
            if (list->data)
                for (const auto handle : *list)
                {
                    const Coop::Native::Reference ref(handle);
                    AddProcess(owners, ref.Get(), handle);
                }
    return owners;
}

// Keep the first observation across deletion. A later occupant of an unknown
// address cannot prove ownership. Only a new non-copy lock needs a census.
void Remember(const std::vector<Load>& aLoads)
{
    std::optional<Locks> owners;
    std::map<const AnimationFileLoad*, Witness> seen;
    for (const auto& load : aLoads)
    {
        if (!load.live || !load.lock)
            continue;
        if (const auto it = s_seen.find(load.address); it != s_seen.end() && it->second.lock == load.lock)
        {
            seen.emplace(*it);
            continue;
        }
        if (const auto it = s_readers.find(load.lock); it != s_readers.end())
        {
            seen.emplace(load.address, Witness{load.lock, it->second});
            continue;
        }
        if (!owners)
            owners = ProcessLocks();
        const auto it = owners->find(load.lock);
        seen.emplace(load.address, Witness{load.lock, it != owners->end() ? it->second : Owner{}});
    }
    s_seen.swap(seen);
}

Json Describe(const Load& aLoad)
{
    Json row{{"stage", aLoad.stage}, {"kind", aLoad.kind}, {"live", aLoad.live}, {"owner", 0},
             {"owner_gone", nullptr}, {"callback_held", nullptr}};
    const auto it = s_seen.find(aLoad.address);
    if (it == s_seen.end() || !it->second.owner.form)
        return row;
    const auto& owner = it->second.owner;
    if (owner.reader)
    {
        // A copy can already be gone while its independent ClipReader still owns both objects.
        const auto reader = s_readers.find(aLoad.lock);
        const bool alive = reader != s_readers.end() && reader->second.reader == owner.reader;
        row["copy"] = owner.form;
        row["reader"] = owner.reader;
        row["owner_gone"] = !alive;
        row["callback_held"] = alive && owner.callback == aLoad.callback;
        return row;
    }
    const Coop::Native::Reference ref(Coop::ActorSource{{}, owner.form, owner.handle});
    const auto* process = ref.Get() ? ref.Get()->currentProcess : nullptr;
    auto* middle = process ? process->middleProcess : nullptr;
    const bool gone = !middle || &middle->animationLock != aLoad.lock;
    row["owner"] = owner.form;
    row["owner_gone"] = gone;
    if (aLoad.kind == 4)
    {
        bool held{};
        if (!gone)
        {
            const BSScopedLock guard(middle->animationLock);
            held = aLoad.callback && middle->instantClipsLoaded == aLoad.callback;
        }
        row["callback_held"] = held;
    }
    return row;
}
} // namespace

void WatchClipReader(const BSRecursiveLock& aLock, const void* apCallback, uint32_t aCopy)
{
    if (apCallback)
    {
        s_readers[&aLock] = {aCopy, 0, ++s_next, apCallback};
        s_line.Asked(&aLock, aCopy, WallClock());
    }
    else
        s_readers.erase(&aLock);
}

void WatchClipLine(AnimationFileManager& aManager)
{
    std::vector<LineLoad> line;
    for (const auto& load : Snapshot(aManager))
        if (load.live && std::string_view(load.stage) != "finished")
            line.push_back({load.lock, load.priority, std::string_view(load.stage) == "loading"});
    s_line.Updated(line, WallClock());
}

bool ClipJobHeld() noexcept
{
    return s_held.load();
}

void PollClipProbe()
{
    if (const auto now = WallClock(); s_line.AwaitsPlay(now))
        for (const auto& pose : Coop::LocalPlay::Played())
            s_line.Played(pose.actor.form, pose.tick, pose.due, pose.level, now);
    if (!ClipJobHeld())
        return;
    // Scenario cleanup normally releases the job. The runner may have exited without a reply.
    if (std::chrono::steady_clock::now() >= s_release)
    {
        s_held.store(false);
        s_seen.clear();
        return;
    }
    if (auto* manager = AnimationFileManager::Get())
        Remember(Snapshot(*manager));
    else
        StopClipProbe();
}

void ReleaseClipJob() noexcept
{
    s_held.store(false);
}

void StopClipProbe()
{
    ReleaseClipJob();
    s_seen.clear();
    s_readers.clear();
    s_line.Clear();
}

std::optional<Json> ClipProbe(std::string_view aCommand, const Json& aRequest)
{
    if (aCommand == "clip_waits")
    {
        Json result{{"ok", true}, {"waits", Json::array()}};
        for (const auto& wait : s_line.Since(aRequest.value("since", uint64_t{})))
            result["waits"].push_back({{"copy", wait.copy}, {"asked", wait.asked}, {"finished", wait.finished},
                                       {"ready", wait.ready}, {"ahead", wait.ahead}, {"served", wait.served},
                                       {"updates", wait.updates}, {"passed_over", wait.passedOver}});
        return result;
    }
    if (aCommand != "clip_loads")
        return {};
    if (aRequest.contains("hold") && !aRequest["hold"].is_boolean())
        return Json{{"ok", false}, {"error", "clip_loads expects a boolean hold"}};
    const bool hold = aRequest.value("hold", ClipJobHeld());
    auto* manager = AnimationFileManager::Get();
    if (!manager || (hold && !Hooks::Trace::ClipJob::Installed()))
    {
        s_held.store(false);
        s_seen.clear();
        return Json{{"ok", false}, {"error", manager ? "clip hold requires the animation file job probe (63980)"
                                                    : "animation file manager unavailable"}};
    }
    if (hold && !ClipJobHeld())
        s_release = std::chrono::steady_clock::now() + std::chrono::minutes(3);
    s_held.store(hold);
    const auto loads = Snapshot(*manager);
    Remember(loads);
    Json result{{"ok", true}, {"held", hold}, {"loads", Json::array()}};
    for (const auto& load : loads)
        result["loads"].push_back(Describe(load));
    if (!hold)
        s_seen.clear();
    return result;
}
} // namespace TestHarness
