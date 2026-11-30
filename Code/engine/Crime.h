#pragma once

#include <Primitives.h>
#include <RuntimeVersion.h>
#include <cstddef>
#include <cstdint>

struct TESFaction;
struct TESObjectREFR;

// Crime layouts, checked against the native entries in shared-party-bounty.md; the player's shift on 1.7.104 (40641, 40655).
namespace CrimeEngine
{
struct Gold
{
    uint32_t Violent, NonViolent, NonViolentInfamy, ViolentInfamy;
};
struct GoldEntry
{
    TESFaction* Faction;
    Gold Value;
    GoldEntry* Next;
};
struct GoldMap
{
    uint32_t Unused, Capacity, FreeCount, FreeOffset;
    GoldEntry* End;
    uintptr_t Unknown;
    GoldEntry* Entries;
};
struct Player
{
    static constexpr size_t cShift = SkyrimRuntime::PlayerShift;
    uint8_t pad0[0x3F0 + cShift];
    GoldMap Bounty;
    uint8_t pad418[0x6D0 - 0x418];
    uint32_t TheftWarnings; // StealAlarm warns below 2 and adds one (crime.md)
    uint8_t pad6D4[0x720 - 0x6D4];
    TESFaction* JailFaction;
    int32_t JailSentence;
    uint8_t pad72C[0xBE4 - 0x72C];
    uint8_t Flags4; // PlayerFlags byte 4; bit 2: Game.SetPlayerReportCrime (55578), StealAlarm's gate
};
struct Faction
{
    uint8_t pad0[0x58];
    uint32_t Flags;
    uint32_t pad5C;
    TESObjectREFR* JailMarker;
    TESObjectREFR* WaitMarker;
    TESObjectREFR* StolenContainer;
    TESObjectREFR* InventoryContainer;
};
struct DataHandler
{
    uint8_t pad0[0x118];
    GameArray<TESFaction*> Factions;
};
struct ContainerMenu
{
    uint8_t pad0[0xB0];
    uint32_t StealValue;
};
// A witness's detection of one target (ActorKnowledge 42699, DetectionState), read by RequestDetectionLevel 37764.
struct DetectionState
{
    uint8_t pad0[0x10];
    int32_t Level;
    bool LineOfSight; // CommonLib hasLOS
    bool Seen;        // counted by the HUD's highest detection (41408)
    uint8_t Unk16;
    uint8_t pad17[0x38 - 0x17];
    float UpdatedAt; // elapsed time (404125) of the last detection pass
};
struct ActorKnowledge
{
    uint8_t pad0[0x10];
    uint32_t Witness, Target; // ref handles
    uint8_t pad18[0x20 - 0x18];
    DetectionState* State; // null until a detection pass answers a request
    uint8_t pad28[0x44 - 0x28];
    float RequestedAt; // -FLT_MAX when no update is queued (42712)
};
// ProcessLists' crime lists, +0xB0 + type * 8 (ExpireOldCrimes 41350 walks < 7). 41354 accepts 7, which reads past them.
inline constexpr uint32_t cCrimeTypes = 7;

// A crime record (Crime__ctor 42502): handles, the bounty 37679 wrote and the faction it was reported to.
struct Crime
{
    uint32_t pad0;
    uint32_t Type;
    uint32_t Victim, Criminal; // ref handles
    uint8_t pad10[0x58 - 0x10];
    uint32_t Bounty;
    uint32_t pad5C;
    TESFaction* Faction;
};
// LockpickingMenu's reported flag, read and set by 51981 (+0x10D on 1.6.1170, +0x121 on 1.7.104, read in IDA).
struct LockpickMenu
{
    uint8_t pad0[0x10D + SkyrimRuntime::LockpickShift]{};
    bool Reported{};
};
static_assert(offsetof(LockpickMenu, Reported) == 0x10D + SkyrimRuntime::LockpickShift);
static_assert(sizeof(GoldEntry) == 0x20);
static_assert(offsetof(GoldEntry, Next) == 0x18);
static_assert(sizeof(GoldMap) == 0x28);
static_assert(offsetof(GoldMap, Capacity) == 0x4);
static_assert(offsetof(GoldMap, Entries) == 0x20);
// 1.6.1170 offsets plus the player shift, measured on both runtimes in 40641, 40655 and 37422.
static_assert(offsetof(Player, Bounty) == 0x3F0 + SkyrimRuntime::PlayerShift);
static_assert(offsetof(Player, TheftWarnings) == 0x6D0 + SkyrimRuntime::PlayerShift);
static_assert(offsetof(Player, JailFaction) == 0x720 + SkyrimRuntime::PlayerShift);
static_assert(offsetof(Player, JailSentence) == 0x728 + SkyrimRuntime::PlayerShift);
static_assert(offsetof(Player, Flags4) == 0xBE4 + SkyrimRuntime::PlayerShift);
static_assert(offsetof(Faction, Flags) == 0x58);
static_assert(offsetof(Faction, JailMarker) == 0x60);
static_assert(offsetof(Faction, StolenContainer) == 0x70);
static_assert(offsetof(DataHandler, Factions) == 0x118);
static_assert(offsetof(ContainerMenu, StealValue) == 0xB0);
static_assert(offsetof(Crime, Criminal) == 0x0C);
static_assert(offsetof(Crime, Bounty) == 0x58);
static_assert(offsetof(Crime, Faction) == 0x60);
static_assert(offsetof(DetectionState, Level) == 0x10);
static_assert(offsetof(DetectionState, LineOfSight) == 0x14);
static_assert(offsetof(DetectionState, Seen) == 0x15);
static_assert(offsetof(DetectionState, Unk16) == 0x16);
static_assert(offsetof(DetectionState, UpdatedAt) == 0x38);
static_assert(offsetof(ActorKnowledge, Target) == 0x14);
static_assert(offsetof(ActorKnowledge, State) == 0x20);
static_assert(offsetof(ActorKnowledge, RequestedAt) == 0x44);
} // namespace CrimeEngine
