#include <Havok/BShkbAnimationGraph.h>
#include <Havok/hkEventContext.h>
#include <ScopedSet.h>
#include <adapters/Animation/GraphPicks.h>
#include <adapters/Animation/PlayerAnimation.h>

namespace Coop::Native
{
thread_local GraphPicks g_picks{};

int32_t GraphPicks::Read(uint16_t aNode, int32_t aDefault) const
{
    for (const auto& pick : *replay)
        if (pick.node == aNode)
            return pick.value;
    return aDefault;
}

namespace
{
void TakeMatch(hkbPoseMatchingGenerator& aNode, int32_t aMatch)
{
    if (aMatch < 0 || aMatch >= aNode.childCount)
        return;
    // The initial candidate snaps. Subsequent candidates blend from the existing weights.
    if (aNode.currentMatch == -1)
        for (int32_t i = 0; i < aNode.childCount; ++i)
            aNode.children[i]->weight = i == aMatch ? 1.f : 0.f;
    aNode.currentMatch = aMatch;
}

enum SceneFlag : int32_t
{
    AtMarks = 1,
    InScene = 2,
    AtMark = 4
};

int32_t SceneAnswers(const BSSynchronizedClipGenerator& aClip)
{
    return (aClip.allAtMarks ? AtMarks : 0) | (aClip.allInScene ? InScene : 0) | (aClip.atMark ? AtMark : 0);
}

// 63050 asks its scene synchronously. This view has the default scene's non-owning reference count.
struct RecordedScene final : BSSynchronizedClipGenerator::Scene
{
    explicit RecordedScene(int32_t aAnswers) : answers(aAnswers)
    {
    }
    uint64_t sizeAndReferences{0x1FFFF};
    int32_t answers;
    bool AllInScene() override
    {
        return (answers & InScene) != 0;
    }
    bool AllAtMarks() override
    {
        return (answers & AtMarks) != 0;
    }
};
} // namespace

void PlayerAnimation::Match(hkbPoseMatchingGenerator* apNode, void* apContext, float aStep,
                            Engine::SignatureOf<59583>* apReal)
{
    const auto* context = static_cast<const hkEventContext*>(apContext);
    if (!context || !context->character || context->character != g_picks.character)
        return apReal(apNode, apContext, aStep);
    if (g_picks.replay)
    {
        TakeMatch(*apNode, g_picks.Read(apNode->id, -1));
        const ScopedSet playing(apNode->mode, hkbPoseMatchingGenerator::kPlaying);
        return apReal(apNode, apContext, aStep);
    }
    apReal(apNode, apContext, aStep);
    if (g_picks.record && apNode->mode == hkbPoseMatchingGenerator::kMatching && apNode->currentMatch >= 0)
        g_picks.record->push_back({apNode->id, apNode->currentMatch});
}

void PlayerAnimation::Scene(BSSynchronizedClipGenerator* apClip, const hkbContext& aContext, float aStep,
                            Engine::SignatureOf<63050>* apReal) const
{
    const bool selected = aContext.character && aContext.character == g_picks.character;
    if (selected && g_picks.replay)
    {
        const auto answers = g_picks.Read(apClip->id, SceneAnswers(*apClip));
        RecordedScene scene(answers);
        const ScopedSet<BSSynchronizedClipGenerator::Scene*> replace(apClip->scene, &scene);
        apReal(apClip, aContext, aStep);
        apClip->atMark = (answers & AtMark) != 0;
        return;
    }
    apReal(apClip, aContext, aStep);
    if (selected && g_picks.record)
        g_picks.record->push_back({apClip->id, SceneAnswers(*apClip)});
    else if (aContext.character)
    {
        // A local pair cannot ask the AI to walk a remote participant into place.
        const auto* graph = reinterpret_cast<const BShkbAnimationGraph*>(
            reinterpret_cast<const uint8_t*>(aContext.character) - offsetof(BShkbAnimationGraph, character));
        if (const auto channel = Find(graph); channel && !channel->recorder)
            apClip->atMark = true;
    }
}
} // namespace Coop::Native
