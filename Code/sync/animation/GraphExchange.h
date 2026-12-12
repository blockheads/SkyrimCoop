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
    void Update(uint64_t aTick, float aStep, GraphVariables aVariables, std::optional<GraphPoint> aPoint);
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
    size_t m_buffered{};
    uint64_t m_firstOperation{};
    std::vector<GraphRecording> m_pending;
};
} // namespace Coop
