#pragma once
#include <Functions/Interface.h>
#include <Functions/References.h>
#include <cstddef>
#include <string_view>

struct TESObjectCELL;
struct TESTrapHitEvent;
struct TrapData;

struct bhkNiCollisionObject;

namespace Hooks
{
struct ObjectCallbacks
{
    bool (*choice)(uint32_t);
    bool (*activate)(TESObjectREFR*, TESObjectREFR*, uint8_t, TESBoundObject*, int32_t, char,
                     Engine::SignatureOf<19796>*);
    void (*pick)(void*, Engine::SignatureOf<51968>*);
    void (*lock)(TESObjectREFR*);
    void (*open)(TESObjectREFR*, bool);
    void (*snap)(TESObjectREFR*, NiControllerSequence*);
    void (*animation)(TESObjectREFR*, std::string_view);
    bool (*held)(const void*);
    void (*damage)(TESObjectREFR*, float, bool, Engine::SignatureOf<19526>*);
    void (*repair)(TESObjectREFR*);
    bool (*contact)(const TESTrapHitEvent*);
    bool (*hit)(Actor*, const TrapData&);
    void (*loaded)(const TESObjectCELL*);
};

void SetObjectCallbacks(ObjectCallbacks aCallbacks);
void WatchCells(bool aOn);
// The harness simulates a physical press at the same boundary.
Engine::SignatureOf<19796> PressReference;

struct AliasWalk
{
    alignas(void*) std::byte bytes[sizeof(void*) * 3]{};
};

struct ReferenceCallbacks
{
    void (*beginAliases)(ExtraAliasInstanceArray*, AliasWalk&);
    void (*endAliases)(ExtraAliasInstanceArray*, AliasWalk&);
    bool (*removeAlias)(ExtraDataList*, void*);
    void (*changed)(const TESForm*, uint32_t, bool);
    void (*removed)(uint32_t, uint32_t);
    // aFollowingNode: the engine copying a moved body's node to its reference (19826), not a placement.
    void (*moved)(TESObjectREFR*, char, bool aFollowingNode);
    void (*followNode)(const bhkNiCollisionObject*, bool aBegin);
    void (*created)(uint32_t, bool aExplosion);
    // An EXPL base given to 13723 outside an explosion's own child: its handle names nothing either way.
    void (*blast)(const TESForm* apBase, const NiPoint3* apPoint, const TESObjectCELL* apCell,
                  const TESWorldSpace* apWorld);
};

void SetReferenceCallbacks(ReferenceCallbacks aCallbacks);
} // namespace Hooks
