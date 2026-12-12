#pragma once
#include <animation/AnimationPort.h>
#include <animation/RecordingPort.h>
#include <deque>
#include <fake/FakeCopies.h>
#include <functional>
#include <map>
#include <movement/MovementPort.h>

namespace Coop::Tests
{
struct FakePlayback final : MovementPort, AnimationPort, GraphTarget
{
    explicit FakePlayback(FakeCopies& aCopies) : copies(aCopies)
    {
    }
    FakeCopies& copies;
    std::optional<Location> player;
    [[nodiscard]] std::optional<Location> ReadLocation() const override
    {
        return player;
    }
    std::map<SubjectId, ActorKey> local;
    std::map<SubjectId, Location> positions;
    std::map<SubjectId, Location> targets;
    std::vector<TravelStep> moves;
    uint32_t project{73};
    std::optional<GraphPoint> captured;
    std::map<SubjectId, GraphPoint> graphs;
    std::vector<GraphPoint> restores;
    std::vector<GraphOperation> operations;
    std::vector<std::pair<uint16_t, GraphVariables>> events;
    std::vector<float> steps;
    std::function<void()> beforeWrite;
    std::function<void()> onQueue;
    std::function<void()> onDrain;
    bool synchronous{};
    bool refuse{};
    int drains{};
    struct Job
    {
        ClipLock* lock{};
        ClipCallback* callback{};
        std::string event;
        void Complete(uint64_t aSet) const;
    };
    std::deque<Job> jobs;
    std::vector<std::string> queued;
    std::vector<std::string> bound;
    std::vector<uint64_t> released;

    [[nodiscard]] std::optional<Controller> ObserveController(WorldId aWorld, ActorLife aBody) const override;
    void Place(const ActorKey& aKey, const Location& aPlace) override;
    void SetDriveTargets(std::span<const Controller> aTargets) override;
    [[nodiscard]] std::optional<NativeGraph> ObserveGraph(WorldId aWorld, ActorLife aBody) const override;
    [[nodiscard]] std::optional<GraphPoint> Capture(const ActorKey& aActor) const override;
    bool deferGraph{};
    std::weak_ptr<GraphJob> scheduled;
    std::unique_ptr<GraphRecorder> recorder;
    std::vector<GraphRecording> Collect(WorldId, ActorLife, uint64_t) override
    {
        return recorder ? recorder->Drain() : std::vector<GraphRecording>{};
    }
    void Submit(const PlaybackActor& aActor, std::weak_ptr<GraphJob> aJob) override;
    [[nodiscard]] bool RestoreGraph(const ActorKey& aActor, const GraphPoint& aPoint) override;
    [[nodiscard]] bool SendEvent(const ActorKey& aActor, uint16_t aEvent, const GraphVariables& aVariables) override;
    [[nodiscard]] bool StepGraph(const ActorKey& aActor, float aStep, const GraphVariables& aVariables) override;
    [[nodiscard]] bool Generate(const ActorKey& aActor) override;
    [[nodiscard]] bool QueueClips(const ActorKey& aActor, const ClipSet& aClip, ClipLock& aLock,
                                  ClipCallback& aCallback) override;
    [[nodiscard]] bool BindClips(const ActorKey& aActor, const ClipSet& aClip, uint64_t aSet) override;
    void ReleaseClips(uint64_t aSet) override;
    bool PollClipReaders() override
    {
        return true;
    }
    void DrainClipReaders() override;
    [[nodiscard]] Job TakeJob();

  private:
    [[nodiscard]] std::optional<ActorKey> Resolve(SubjectId aId) const;
    [[nodiscard]] bool Live(const ActorKey& aKey);
};
} // namespace Coop::Tests
