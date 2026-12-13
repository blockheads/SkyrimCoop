#pragma once

#include <EngineFunction.h>
#include <RuntimeVersion.h>

struct Actor;
struct BSAnimationGraphManager;
struct BSFixedString;
struct TaskQueueInterface;
template <class T> struct EventDispatcher;
struct ActorKillStats;

// 37896 passes this pair to ActorKill::GetEventSource, independently of TESDeathEvent.
struct ActorKillCredit
{
    Actor* killer;
    Actor* victim;
};
static_assert(offsetof(ActorKillCredit, victim) == 8);

// Steam 1.7.104. Only the fields read while the engine owns the object are exposed.
// docs/re/systems/rewrite-pairs.md
struct BGSSynchronizedAnimationInstance
{
    uint8_t pad0[0x70];
    uint32_t participants;
};
static_assert(offsetof(BGSSynchronizedAnimationInstance, participants) == 0x70);

struct SynchronizedClips
{
    struct Entry
    {
        const void* generator;
        const void* character;
    };
    void* heap{};
    Entry* data{};
    uint32_t capacity{};
    uint32_t pad14{};
    uint32_t size{};
};
static_assert(offsetof(SynchronizedClips, data) == 0x8);
static_assert(offsetof(SynchronizedClips, capacity) == 0x10);
static_assert(offsetof(SynchronizedClips, size) == 0x18);

struct SynchronizedClipQuery
{
    const BSFixedString* event{};
    SynchronizedClips* clips{};
    bool visited{};
};

static_assert(offsetof(SynchronizedClipQuery, visited) == 0x10);

// The queue copies 0x80 bytes. Task 10 carries a victim handle, no killer or unique id.
struct BSPackedTask
{
    static constexpr uint32_t kKill = 10;
    uint32_t type;
    uint32_t pad4;
    uint32_t handle;
    uint8_t padC[0x74];
};
static_assert(sizeof(BSPackedTask) == 0x80);
static_assert(offsetof(BSPackedTask, handle) == 8);

struct BSPackedTaskQueue
{
    uint8_t pad0[0x18];
    const void* head;
    const void* tail;
};
static_assert(offsetof(BSPackedTaskQueue, head) == 0x18);
static_assert(offsetof(BSPackedTaskQueue, tail) == 0x20);

enum class QueueKillCaller
{
    Other,
    KillActor,
    EndKillMove
};

enum class KillCaller
{
    Other,
    Task,
    Player
};

namespace SkyrimRuntime
{
inline constexpr uint8_t PopCall[]{0x41, 0xff, 0x50, 0x30};  // call [r8+30h]
inline constexpr uint8_t TryPopCall[]{0xff, 0x50, 0x30};  // call [rax+30h]
inline constexpr uint8_t TaskKillCall[]{0xff, 0x90, 0x70, 0x08, 0x00, 0x00}; // call [rax+870h]
inline constexpr bool PairSites = Version == std::array{1, 7, 104, 0};
inline constexpr ptrdiff_t KillActorReturn = 0x105;   // 42838 -> 37316
inline constexpr ptrdiff_t EndKillMoveReturn = 0x5A; // 38614 -> 37316
inline constexpr ptrdiff_t TryPopReturn = 0x2B;      // 36799 -> 36770
inline constexpr ptrdiff_t PopReturn = 0x2D;         // 36775 -> 36770
inline constexpr ptrdiff_t MemberReturn = 0x88;      // 32808 -> 32784
inline constexpr ptrdiff_t RemoveReturn = 0x6C;      // 32809 -> 32784
inline constexpr ptrdiff_t SweepReturn = 0x5EE;      // 32792 -> 78260
inline constexpr ptrdiff_t PushKillReturn = 0xEC;    // 36911 -> 36993
inline constexpr ptrdiff_t TaskKillReturn = 0x6BA;   // 36991 -> KillImpl
inline constexpr ptrdiff_t PlayerKillReturn = 0xF1;  // 40733 -> 37896
inline constexpr uint32_t InKillMove = 0x4000;       // Actor flags2, 38613/38614
} // namespace SkyrimRuntime

ENGINE_SIGNATURE(32782, bool(BGSSynchronizedAnimationInstance*, const uint32_t*, const BSFixedString*)); // AddParticipant
ENGINE_SIGNATURE(32784, bool(BGSSynchronizedAnimationInstance*, const uint32_t*)); // HasParticipant
ENGINE_SIGNATURE(32792, bool(BGSSynchronizedAnimationInstance*)); // LayoutParticipants
ENGINE_SIGNATURE(32796, void(BGSSynchronizedAnimationInstance*)); // Activate
ENGINE_SIGNATURE(32797, void(BGSSynchronizedAnimationInstance*)); // Deactivate
ENGINE_SIGNATURE(32818, int(BSAnimationGraphManager*, SynchronizedClipQuery**)); // FindSynchronizedClips
ENGINE_SIGNATURE(36770, bool(BSPackedTaskQueue*, BSPackedTask*)); // Unlink under queue lock
ENGINE_SIGNATURE(36772, bool(BSPackedTaskQueue*, const BSPackedTask*)); // Link under queue lock
ENGINE_SIGNATURE(36991, void(const BSPackedTask*)); // BSTaskPool_HandleTask
ENGINE_SIGNATURE(36993, void(TaskQueueInterface*, const BSPackedTask*)); // Push or dispatch inline
ENGINE_SIGNATURE(37011, uint32_t(ActorKillStats*, const ActorKillCredit*, const EventDispatcher<ActorKillCredit>*));
ENGINE_SIGNATURE(38338, EventDispatcher<ActorKillCredit>*()); // ActorKill::GetEventSource
ENGINE_SIGNATURE(37316, void(Actor*, Actor*, float, bool, bool)); // QueueKill
ENGINE_SIGNATURE(37319, void(Actor*, bool)); // Actor::SetKillQueued
ENGINE_SIGNATURE(40733, void(Actor*, Actor*, float, bool, bool)); // PlayerCharacter::KillImpl
ENGINE_SIGNATURE(42828, bool(void*, Actor*, const BSFixedString*)); // HitFrameHandler
ENGINE_SIGNATURE(68175, void(SynchronizedClips*)); // BSScrapArrayAllocator release
