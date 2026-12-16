#pragma once

#include <Functions/Actor.h>
#include <Functions/Havok.h>
#include <Functions/Pairs.h>
#include <Functions/References.h>

namespace Hooks
{
struct PairCallbacks
{
    uint8_t (*action)(ActorMediator*, TESActionData*, Engine::SignatureOf<38949>*);
    int (*start)(void*, TESActionData*, Engine::SignatureOf<32803>*);
    void (*hit)(Actor*);
    void (*participant)(BGSSynchronizedAnimationInstance*, uint32_t, const BSFixedString*);
    bool (*member)(BGSSynchronizedAnimationInstance*, uint32_t, bool);
    bool (*layout)(BGSSynchronizedAnimationInstance*, Engine::SignatureOf<32792>*);
    bool (*sweep)(bhkCharacterController*, const void*, bool);
    void (*activate)(BGSSynchronizedAnimationInstance*);
    void (*deactivate)(BGSSynchronizedAnimationInstance*, Engine::SignatureOf<32797>*);
    bool (*contact)(const BSRagdollContactListener*, const hkpContactPointEvent*, bool, bool);
    bool (*protect)(TESObjectREFR*);
    void (*queue)(Actor*, Actor*, float, bool, bool, QueueKillCaller, Engine::SignatureOf<37316>*);
    void (*push)(TaskQueueInterface*, const BSPackedTask*, Engine::SignatureOf<36993>*);
    void (*link)(const BSPackedTask*, const void*);
    void (*unlink)(const void*, const BSPackedTask*, bool);
    void (*dispatch)(const BSPackedTask*, Engine::SignatureOf<36991>*);
    void (*kill)(Actor*, Actor*, float, bool, bool, KillCaller, Engine::SignatureOf<37896>*);
};

// Bind once at plugin startup. The port outlives the hooks, including jobs on the task pool.
void SetPairCallbacks(PairCallbacks aCallbacks);

// Check after the delayed detours have been enabled.
[[nodiscard]] bool PairHooksReady() noexcept;
} // namespace Hooks
