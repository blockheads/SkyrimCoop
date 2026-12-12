#pragma once
#include <adapters/Players/PlayerCopies.h>
#include <animation/AnimationPort.h>
#include <animation/RecordingPort.h>
#include <map>
#include <mutex>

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
};

class PlayerAnimation final : public AnimationPort
{
  public:
    PlayerAnimation(PlayerCopies& aCopies, EngineGraphCalls aEngine);
    ~PlayerAnimation() override;
    [[nodiscard]] std::optional<NativeGraph> ObserveGraph(WorldId aWorld, ActorLife aBody) const override;
    [[nodiscard]] std::optional<GraphPoint> Capture(const ActorKey& aActor) const override;
    std::vector<GraphRecording> Collect(WorldId aWorld, ActorLife aPlayer, uint64_t aNow) override;
    void Submit(const PlaybackActor& aActor, std::weak_ptr<GraphJob> aJob) override;

    char Update(BShkbAnimationGraph* apGraph, BSAnimationUpdateData* apData, void* apScratch) const;
    static void Step(hkbBehaviorGraph* apGraph, float aStep);
    bool Event(BShkbAnimationGraph* apGraph, const BSFixedString* apEvent) const;
    void Generate(BShkbAnimationGraph* apGraph) const;
    static void Clone(hkbEventsFromRangeModifier* apClone, const hkbEventsFromRangeModifier* apTemplate);

    void Load(Actor* apActor, const void* apManager, uint32_t aSlot, const BSFixedString* apEvent);
    void Forget(const void* apManager);
    bool QueueClips(const ActorKey& aActor, const ClipSet& aClip, ClipLock& aLock, ClipCallback& aCallback) override;
    bool BindClips(const ActorKey& aActor, const ClipSet& aClip, uint64_t aSet) override;
    void ReleaseClips(uint64_t aSet) override;
    bool PollClipReaders() override;
    void DrainClipReaders() override;

  private:
    struct Channel
    {
        explicit Channel(CopyGraph aGraph) : binding(aGraph)
        {
        }
        CopyGraph binding;
        const void* model{};
        const void* manager{};
        std::unique_ptr<GraphRecorder> recorder;
        std::atomic<uint32_t> project;
        std::atomic<uint64_t> tick;
        std::atomic<bool> active;
        std::atomic<std::weak_ptr<GraphJob>> replay;
    };
    using View = std::vector<std::shared_ptr<Channel>>;
    [[nodiscard]] std::shared_ptr<Channel> Find(const BShkbAnimationGraph* apGraph) const;
    [[nodiscard]] std::shared_ptr<Channel> Find(WorldId aWorld, ActorLife aBody) const;
    [[nodiscard]] std::vector<ClipSet> Held(const void* apManager) const;
    struct Files;

    PlayerCopies& m_copies;
    EngineGraphCalls m_engine;
    uint64_t m_generation{};
    std::atomic<std::shared_ptr<const View>> m_channels;
    std::unique_ptr<Files> m_files;
    mutable std::mutex m_lock;
    std::map<const void*, std::map<uint8_t, std::string>> m_held;
};
} // namespace Coop::Native
