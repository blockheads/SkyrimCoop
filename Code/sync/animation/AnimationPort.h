#pragma once
#include <animation/ReplayTypes.h>
#include <mutex>

namespace Coop
{
// 63997 can cache the lock before the callback and reenter during it.
class ClipLock
{
  public:
    void lock()
    {
        m_mutex.lock();
        ++m_depth;
    }
    void unlock()
    {
        --m_depth;
        m_mutex.unlock();
    }
    [[nodiscard]] bool Released()
    {
        const std::unique_lock guard(m_mutex, std::try_to_lock);
        return guard.owns_lock() && m_depth == 0;
    }

  private:
    std::recursive_mutex m_mutex;
    unsigned m_depth{};
};

struct ClipCallback
{
    virtual ~ClipCallback() = default;
    // Under the requester lock. Zero denotes a failed load.
    virtual void Loaded(uint64_t aSet) = 0;
};

struct AnimationPort
{
    virtual ~AnimationPort() = default;
    [[nodiscard]] virtual std::optional<NativeGraph> ObserveGraph(WorldId aWorld, ActorLife aBody) const = 0;
    [[nodiscard]] virtual std::optional<GraphPoint> Capture(const ActorKey& aActor) const = 0;
    [[nodiscard]] virtual bool RestoreGraph(const PlaybackActor& aActor, const GraphPoint& aPoint) = 0;
    [[nodiscard]] virtual bool SendEvent(const PlaybackActor& aActor, uint16_t aEvent,
                                         const GraphVariables& aVariables) = 0;
    [[nodiscard]] virtual bool StepGraph(const PlaybackActor& aActor, float aStep,
                                         const GraphVariables& aVariables) = 0;
    [[nodiscard]] virtual bool Generate(const PlaybackActor& aActor) = 0;

    // A true return promises exactly one callback, possibly before the call returns.
    [[nodiscard]] virtual bool QueueClips(const ActorKey& aActor, const ClipSet& aClip, ClipLock& aLock,
                                          ClipCallback& aCallback) = 0;
    [[nodiscard]] virtual bool BindClips(const ActorKey& aActor, const ClipSet& aClip, uint64_t aSet) = 0;
    virtual void ReleaseClips(uint64_t aSet) = 0;
    // During teardown, finish queued jobs that need the main loop. Jobs already on workers
    // must be free to complete independently once this returns.
    virtual void DrainClipReaders() = 0;
};
} // namespace Coop
