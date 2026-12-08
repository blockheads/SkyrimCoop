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
struct ActorPerks
{
    uint32_t SessionId{};
    Perks Content;
    bool operator==(const ActorPerks&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(SessionId, Content); }
};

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

struct RequestActorValueChanges final : MessageOf<Payloads::ActorValueChanges, kRequestActorValueChanges> {};
struct NotifyActorValueChanges final : MessageOf<Payloads::ActorValueChanges, kNotifyActorValueChanges> {};
struct RequestActorMaxValueChanges final : MessageOf<Payloads::ActorMaxValueChanges, kRequestActorMaxValueChanges> {};
struct NotifyActorMaxValueChanges final : MessageOf<Payloads::ActorMaxValueChanges, kNotifyActorMaxValueChanges> {};
struct RequestDeathStateChange final : MessageOf<Payloads::DeathStateChange, kRequestDeathStateChange> {};
struct NotifyDeathStateChange final : MessageOf<Payloads::DeathStateChange, kNotifyDeathStateChange> {};
struct RequestHealthChangeBroadcast final : MessageOf<Payloads::HealthChange, kRequestHealthChangeBroadcast> {};
struct NotifyHealthChangeBroadcast final : MessageOf<Payloads::HealthChange, kNotifyHealthChangeBroadcast> {};
struct ActorPerksRequest final : MessageOf<Payloads::ActorPerks, kActorPerksRequest> {};
struct NotifyActorPerks final : MessageOf<Payloads::ActorPerks, kNotifyActorPerks> {};
