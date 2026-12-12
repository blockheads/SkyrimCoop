#pragma once
#include <Functions/Core.h>
#include <Functions/Misc.h>

namespace Hooks
{
struct QuestCallbacks
{
    void (*changed)(uint32_t);
    void (*moved)(uint32_t);
    void (*objective)(const ObjectiveEvent&);
    bool (*stage)(const TESQuestStageEvent&);
    bool (*refuseWrite)(uint32_t);
    void (*queued)(const BGSStoryEvent&);
    uint64_t (*visit)(void*, const BGSStoryEvent*, void*, bool*, bool*, bool*, void*, Engine::SignatureOf<32372>*);
};

void SetQuestCallbacks(QuestCallbacks aCallbacks);
void WatchQuests(bool aOn);

#if COOP_TEST_HARNESS
struct QuestTrace
{
    void (*fragment)(uint32_t);
    void (*stage)(uint32_t, bool);
    void (*visit)(const BGSStoryEvent&, bool);
};
void SetQuestTrace(const QuestTrace* apTrace);
#endif
} // namespace Hooks
