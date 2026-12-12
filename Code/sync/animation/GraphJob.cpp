#include <animation/AnimationPort.h>
#include <animation/rules/Replay.h>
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

bool GraphJob::Apply(GraphTarget& aTarget)
{
    if (m_point)
    {
        if (!aTarget.RestoreGraph(actor, *m_point))
            return false;
        for (const auto form : StaleProps(aTarget.Props(actor), m_point->props))
            aTarget.Unload(actor, form);
        // One unload event can remove several objects. Hold is idempotent for an existing prop.
        for (const auto& prop : m_point->props)
            aTarget.Hold(actor, prop);
    }
    for (const auto& input : m_inputs)
    {
        switch (input.kind)
        {
        case GraphOperation::Event: {
            const auto event = aTarget.SendEvent(actor, input.event, input.variables);
            if (event == GraphEvent::Missing)
                return false;
            if (event != GraphEvent::Sent)
                m_bodyEvent = event;
            break;
        }
        case GraphOperation::Update:
            if (!aTarget.StepGraph(actor, input))
                return false;
            break;
        case GraphOperation::Generate:
            if (!aTarget.Generate(actor, input.tick))
                return false;
            break;
        case GraphOperation::Load:
            return false; // Loads are barriers, serviced between frames.
        }
    }
    return true;
}
} // namespace Coop
