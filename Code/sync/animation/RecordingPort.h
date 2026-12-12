#pragma once
#include <animation/ReplayTypes.h>
#include <atomic>
#include <mutex>

namespace Coop
{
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
    std::vector<GraphRecording> m_pending;
};
} // namespace Coop
