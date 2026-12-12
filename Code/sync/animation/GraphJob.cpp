#include <animation/AnimationPort.h>
#include <utility>

namespace Coop
{
GraphJob::GraphJob(const PlaybackActor& aActor, std::optional<GraphPoint> aPoint, std::vector<GraphInput> aInputs,
                   uint64_t aTick)
    : actor(aActor.Key()), tick(aTick), m_point(std::move(aPoint)), m_inputs(std::move(aInputs))
{
}

GraphResult GraphJob::Execute(const ActorKey& aKey, GraphTarget& aTarget)
{
    auto expected = GraphResult::Waiting;
    if (!m_result.compare_exchange_strong(expected, GraphResult::Running))
        return expected;
    const auto result = aKey == actor && Apply(aTarget) ? GraphResult::Applied : GraphResult::Failed;
    m_result.store(result, std::memory_order_release);
    return result;
}

bool GraphJob::Apply(GraphTarget& aTarget) const
{
    if (m_point && !aTarget.RestoreGraph(actor, *m_point))
        return false;
    for (const auto& input : m_inputs)
    {
        switch (input.kind)
        {
        case GraphOperation::Event:
            if (!aTarget.SendEvent(actor, input.event, input.variables))
                return false;
            break;
        case GraphOperation::Update:
            if (!aTarget.StepGraph(actor, input.step, input.variables))
                return false;
            break;
        case GraphOperation::Generate:
            if (!aTarget.Generate(actor))
                return false;
            break;
        case GraphOperation::Load:
            return false; // Loads are barriers, serviced between frames.
        }
    }
    return true;
}
} // namespace Coop
