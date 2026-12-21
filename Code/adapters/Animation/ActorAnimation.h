#pragma once
#include <Functions/Havok.h>
#include <NoCopyMove.h>
#include <WorkerView.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Animation/ClipStatus.h>
#include <animation/AnimationPort.h>
#include <animation/ClipExchange.h>
#include <animation/GraphExchange.h>
#include <animation/PoseExchange.h>
#include <mounts/CopyExitExchange.h>

struct BShkbAnimationGraph;
struct BSAnimationUpdateData;
struct BSFixedString;
struct hkbBehaviorGraph;
struct hkbEventsFromRangeModifier;

namespace Coop::Native
{
struct EngineGraphCalls
{
    char (*update)(BShkbAnimationGraph*, BSAnimationUpdateData*, void*);
    bool (*event)(BShkbAnimationGraph*, const BSFixedString*);
    uint64_t (*generate)(BShkbAnimationGraph*, char);
    bool (*driving)(const Actor*);
    bool (*paired)(const ActorKey&);
};

class ActorAnimation final : public AnimationPort
{
  public:
    ActorAnimation(ActorCopies& aCopies, EngineGraphCalls aEngine);
    ~ActorAnimation() override;
    NO_COPY_MOVE(ActorAnimation);
    [[nodiscard]] std::optional<NativeGraph> ObserveGraph(WorldId aWorld, ActorLife aBody) const override;
    [[nodiscard]] std::optional<RegisteredActor> Registration(WorldId aWorld, ActorLife aBody, uint32_t aHandle) const;
    void RequestPoint(const ActorKey& aActor) override;
    std::vector<GraphRecording> Collect(WorldId aWorld, std::span<const ActorSource> aSources, uint64_t aNow) override;
    void ResumeNative(WorldId aWorld, ActorLife aBody) override;
    void FollowBodyEvent(const PlaybackActor& aActor, GraphEvent aEvent) override;
    void PresentAt(const PlaybackActor& aActor, uint64_t aTick) override;
    void Submit(const PlaybackActor& aActor, std::weak_ptr<GraphJob> aJob) override;

    char Update(BShkbAnimationGraph* apGraph, BSAnimationUpdateData* apData, void* apScratch) const;
    static void Step(hkbBehaviorGraph* apGraph, hkEventContext* apContext, float aStep,
                     Engine::SignatureOf<58329>* apReal);
    static void Match(hkbPoseMatchingGenerator* apNode, void* apContext, float aStep,
                      Engine::SignatureOf<59583>* apReal);
    void Scene(BSSynchronizedClipGenerator* apClip, const hkbContext& aContext, float aStep,
               Engine::SignatureOf<63050>* apReal) const;
    bool Event(BShkbAnimationGraph* apGraph, const BSFixedString* apEvent) const;
    void Generate(BShkbAnimationGraph* apGraph) const;
    static void Clone(hkbEventsFromRangeModifier* apClone, const hkbEventsFromRangeModifier* apTemplate);

    void Load(Actor* apActor, const void* apManager, uint32_t aSlot, const BSFixedString* apEvent);
    void Forget(const void* apManager);
    std::optional<uint64_t> QueueClips(const ActorKey& aActor, const ClipSet& aClip) override;
    std::optional<uint64_t> PollClips(uint64_t aRequest) override;
    bool BindClips(const ActorKey& aActor, const ClipSet& aClip, ClipHolder aHolder, uint64_t aSet) override;
    void ReleaseClips(uint64_t aSet) override;
    void DetachJobs()
    {
        m_channels.Detach();
    }
    void StopAnimation() override;
    [[nodiscard]] bool ReapAndCheckIdle();
    [[nodiscard]] ClipStatus Clips() const;
    // Copies waiting for their exit clip's end. Riding marks and finishes them on the main thread.
    [[nodiscard]] CopyExits& Exits()
    {
        return m_exits;
    }

  private:
    struct Channel
    {
        explicit Channel(const CopyGraph& aGraph) : binding(aGraph) {}
        CopyGraph binding;
        const void* model{};
        std::unique_ptr<GraphRecorder> recorder;
        std::atomic<uint32_t> project;
        std::atomic<uint64_t> tick;
        std::atomic<bool> active;
        PoseTimeline poses;
        bool reset{}; // Serial thread only. Replace this channel at the next publication.
        std::atomic<std::weak_ptr<GraphJob>> replay;
    };
    struct View
    {
        std::vector<std::shared_ptr<Channel>> byGraph;
        std::vector<std::shared_ptr<Channel>> byActor;
    };
    [[nodiscard]] static std::shared_ptr<Channel> MakeChannel(const CopyGraph& aBinding, const void* apModel,
                                                              bool aRecord);
    [[nodiscard]] std::shared_ptr<Channel> Record(WorldId aWorld, const ActorSource& aSource, uint64_t aNow,
                                                  const RegisteredActor* apCopy);
    [[nodiscard]] std::shared_ptr<Channel> Find(const BShkbAnimationGraph* apGraph) const;
    [[nodiscard]] std::shared_ptr<Channel> Find(WorldId aWorld, ActorLife aBody) const;
    struct Files;

    ActorCopies& m_copies;
    EngineGraphCalls m_engine;
    uint64_t m_generation{};
    WorkerView<View> m_channels;
    std::unique_ptr<Files> m_files;
    ActorClipSets m_clips;
    mutable CopyExits m_exits; // graph jobs write through it from Update
};
} // namespace Coop::Native
