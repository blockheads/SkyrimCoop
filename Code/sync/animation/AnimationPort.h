#pragma once
#include <animation/GraphExchange.h>
#include <memory>
#include <span>

namespace Coop
{
struct AnimationPort
{
    virtual ~AnimationPort() = default;
    [[nodiscard]] virtual std::optional<NativeGraph> ObserveGraph(WorldId aWorld, ActorLife aBody) const = 0;
    virtual void RequestPoint(const ActorKey& aActor) = 0;
    virtual void NoteWaitingIdle(ActorLife aBody, uint64_t aWaiting, uint64_t aAnswer, IdleRefresh aStep) = 0;
    virtual std::vector<GraphRecording> Collect(WorldId aWorld, std::span<const ActorSource> aSources,
                                                uint64_t aNow) = 0;
    // Drop replay for this recording. Preserve the copy's model, graph and movement.
    virtual void ResumeNative(WorldId aWorld, ActorLife aBody) = 0;
    // Writer time advances even on frames without a graph job.
    virtual void PresentAt(const PlaybackActor& aActor, uint64_t aTick) = 0;
    virtual void FollowBodyEvent(const PlaybackActor& aActor, GraphEvent aEvent) = 0;
    virtual void Submit(const PlaybackActor& aActor, std::weak_ptr<GraphJob> aJob) = 0;

    // The adapter owns the file reader, its lock and its callback. Empty means refused. Zero means no files to read.
    [[nodiscard]] virtual std::optional<uint64_t> QueueClips(const ActorKey& aActor, const ClipSet& aClip) = 0;
    // Empty while the loader is using the callback or lock. Zero means failed.
    [[nodiscard]] virtual std::optional<uint64_t> PollClips(uint64_t aRequest) = 0;
    [[nodiscard]] virtual bool BindClips(const ActorKey& aActor, const ClipSet& aClip, ClipHolder aHolder,
                                         uint64_t aSet) = 0;
    virtual void ReleaseClips(uint64_t aSet) = 0;
    virtual void StopAnimation() = 0;
};
} // namespace Coop
