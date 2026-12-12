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
    ClipReader(ClipLock& aLock, ClipCallback& aCallback) : lock(aLock), callback(&aCallback)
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

    void Deliver(uint64_t aToken)
    {
        const std::lock_guard guard(lock);
        std::exchange(callback, nullptr)->Loaded(aToken);
    }

    BSRecursiveLock engineLock{};
    void* engineCallback{};
    ClipLock& lock;
    ClipCallback* callback;
};
} // namespace

struct PlayerAnimation::Files
{
    uint64_t next{};
    std::map<uint64_t, std::unique_ptr<ClipReader>> pending;
    std::map<uint64_t, std::unique_ptr<FileSet>> ready;
    std::map<uint64_t, std::pair<ActorKey, std::unique_ptr<FileSet>>> movement;
};

PlayerAnimation::PlayerAnimation(PlayerCopies& aCopies, EngineGraphCalls aEngine)
    : m_copies(aCopies), m_engine(aEngine), m_files(std::make_unique<Files>())
{
}

PlayerAnimation::~PlayerAnimation() = default;

bool PlayerAnimation::QueueClips(const ActorKey& aActor, const ClipSet& aClip, ClipLock& aLock, ClipCallback& aCallback)
{
    const auto ref = m_copies.Resolve(aActor);
    auto* actor = ref.Get();
    const auto* process = actor ? actor->currentProcess : nullptr;
    if (!process || !process->highProcess || !process->middleProcess || !process->middleProcess->animationSets)
        return false;

    ENGINE_FUNCTION(queue, 43621);
    const auto token = ++m_files->next;
    auto& reader = m_files->pending[token];
    reader = std::make_unique<ClipReader>(aLock, aCallback);
    BSFixedString event(aClip.event.c_str());
    void* request{};
    {
        const BSScopedLock guard(reader->engineLock);
        request = queue(&event, actor, aClip.slot, aClip.slot == 4 ? 5 : 1, reader->engineCallback, &reader->engineLock,
                        true);
    }
    event.Release();
    if (request || reader->Result().done.load())
        return true;
    m_files->pending.erase(token);
    return false;
}

bool PlayerAnimation::PollClipReaders()
{
    std::erase_if(m_files->pending, [this](const auto& aRow) {
        auto& [token, reader] = aRow;
        auto& result = reader->Result();
        if (!result.done.load(std::memory_order_acquire) || reader->engineLock.m_counter)
            return false;
        // Synchronize with 63997's final unlock before retiring either address.
        {
            const BSScopedLock guard(reader->engineLock);
        }
        if (reader->callback)
        {
            auto set = std::make_unique<FileSet>();
            std::swap(set->files, result.loaded.files);
            m_files->ready.emplace(token, std::move(set));
            reader->Deliver(token);
        }
        return true;
    });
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
        actor->GraphKey(0) != channel->binding.graph)
        return false;
    const auto set = m_files->ready.extract(aSet);
    if (!set)
        return false;
    if (aClip.slot == 47)
    {
        // Movement idles have no process slot. Retain their handles until replacement or retirement.
        m_files->movement[aActor.registration] = {aActor, std::move(set.mapped())};
        return true;
    }
    ENGINE_FUNCTION(keep, 40055);
    auto& middle = *process->middleProcess;
    const BSScopedLock guard(middle.animationLock);
    if (!middle.animationSets ||
        (aClip.slot == 4 ? middle.animationSets->instantLoad : middle.animationSets->actionLoad))
        return false;
    keep(process, aClip.slot, &set.mapped()->files);
    return true;
}

void PlayerAnimation::ReleaseClips(uint64_t aSet)
{
    m_files->ready.erase(aSet);
}

void PlayerAnimation::DrainClipReaders()
{
    m_channels.store(nullptr);
    // On a world change the next game's frame pump reaps these readers. The old
    // game can release its callbacks immediately. Never cancel a request in 63997.
    for (auto& [id, reader] : m_files->pending)
        if (reader->callback)
            reader->Deliver(0);
    m_files->movement.clear();
    m_files->ready.clear();
}
} // namespace Coop::Native
