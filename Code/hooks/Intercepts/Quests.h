#pragma once
#include <Functions/Core.h>
#include <Functions/Misc.h>
#include <optional>

namespace Hooks
{
struct QuestCallbacks
{
    void (*changed)(uint32_t, bool aReset);
    void (*moved)(uint32_t);
    void (*objective)(const ObjectiveEvent&);
    bool (*stage)(const TESQuestStageEvent&);
    bool (*refuseWrite)(uint32_t);
    bool (*aliasCandidate)(const TESObjectREFR*);
    std::optional<uint32_t> (*reference)(uint32_t, uint32_t);
    std::optional<BGSLocation*> (*location)(uint32_t, uint32_t);
    void (*queued)(const BGSStoryEvent&);
    uint64_t (*visit)(void*, const BGSStoryEvent*, void*, bool*, bool*, bool*, void*, Engine::SignatureOf<32372>*);
};

void SetQuestCallbacks(QuestCallbacks aCallbacks);
void WatchQuests(bool aOn);
} // namespace Hooks
