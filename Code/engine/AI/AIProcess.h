#pragma once

#include <array>

#include <Actor.h>
#include <Primitives.h>

struct TESForm;
struct MiddleProcess;
struct HighProcessData;
struct TESAmmo;
struct TESObjectREFR;

// The package an actor runs (CommonLibSSE-NG ActorPackage), set by ActorPackage::InitFromPackage (38959).
struct ActorPackage
{
    uint32_t lockOwner; // BSSpinLock
    uint32_t lockCount;
    struct TESPackage* package; // 08
    void* data;                 // 10 ActorPackageData, made for the package
    uint32_t target;            // 18 ObjectRefHandle
    int32_t currentProcedureIndex;
    float packageStartTime;
    uint32_t modifiedPackageFlag;
    uint16_t modifiedInterruptFlag;
    int8_t actorPackageFlags;
    int8_t preferredSpeed;
    uint32_t pad2C;
};
static_assert(sizeof(ActorPackage) == 0x30);

// AIProcess::CachedValues (CommonLibSSE-NG): flags 1<<21/22/23 say health/magicka/stamina are damaged; their
// regeneration (38451-38453) runs only while set. The modifier sink 38488 sets and clears them, a load (38480) recomputes.
struct CachedValues
{
    static constexpr uint32_t kHealthDamaged = 1u << 21;
    static constexpr uint32_t kMagickaDamaged = 1u << 22;
    static constexpr uint32_t kStaminaDamaged = 1u << 23;

    uint8_t pad0[0x2C];
    uint32_t flags; // 2C
};
static_assert(offsetof(CachedValues, flags) == 0x2C);

struct AIProcess
{
    bool SetCurrentAmmo(TESAmmo* apAmmo) noexcept;

    void KnockExplosion(Actor* apActor, const NiPoint3* aSourceLocation, float afMagnitude);
    // GetHeadtrackTarget (39484): what the actor looks at now (its highest set headtrack slot), or none.
    [[nodiscard]] TESObjectREFR* GetHeadTrackTarget() const noexcept;
    // IsTalkingToPC (39347): in a conversation with this game's player.
    [[nodiscard]] bool IsTalkingToPlayer() const noexcept;
    // MiddleProcess::alphaMult (+0x2C8, 39960/39961); 1.0f without middleProcess.
    [[nodiscard]] float GetAlpha() const noexcept;
    void SetAlpha(float aAlpha) noexcept;

    void* unk0;
    MiddleProcess* middleProcess; // 08 (CommonLib middleHigh)
    HighProcessData* highProcess; // 10 (CommonLib high)
    ActorPackage currentPackage;  // 18
    uint8_t pad48[0x50 - 0x48];
    CachedValues* cachedValues; // 50
    uint8_t pad58[0xF0 - 0x58];
    TESForm* equippedObject[2]; // F0
    uint8_t pad100[0x110 - 0x100];
    uint32_t followTarget; // 110 RefHandle
    uint32_t target;       // 114 RefHandle
    uint8_t pad118[0x137 - 0x118];

    int8_t processLevel; // 0 high .. 3 low (CommonLib)
};

// BSSoundHandle (CommonLibSSE-NG): the audio system's id for a playing sound.
struct BSSoundHandle
{
    uint32_t soundID; // -1 none
    bool assumeSuccess;
    uint32_t state;
};

struct HighProcessData
{
    // CommonLibSSE-NG HEAD_TRACK_TYPE: the reasons an actor looks at something, the highest set one wins.
    enum HeadTrackType : uint32_t
    {
        kDefault,
        kAction,
        kScript,
        kCombat,
        kDialogue,
        kProcedure,
        kHeadTrackTypes
    };

    // SetHeadtrackTarget (39783): a slot's target, none clears it.
    void SetHeadTrackTarget(HeadTrackType aType, TESObjectREFR* apTarget) noexcept;
    // Every slot's target as a form id, 0 for none.
    [[nodiscard]] std::array<uint32_t, kHeadTrackTypes> GetHeadTrackTargets() const noexcept;
    // Sets the slots that differ from acTargets (form ids, 0 none).
    void SetHeadTrackTargets(const std::array<uint32_t, kHeadTrackTypes>& acTargets) noexcept;

    uint8_t pad0[0x1C];
    // Seconds before each pool regenerates again (ActorProcess::GetActorValueRegenDelay 39534).
    float healthRegenDelay;  // 1C
    float staminaRegenDelay; // 20
    float magickaRegenDelay; // 24
    uint8_t pad28[0x140 - 0x28];
    uint32_t headTrackTarget[kHeadTrackTypes]; // 140 RefHandle
    bool headTracked[kHeadTrackTypes];         // 158
    uint8_t pad15E[0x218 - 0x15E];
    char* strVoiceSubtitle;
    GameArray<std::tuple<uint32_t, void*>> KnowledgeArray; // BSTuple, std::tuple is prolly wrong
    uint8_t pad238[0x2FC - 0x238];
    BSSoundHandle soundHandles[2]; // [0] the voice line (CommonLib)
    uint8_t pad314[0x430 - 0x314];
    void* actionClipsLoaded; // 430, the callback of the action's load under way (39625)
    uint8_t pad438[0x440 - 0x438];
    void* pendingCrime; // 440, the crime this witness judges on its next update (39557, 39631)
    uint8_t pad448[0x458 - 0x448];
    bool talkingToPC; // 458, in a conversation with this game's player (AIProcess::IsTalkingToPC 39347)
};

static_assert(sizeof(BSSoundHandle) == 0xC);
static_assert(offsetof(HighProcessData, staminaRegenDelay) == 0x20);
static_assert(offsetof(HighProcessData, headTrackTarget) == 0x140);
static_assert(offsetof(HighProcessData, headTracked) == 0x158);
static_assert(offsetof(HighProcessData, soundHandles) == 0x2FC);
static_assert(offsetof(HighProcessData, actionClipsLoaded) == 0x430);
static_assert(offsetof(HighProcessData, pendingCrime) == 0x440);
static_assert(offsetof(HighProcessData, talkingToPC) == 0x458);
static_assert(offsetof(AIProcess, highProcess) == 0x10);
static_assert(offsetof(AIProcess, cachedValues) == 0x50);
static_assert(offsetof(AIProcess, currentPackage) == 0x18);
static_assert(offsetof(AIProcess, equippedObject) == 0xF0);
static_assert(offsetof(AIProcess, followTarget) == 0x110);

static_assert(offsetof(AIProcess, processLevel) == 0x137);
