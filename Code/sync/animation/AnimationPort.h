#pragma once
#include <animation/ReplayTypes.h>
#include <atomic>
#include <memory>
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

// Only valid inside the engine's animation job. Never retain its update data or scratch.
struct GraphTarget
{
    virtual ~GraphTarget() = default;
    [[nodiscard]] virtual bool RestoreGraph(const ActorKey& aActor, const GraphPoint& aPoint) = 0;
    [[nodiscard]] virtual bool SendEvent(const ActorKey& aActor, uint16_t aEvent, const GraphVariables& aVariables) = 0;
    [[nodiscard]] virtual bool StepGraph(const ActorKey& aActor, float aStep, const GraphVariables& aVariables) = 0;
    [[nodiscard]] virtual bool Generate(const ActorKey& aActor) = 0;
};

enum class GraphResult : uint8_t
{
    Waiting,
    Running,
    Applied,
    Failed
};

// The stream owns the batch. A worker borrows it once, on the exact registration it was prepared for.
class GraphJob
{
  public:
    GraphJob(const PlaybackActor& aActor, std::optional<GraphPoint> aPoint, std::vector<GraphInput> aInputs,
             uint64_t aTick);
    [[nodiscard]] GraphResult Execute(const ActorKey& aKey, GraphTarget& aTarget);
    [[nodiscard]] GraphResult Result() const
    {
        return m_result.load(std::memory_order_acquire);
    }
    const ActorKey actor;
    const uint64_t tick;

  private:
    [[nodiscard]] bool Apply(GraphTarget& aTarget) const;
    std::optional<GraphPoint> m_point;
    std::vector<GraphInput> m_inputs;
    std::atomic<GraphResult> m_result{GraphResult::Waiting};
};

struct AnimationPort
{
    virtual ~AnimationPort() = default;
    [[nodiscard]] virtual std::optional<NativeGraph> ObserveGraph(WorldId aWorld, ActorLife aBody) const = 0;
    [[nodiscard]] virtual std::optional<GraphPoint> Capture(const ActorKey& aActor) const = 0;
    virtual std::vector<GraphRecording> Collect(WorldId aWorld, ActorLife aPlayer, uint64_t aNow) = 0;
    virtual void Submit(const PlaybackActor& aActor, std::weak_ptr<GraphJob> aJob) = 0;

    // A true return promises exactly one callback, possibly before the call returns.
    [[nodiscard]] virtual bool QueueClips(const ActorKey& aActor, const ClipSet& aClip, ClipLock& aLock,
                                          ClipCallback& aCallback) = 0;
    [[nodiscard]] virtual bool BindClips(const ActorKey& aActor, const ClipSet& aClip, uint64_t aSet) = 0;
    virtual void ReleaseClips(uint64_t aSet) = 0;
    // Poll between frames. A native queue can depend on another file job next frame.
    [[nodiscard]] virtual bool PollClipReaders() = 0;
    // Drop this world's borrowers. A private native reader may outlive the world.
    virtual void DrainClipReaders() = 0;
};
} // namespace Coop
