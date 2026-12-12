#include <animation/RecordingPort.h>
#include <utility>

namespace Coop
{
void GraphRecorder::Append(GraphInput aInput)
{
    if (!m_next.update && m_pending.empty())
        return; // No anchor yet. The first restore already includes these inputs.
    auto* run = m_pending.empty() ? nullptr : std::get_if<GraphRun>(&m_pending.back().data);
    if (!run || run->inputs.size() == 1024)
    {
        m_pending.push_back({m_key, GraphRun{m_next}});
        run = &std::get<GraphRun>(m_pending.back().data);
    }
    if (aInput.kind == GraphOperation::Update)
        ++m_next.update;
    ++m_next.operation;
    run->inputs.push_back(std::move(aInput));
}

void GraphRecorder::Update(uint64_t aTick, float aStep, GraphVariables aVariables, std::optional<GraphPoint> aPoint)
{
    const std::lock_guard guard(m_mutex);
    if (aPoint && !aPoint->state.empty())
    {
        aPoint->next = m_next;
        aPoint->tick = aTick;
        aPoint->variables = aVariables;
        m_pending.push_back({m_key, std::move(*aPoint)});
        m_wanted.store(false);
    }
    Append({GraphOperation::Update, aTick, aStep, 0, std::move(aVariables)});
}

void GraphRecorder::Event(uint16_t aEvent, GraphVariables aVariables)
{
    const std::lock_guard guard(m_mutex);
    Append({GraphOperation::Event, 0, 0, aEvent, std::move(aVariables)});
}

void GraphRecorder::Generate()
{
    const std::lock_guard guard(m_mutex);
    Append({GraphOperation::Generate});
}

void GraphRecorder::Load(ClipSet aSet)
{
    const std::lock_guard guard(m_mutex);
    Append({GraphOperation::Load, 0, 0, 0, {}, std::move(aSet)});
}

std::vector<GraphRecording> GraphRecorder::Drain()
{
    const std::lock_guard guard(m_mutex);
    return std::exchange(m_pending, {});
}
} // namespace Coop
