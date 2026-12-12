#pragma once
#include <Values/ActorMotion.h>
#include <Values/GraphPlayback.h>
#include <Wire/Message.h>

namespace Payloads
{
using Coop::ActorSample;
// The host alone needs the player's light. Other games still receive a plain ActorSample.
struct MovementSample : ActorSample
{
    MovementSample() = default;
    MovementSample(const ActorSample& aSample, std::optional<int32_t> aLight = {}) : ActorSample(aSample), light(aLight)
    {
    }
    std::optional<int32_t> light;
    template <class T> void Fields(T& a) noexcept
    {
        ActorSample::Fields(a);
        a(light);
    }
    bool operator==(const MovementSample&) const = default;
};
using Coop::GraphPoint;
using Coop::GraphRun;
using Coop::GraphStreamId;
using Coop::Handoff;
using Coop::MotionEdit;
using Coop::MotionState;
using Coop::StreamPosition;
// clang-format off
} // namespace Payloads
struct RequestActorSample final : MessageOf<Payloads::MovementSample, kRequestActorSample> {};
struct RequestMotionEdit final : MessageOf<Payloads::MotionEdit, kRequestMotionEdit> {};
struct RequestHandoff final : MessageOf<Payloads::Handoff, kRequestHandoff> {};
struct RequestGraphPoint final : MessageOf<Payloads::GraphPoint, kRequestGraphPoint> {};
struct RequestGraphRun final : MessageOf<Payloads::GraphRun, kRequestGraphRun> {};
struct RequestGraphEnd final : MessageOf<Payloads::GraphStreamId, kRequestGraphEnd> {};
struct RequestGraphRefresh final : MessageOf<Payloads::GraphStreamId, kRequestGraphRefresh> {};
struct NotifyActorSample final : MessageOf<Payloads::ActorSample, kNotifyActorSample> {};
struct NotifyMotionState final : MessageOf<Payloads::MotionState, kNotifyMotionState> {};
struct NotifyGraphPoint final : MessageOf<Payloads::GraphPoint, kNotifyGraphPoint> {};
struct NotifyGraphRun final : MessageOf<Payloads::GraphRun, kNotifyGraphRun> {};
struct NotifyGraphEnd final : MessageOf<Payloads::GraphStreamId, kNotifyGraphEnd> {};
struct NotifyGraphGap final : MessageOf<Payloads::GraphStreamId, kNotifyGraphGap> {};
struct NotifyGraphRefresh final : MessageOf<Payloads::StreamPosition, kNotifyGraphRefresh> {};
// clang-format on
