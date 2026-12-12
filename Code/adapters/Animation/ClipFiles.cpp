#include <AI/AIProcess.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Havok.h>
#include <Functions/Misc.h>
#include <Misc/BSFixedString.h>
#include <Misc/MiddleProcess.h>
#include <NoCopyMove.h>
#include <adapters/Animation/PlayerAnimation.h>
#include <adapters/Players/Reference.h>
#include <utility>

namespace Coop::Native
{
namespace
{
struct FileSet
{
    FileSet() = default;
    NO_COPY_MOVE(FileSet);
    AnimationClipSet files{};

    ~FileSet()
    {
        ENGINE_FUNCTION(release, 38275);
        if (files.size)
            release(&files, true);
    }
};

// IAnimationSetCallbackFunctor. 63997 borrows both the callback and the lock without
// taking references. No actor, process or portable callback is accessed by its worker.
struct Completion
{
    virtual ~Completion() = default;
    virtual void Loaded(uint32_t, AnimationClipSet* apFiles)
    {
        if (apFiles)
        {
            std::swap(loaded.files.data, apFiles->data);
            std::swap(loaded.files.size, apFiles->size);
            std::swap(loaded.files.capacity, apFiles->capacity);
        }
        done.store(true, std::memory_order_release);
    }

    volatile LONG references{};
    FileSet loaded;
    std::atomic<bool> done;
};
static_assert(offsetof(Completion, references) == 8);

struct ClipReader
{
    NO_COPY_MOVE(ClipReader);
    ClipReader()
    {
        ENGINE_FUNCTION(assign, 39731);
        assign(&engineCallback, new Completion);
    }
    ~ClipReader()
    {
        ENGINE_FUNCTION(assign, 39731);
        assign(&engineCallback, nullptr);
    }

    [[nodiscard]] Completion& Result() const
    {
        return *static_cast<Completion*>(engineCallback);
    }

    [[nodiscard]] bool Finished()
    {
        if (!Result().done.load(std::memory_order_acquire) || engineLock.m_counter)
            return false;
        // Synchronize with 63997's final unlock before retiring either address.
        const BSScopedLock guard(engineLock);
        return true;
    }

    BSRecursiveLock engineLock{};
    void* engineCallback{};
    uint64_t started{GetTickCount64()};
    bool detached{};
};
} // namespace

struct PlayerAnimation::Files
{
    uint64_t next{};
    std::map<uint64_t, std::unique_ptr<ClipReader>> pending;
    std::map<uint64_t, std::pair<ActorKey, std::unique_ptr<FileSet>>> movement;
};

PlayerAnimation::PlayerAnimation(PlayerCopies& aCopies, EngineGraphCalls aEngine)
    : m_copies(aCopies), m_engine(aEngine), m_files(std::make_unique<Files>())
{
}

PlayerAnimation::~PlayerAnimation()
{
    // A hot unload checks Reap first. At process exit the engine and its allocators
    // may have gone away. Never run a file callback destructor against a dead engine.
    if (!m_files->pending.empty() || !m_files->movement.empty())
        (void)m_files.release(); // NOLINT(bugprone-unused-return-value): OS reclamation only at process exit
}

uint64_t PlayerAnimation::QueueClips(const ActorKey& aActor, const ClipSet& aClip)
{
    const auto ref = m_copies.Resolve(aActor);
    auto* actor = ref.Get();
    const auto* process = actor ? actor->currentProcess : nullptr;
    if (!process || !process->highProcess || !process->middleProcess || !process->middleProcess->animationSets)
        return 0;

    ENGINE_FUNCTION(queue, 43621);
    const auto token = ++m_files->next;
    auto& reader = m_files->pending[token];
    reader = std::make_unique<ClipReader>();
    BSFixedString event(aClip.event.c_str());
    void* request{};
    {
        const BSScopedLock guard(reader->engineLock);
        request = queue(&event, actor, aClip.slot, aClip.slot == 4 ? 5 : 1, reader->engineCallback, &reader->engineLock,
                        true);
    }
    event.Release();
    if (request || reader->Result().done.load())
        return token;
    m_files->pending.erase(token);
    return 0;
}

std::optional<uint64_t> PlayerAnimation::PollClips(uint64_t aRequest)
{
    const auto it = m_files->pending.find(aRequest);
    if (it == m_files->pending.end() || it->second->detached)
        return 0;
    if (!it->second->Finished())
        return {};
    return aRequest;
}

ClipStatus PlayerAnimation::Clips() const
{
    const uint64_t now = GetTickCount64();
    ClipStatus status{m_files->pending.size()};
    for (const auto& [id, reader] : m_files->pending)
    {
        status.detached += reader->detached;
        status.oldestMs = std::max(status.oldestMs, now - reader->started);
    }
    return status;
}

bool PlayerAnimation::ReapAndCheckIdle()
{
    std::erase_if(m_files->pending, [](const auto& aRow) { return aRow.second->detached && aRow.second->Finished(); });
    std::erase_if(m_files->movement, [this](const auto& aRow) {
        const auto& key = aRow.second.first;
        const auto channel = Find(key.world, key.body);
        return !channel || channel->binding.key != key;
    });
    return m_files->pending.empty();
}

bool PlayerAnimation::BindClips(const ActorKey& aActor, const ClipSet& aClip, uint64_t aSet)
{
    const auto ref = m_copies.Resolve(aActor);
    auto* actor = ref.Get();
    auto* process = actor ? actor->currentProcess : nullptr;
    const auto channel = Find(aActor.world, aActor.body);
    if (!channel || channel->binding.key != aActor || !process || !process->middleProcess ||
        actor->GraphKey(0) != channel->binding.graph->address)
        return false;
    const auto it = m_files->pending.find(aSet);
    if (it == m_files->pending.end() || it->second->detached)
        return false;
    if (!it->second->Finished())
    {
        it->second->detached = true;
        return false;
    }
    const auto load = m_files->pending.extract(it);
    auto& files = load.mapped()->Result().loaded.files;
    if (aClip.slot == 47)
    {
        // Movement idles have no process slot. Retain their handles until replacement or retirement.
        auto held = std::make_unique<FileSet>();
        std::swap(held->files, files);
        m_files->movement[aActor.registration] = {aActor, std::move(held)};
        return true;
    }
    ENGINE_FUNCTION(keep, 40055);
    auto& middle = *process->middleProcess;
    const BSScopedLock guard(middle.animationLock);
    if (!middle.animationSets ||
        (aClip.slot == 4 ? middle.animationSets->instantLoad : middle.animationSets->actionLoad))
        return false;
    keep(process, aClip.slot, &files);
    return true;
}

void PlayerAnimation::ReleaseClips(uint64_t aSet)
{
    const auto it = m_files->pending.find(aSet);
    if (it == m_files->pending.end())
        return;
    if (it->second->Finished())
        m_files->pending.erase(it);
    else
        it->second->detached = true;
}

void PlayerAnimation::StopAnimation()
{
    m_channels.store(nullptr);
    // No wait. The loader can need another frame and still owns both addresses.
    for (auto& [id, reader] : m_files->pending)
        reader->detached = true;
}
} // namespace Coop::Native
