#pragma once

#include <Wire/Message.h>
#include <Structs/ActorWhereabouts.h>
#include <Structs/BodyFrame.h>
#include <Structs/GameId.h>
#include <Structs/GraphOps.h>
#include <Structs/Inventory.h>
#include <Structs/Perks.h>
#include <Structs/Recipe.h>
#include <Structs/RecordPart.h>
#include <Structs/ScriptValue.h>
#include <Wire/Archive.h>
#include <Wire/Buffer.h>
#include <algorithm>
#include <array>
#include <optional>

namespace Payloads
{
struct MeleeStagger
{
    uint32_t HitteeId{};
    uint32_t HitterId{};
    float Magnitude{};
    bool operator==(const MeleeStagger&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(HitteeId, HitterId, Magnitude); }
};

// TESTrapHitEvent as a guest's engine raised it for its own player.
struct TrapContact
{
    enum Kind : uint8_t
    {
        kStart = 0,
        kStop = 1,
        kHit = 2
    };
    uint32_t TargetId{};
    GameId Trap{};
    Kind Type{};
    std::array<float, 3> Velocity{}; // Havok units
    std::array<float, 3> Position{};
    uint32_t Material{};
    uint32_t Motion{};
    bool Initial{};
    bool operator==(const TrapContact&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(TargetId, Trap, Type, Velocity, Position, Material, Motion, Initial); }
};

// What a script's ProcessTrapHit makes of a contact (the engine's TrapData, 56212).
struct TrapHit
{
    uint32_t TargetId{};
    GameId Trap{};
    float Damage{};
    float Push{};
    float Stagger{};
    std::array<float, 3> Velocity{};
    std::array<float, 3> Position{};
    uint32_t Material{};
    bool operator==(const TrapHit&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(TargetId, Trap, Damage, Push, Stagger, Velocity, Position, Material); }
};

struct ProjectileLaunch
{
    bool operator==(const ProjectileLaunch&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(ShooterID, OriginX, OriginY, OriginZ, ProjectileBaseID, WeaponID, AmmoID, ZAngle, XAngle, YAngle, ParentCellID,
                 WorldSpaceID, SpellID, CastingSource, Area, Power, Scale, AlwaysHit, NoDamageOutsideCombat, AutoAim,
                 DeferInitialization, ForceConeOfFire, UnkBool1, UnkBool2);
    }

    uint32_t ShooterID{};
    float OriginX{};
    float OriginY{};
    float OriginZ{};
    GameId ProjectileBaseID{};
    GameId WeaponID{};
    GameId AmmoID{};
    float ZAngle{};
    float XAngle{};
    float YAngle{};
    GameId ParentCellID{}; // none outdoors for a cell the engine made (ToSessionCell)
    GameId WorldSpaceID{};
    GameId SpellID{};
    int32_t CastingSource{};
    int32_t Area{};
    float Power{};
    float Scale{};
    bool AlwaysHit{};
    bool NoDamageOutsideCombat{};
    bool AutoAim{};
    bool DeferInitialization{};
    bool ForceConeOfFire{};
    bool UnkBool1{};
    bool UnkBool2{};
};
} // namespace Payloads

struct ProjectileLaunchRequest final : MessageOf<Payloads::ProjectileLaunch, kProjectileLaunchRequest> {};
struct NotifyProjectileLaunch final : MessageOf<Payloads::ProjectileLaunch, kNotifyProjectileLaunch> {};
struct MeleeStaggerRequest final : MessageOf<Payloads::MeleeStagger, kMeleeStaggerRequest> {};
struct NotifyMeleeStagger final : MessageOf<Payloads::MeleeStagger, kNotifyMeleeStagger> {};
// A trap touched a guest's player, in its own game (the host's script decides what it does); the hit the host's script
// made of it, for that player's game (docs/design/traps.md).
struct TrapContactRequest final : MessageOf<Payloads::TrapContact, kTrapContactRequest> {};
struct TrapHitRequest final : MessageOf<Payloads::TrapHit, kTrapHitRequest> {};
struct NotifyTrapHit final : MessageOf<Payloads::TrapHit, kNotifyTrapHit> {};
