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
    bool (*replaying)();
    void (*queued)(const BGSStoryEvent&);
    uint64_t (*visit)(void*, const BGSStoryEvent*, void*, bool*, bool*, bool*, void*, Engine::SignatureOf<32372>*);
};

void SetQuestCallbacks(QuestCallbacks aCallbacks);
void WatchQuests(bool aOn);
} // namespace Hooks
