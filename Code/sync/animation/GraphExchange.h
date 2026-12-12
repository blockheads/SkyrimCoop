#pragma once
#include <animation/ReplayTypes.h>
#include <atomic>
#include <mutex>

namespace Coop
{
// Only valid inside the engine's animation job. Never retain its update data or scratch.
struct GraphTarget
{
    virtual ~GraphTarget() = default;
    [[nodiscard]] virtual bool RestoreGraph(const ActorKey& aActor, const GraphPoint& aPoint) = 0;
    [[nodiscard]] virtual std::vector<GraphProp> Props(const ActorKey& aActor) const = 0;
    virtual void Unload(const ActorKey& aActor, uint32_t aForm) = 0;
    virtual void Hold(const ActorKey& aActor, GraphProp aProp) = 0;
    [[nodiscard]] virtual GraphEvent SendEvent(const ActorKey& aActor, uint16_t aEvent,
                                               const GraphVariables& aVariables) = 0;
    [[nodiscard]] virtual bool StepGraph(const ActorKey& aActor, const GraphInput& aStep) = 0;
    [[nodiscard]] virtual bool Generate(const ActorKey& aActor, uint64_t aTick) = 0;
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
    [[nodiscard]] GraphEvent BodyEvent() const
    {
        return Result() == GraphResult::Applied ? m_bodyEvent : GraphEvent::Missing;
    }
    const ActorKey actor;
    const uint64_t tick;

  private:
    [[nodiscard]] bool Apply(GraphTarget& aTarget);
    GraphEvent m_bodyEvent{}; // Published by the release store of the job result.
    std::optional<GraphPoint> m_point;
    std::vector<GraphInput> m_inputs;
    std::atomic<GraphResult> m_result{GraphResult::Waiting};
};

// One producer registration. A point describes the state immediately BEFORE the following step.
// Only the short value transfer is locked. The engine never runs inside this lock.
class GraphRecorder
{
  public:
    explicit GraphRecorder(ActorKey aKey) : m_key(aKey), m_next{{aKey.body, aKey.graph}}
    {
    }
    void RequestPoint()
    {
        m_wanted.store(true);
    }
    [[nodiscard]] bool WantsPoint() const
    {
        return m_wanted.load();
    }
    void BeginUpdate(uint64_t aTick, float aStep, GraphVariables aVariables, std::optional<GraphPoint> aPoint);
    void EndUpdate(std::vector<NodePick> aPicks);
    void Event(uint16_t aEvent, GraphVariables aVariables);
    void Generate();
    void Load(ClipSet aSet);
    [[nodiscard]] std::vector<GraphRecording> Drain();

  private:
    void Append(GraphInput aInput);
    const ActorKey m_key;
    std::atomic<bool> m_wanted{true};
    std::mutex m_mutex;
    GraphCursor m_next;
    bool m_started{};
    // The step precedes any events raised inside it. Do not publish until its external choices are known.
    struct StepLocation
    {
        size_t run;
        size_t input;
    };
    std::optional<StepLocation> m_step;
    size_t m_buffered{};
    uint64_t m_firstOperation{};
    std::vector<uint32_t> m_words;
    std::vector<GraphRecording> m_pending;
};
} // namespace Coop
