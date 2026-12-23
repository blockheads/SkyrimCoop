#pragma once

#include <cstdint>
struct Actor;
struct NiPoint3;
struct BGSScene;
struct ExtraTextDisplayData;
struct TESPackage;
struct TESObjectREFR;
struct ActorPackage;

namespace Hooks
{
using SuppressDecision = bool (*)(const Actor*);
using UpdateCopy = bool (*)(Actor*);
using MoveCopy = bool (*)(Actor*, float);
struct ActorCallbacks
{
    uint16_t (*level)(const Actor*){};
    bool (*scene)(const Actor*, BGSScene*&){};
    bool (*currentPackage)(const Actor*, TESPackage*&){};
    bool (*keepName)(const ExtraTextDisplayData*){};
    SuppressDecision combat{};
    SuppressDecision regenerate{};
    void (*value)(const Actor*, uint32_t){};
    void (*resurrect)(Actor*, bool, void (*)(Actor*, bool)){};
    void (*reanimate)(Actor*, void (*)(Actor*)){};
    UpdateCopy update{};
    UpdateCopy package{};
    bool (*refusePackage)(const Actor*, const ActorPackage*, const TESPackage*){};
    MoveCopy move{};
    bool (*placeRidden)(Actor*, const NiPoint3&){};
    void (*feetPlaced)(Actor*, float aFrom){};
    bool (*refuseModel)(TESObjectREFR*){};
    void (*loaded)(uint32_t){};
    void (*queueDelete)(const void*, uint32_t){};
    void (*finishDelete)(const void*, uint32_t){};
    bool (*passThrough)(uint32_t, uint32_t){};
    void (*factions)(const Actor*){};
};
[[nodiscard]] bool DeleteQueueReady() noexcept;
void SetActorCallbacks(ActorCallbacks aCallbacks);
} // namespace Hooks
