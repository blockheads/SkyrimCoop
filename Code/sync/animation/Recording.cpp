#include <animation/GraphExchange.h>
#include <animation/rules/Stream.h>
#include <animation/rules/Variables.h>
#include <utility>

namespace Coop
{
void GraphRecorder::Append(GraphInput aInput)
{
    const auto step = PlanRecording(m_started, aInput.kind);
    if (step == RecordInput::AwaitPoint)
        return;
    if (step == RecordInput::Compare)
    {
        auto& words = aInput.variables.words;
        if (auto changes = ChangedWords(m_words, words))
        {
            m_words = std::exchange(words, {});
            aInput.incremental = true;
            aInput.changes = std::move(*changes);
        }
        else
            m_words = words;
    }
    m_buffered += sizeof(GraphInput) + aInput.changes.size() * sizeof(WordChange) +
                  aInput.picks.size() * sizeof(NodePick) + aInput.variables.words.size() * sizeof(uint32_t) +
                  aInput.clip.event.size();
    if (DropsBacklog(m_buffered, m_next.operation - m_firstOperation))
    {
        m_pending.clear();
        m_step.reset();
        m_buffered = 0;
        m_firstOperation = m_next.operation;
        m_started = false;
        RequestPoint();
        return;
    }
    auto* run = m_pending.empty() ? nullptr : std::get_if<GraphRun>(&m_pending.back().data);
    if (!run || run->inputs.size() == 1024)
    {
        m_pending.push_back({m_key, GraphRun{m_next}});
        run = &std::get<GraphRun>(m_pending.back().data);
    }
    if (aInput.kind == GraphOperation::Update)
        ++m_next.update;
    ++m_next.operation;
    if (aInput.kind == GraphOperation::Update)
        m_step = StepLocation{m_pending.size() - 1, run->inputs.size()};
    run->inputs.push_back(std::move(aInput));
}

void GraphRecorder::BeginUpdate(uint64_t aTick, float aStep, GraphVariables aVariables,
                                std::optional<GraphPoint> aPoint)
{
    const std::lock_guard guard(m_mutex);
    if (aPoint && !aPoint->state.empty())
    {
        m_started = true;
        m_words.clear();
        m_buffered += aPoint->state.size() + aVariables.words.size() * sizeof(uint32_t);
        aPoint->next = m_next;
        aPoint->tick = aTick;
        aPoint->variables = aVariables;
        m_pending.push_back({m_key, std::move(*aPoint)});
        m_wanted.store(false);
    }
    Append({GraphOperation::Update, aTick, aStep, 0, std::move(aVariables)});
}

void GraphRecorder::EndUpdate(std::vector<NodePick> aPicks)
{
    const std::lock_guard guard(m_mutex);
    if (!m_step)
        return;
    auto& run = std::get<GraphRun>(m_pending[m_step->run].data);
    m_buffered += aPicks.size() * sizeof(NodePick);
    run.inputs[m_step->input].picks = std::move(aPicks);
    m_step.reset();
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
    if (m_step)
        return {};
    m_buffered = 0;
    m_firstOperation = m_next.operation;
    return std::exchange(m_pending, {});
}
} // namespace Coop
