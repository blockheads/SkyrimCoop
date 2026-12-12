#pragma once
#include <Functions/Havok.h>
#include <cstdint>

struct Actor;
struct BShkbAnimationGraph;
struct BSAnimationUpdateData;
struct BSFixedString;
struct hkbBehaviorGraph;
struct hkbEventsFromRangeModifier;

namespace Hooks
{
struct GraphCallbacks
{
    char (*update)(BShkbAnimationGraph*, BSAnimationUpdateData*, void*);
    void (*step)(hkbBehaviorGraph*, hkEventContext*, float, Engine::SignatureOf<58329>*);
    void (*match)(hkbPoseMatchingGenerator*, void*, float, Engine::SignatureOf<59583>*);
    void (*scene)(BSSynchronizedClipGenerator*, const hkbContext&, float, Engine::SignatureOf<63050>*);
    bool (*event)(BShkbAnimationGraph*, const BSFixedString*);
    void (*generate)(BShkbAnimationGraph*);
    void (*load)(Actor*, const void*, uint32_t, const BSFixedString*);
    void (*forget)(const void*);
    Engine::SignatureOf<59318>* (*restoreWalk)();
    void (*clone)(hkbEventsFromRangeModifier*, const hkbEventsFromRangeModifier*);
};
void SetGraphCallbacks(GraphCallbacks aCallbacks);
#if COOP_TEST_HARNESS
using GraphObserver = void (*)(const BShkbAnimationGraph*, const BSFixedString*, bool);
void SetGraphObserver(GraphObserver aObserver);
#endif
char UpdateGraph(BShkbAnimationGraph* apGraph, BSAnimationUpdateData* apData, void* apScratch);
bool SendGraphEvent(BShkbAnimationGraph* apGraph, const BSFixedString* apEvent);
uint64_t GeneratePose(BShkbAnimationGraph* apGraph, char aQueued);
} // namespace Hooks
