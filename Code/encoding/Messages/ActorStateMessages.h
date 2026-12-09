#pragma once

#include <Wire/Message.h>
#include <Values/BodyFrame.h>
#include <Values/GameId.h>
#include <optional>

namespace Payloads
{
struct ActorValueChanges
{
    bool operator==(const ActorValueChanges&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, Wire::List(Values, kMaxActorValues), Wire::List(TemporaryValues, kMaxActorValues)); }

    // Keyed by actor value index: the engine has 164.
    static constexpr uint64_t kMaxActorValues = 256;
    uint32_t Id{};
    std::map<uint32_t, float> Values;
    std::map<uint32_t, float> TemporaryValues;
};

struct ActorMaxValueChanges
{
    bool operator==(const ActorMaxValueChanges&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, Wire::List(Values, ActorValueChanges::kMaxActorValues)); }

    uint32_t Id{};
    std::map<uint32_t, float> Values;
};

struct DeathStateChange
{
    bool operator==(const DeathStateChange&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, IsDead, DeathActionTick, Reanimated, KillerId); }

    uint32_t Id{};
    bool IsDead{};
    // The owner's death action: a death waits for it, a resurrection corrects it even if it arrives later.
    std::optional<uint64_t> DeathActionTick;
    bool Reanimated{}; // alive by a Reanimate effect (life state 4): copies set the state, keeping their graph
    uint32_t KillerId{}; // a death's killer as its owner's engine recorded it (+0x108), by session id; 0 none
};

// An actor killed on the game that holds it (a kill move's victim, its copy dead there), for its owner's game.
struct ActorKill
{
    bool operator==(const ActorKill&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, KillerId); }

    uint32_t Id{};
    uint32_t KillerId{};
};

struct HealthChange
{
    bool operator==(const HealthChange&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, DeltaHealth, HasAttacker, AttackerId); }

    uint32_t Id{};
    float DeltaHealth{};
    bool HasAttacker{};
    uint32_t AttackerId{};
};
} // namespace Payloads

struct ActorValueChangesRequest final : MessageOf<Payloads::ActorValueChanges, kActorValueChangesRequest> {};
struct NotifyActorValueChanges final : MessageOf<Payloads::ActorValueChanges, kNotifyActorValueChanges> {};
struct ActorMaxValueChangesRequest final : MessageOf<Payloads::ActorMaxValueChanges, kActorMaxValueChangesRequest> {};
struct NotifyActorMaxValueChanges final : MessageOf<Payloads::ActorMaxValueChanges, kNotifyActorMaxValueChanges> {};
struct DeathStateChangeRequest final : MessageOf<Payloads::DeathStateChange, kDeathStateChangeRequest> {};
struct NotifyDeathStateChange final : MessageOf<Payloads::DeathStateChange, kNotifyDeathStateChange> {};
// Its holder's game killed the actor; NotifyActorKill: to its owner's game alone, which kills it.
struct ActorKillRequest final : MessageOf<Payloads::ActorKill, kActorKillRequest> {};
struct NotifyActorKill final : MessageOf<Payloads::ActorKill, kNotifyActorKill> {};
struct HealthChangeBroadcastRequest final : MessageOf<Payloads::HealthChange, kHealthChangeBroadcastRequest> {};
struct NotifyHealthChangeBroadcast final : MessageOf<Payloads::HealthChange, kNotifyHealthChangeBroadcast> {};
