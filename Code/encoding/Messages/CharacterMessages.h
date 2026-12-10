#pragma once

#include <Wire/Message.h>
#include <Messages/MagicMessages.h>
#include <Values/ActionEvent.h>
#include <Values/ActorData.h>
#include <Values/ActorValues.h>
#include <Values/ActorWhereabouts.h>
#include <Values/BodyFrame.h>
#include <Values/GameId.h>
#include <Values/RecordPart.h>
#include <Values/Rotator2_NetQuantize.h>
#include <Values/Tints.h>
#include <Values/Vector3_NetQuantize.h>

struct HoldMember
{
    bool operator==(const HoldMember&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(ActorId, Take); }
    uint32_t ActorId{};
    bool Take{};
};

namespace Payloads
{
// An actor's display name, when the host's game changed it (a quest alias's name set or cleared).
struct ActorName
{
    bool operator==(const ActorName&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(ActorId, Name); }

    uint32_t ActorId{};
    std::string Name;
};

// An action's hold on the actors it involves (HostHolds; one-simulator.md, "Action holds"): the host grants all or
// none. A taken member is the holder's game's until given back; a locked one keeps its owner, busy meanwhile.
struct Hold
{
    bool operator==(const Hold&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(HoldId, Kind, Reason, ForId, Tick, Wire::List(Members, kMaxMembers)); }

    enum Kind : uint8_t
    {
        kRide,     // a rider's get-on: its horse taken
        kKillMove, // a kill move: its attacker locked, its victim taken (an NPC) or locked (a player)
    };
    enum Refusal : uint8_t
    {
        kNone,
        kHeld,       // a member is in another hold (crossed kill moves, two riders): a kill move drops its blow
        kCannotTake, // its kind's rule (a victim dead or frozen) or a summon: a kill move swings plainly (42350)
        kNotOwner,   // sender does not own the acting actor, or named no members: sent to the sender only
    };

    uint32_t HoldId{}; // the host's, granted
    uint8_t Kind{};
    uint8_t Reason{}; // a refusal's
    uint32_t ForId{}; // the acting actor (a rider, a kill move's attacker), its owner's game the holder
    uint64_t Tick{};  // the action's
    std::vector<HoldMember> Members;
    static constexpr uint64_t kMaxMembers = 16;
};

// A hold over, every member back at once (a native travel's implicit dismount too): every game knows them by its
// grant. One that died meanwhile died on its holder's game, as any actor a game owns: its death went out as an owner's.
struct HoldEnd
{
    bool operator==(const HoldEnd&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(HoldId); }
    uint32_t HoldId{};
};

// One player at a time with an actor (HostBusy, BusyService): "may I?" is a request; "yes" is set on both actors
// and heard by every game; "no" goes to the asker only.
struct Busy
{
    bool operator==(const Busy&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Kind, Starter, Partner, Tick, Set); }

    enum Kind : uint8_t
    {
        kKillMove,
    };
    enum Refusal : uint8_t
    {
        kNone,
        kBusy,       // either actor is already busy in this kind, or in a hold
        kCannotPair, // the kind's own rule refused it (victim dead or cannot pair)
        kNotOwner,   // the asker does not own Starter
    };

    uint8_t Kind{};
    uint32_t Starter{};
    uint32_t Partner{};
    uint64_t Tick{};
    bool Set{};
};

struct BusyAsk
{
    bool operator==(const BusyAsk&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Kind, Starter, Partner, Tick, Detail); }

    uint8_t Kind{};
    uint32_t Starter{};
    uint32_t Partner{};
    uint64_t Tick{};
    uint32_t Detail{};
};

struct BusyRefused
{
    bool operator==(const BusyRefused&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Kind, Starter, Partner, Tick, Detail, Why); }

    uint8_t Kind{};
    uint32_t Starter{};
    uint32_t Partner{};
    uint64_t Tick{};
    uint32_t Detail{};
    uint8_t Why{};
};

struct BusyEnd
{
    bool operator==(const BusyEnd&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Kind, Starter); }

    uint8_t Kind{};
    uint32_t Starter{};
};

// One part of an actor's record, from its owner (docs/design/one-simulator.md, piece 1).
struct Record
{
    bool operator==(const Record&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, Part); }

    uint32_t Id{}; // the actor's session id
    RecordPart Part{};
};

// A game whose copy looks wrong asks the actor's owner for a part again (R3).
struct RecordAsk
{
    bool operator==(const RecordAsk&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, Wire::Bits<8>(Kind)); }

    uint32_t Id{};
    RecordKind Kind{};
};

struct AnnounceCharacter
{
    // The id the host gave it: the player's from the join answer, the host's actors' from HostCharacters.
    uint64_t Tick{}; // NotifyCharacterSpawn::Tick
    uint32_t SessionId{};
    GameId ReferenceId;
    GameId FormId;
    GameId CellId;
    GameId WorldSpaceId;
    Vector3_NetQuantize Position{};
    Rotator2_NetQuantize Rotation{};
    uint32_t ChangeFlags{};
    std::string AppearanceBuffer;
    // What its game shows for it (GetDisplayFullName): the copy's name, a player's too.
    ActionEvent LatestAction{};
    // The behaviour graphs' state, as a savegame keeps it: what a copy's fresh graph loads.
    std::string GraphState;
    // Its record's parts as its owner last declared them (CopyRecords): the copy holds them from the start.
    RecordParts Record{};
    // The effects showing on it, for the copy to play from the start (EffectVisualsService).
    std::vector<GameId> EffectIds;
    // The effects it holds, (spell, effect): the copy answers scripts and conditions with them (OwnerEffects).
    std::vector<struct Payloads::ActiveEffects::Held> HeldEffects;
    Tints FaceTints{};
    float Weight{50.f}; // the base's (TESNPC weight): the engine saves it with the actor, not in AppearanceBuffer
    ActorData CurrentActorData{};

    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        constexpr auto cMax = Payloads::ActiveEffects::kMaxEffects;
        aArchive(Tick, SessionId, ReferenceId, FormId, CellId, WorldSpaceId, Position, Rotation, Wire::Bits<32>(ChangeFlags),
                 AppearanceBuffer, LatestAction, FaceTints, Weight, CurrentActorData, GraphState, Record,
                 Wire::ClampedList(EffectIds, cMax), Wire::ClampedList(HeldEffects, cMax));
    }
    bool operator==(const AnnounceCharacter&) const noexcept = default;
};

struct CharacterSpawn
{
    uint64_t Tick{}; // the session's time its place was read: movement stamped before it is older
    uint32_t SessionId{};
    GameId FormId;
    GameId BaseId;
    GameId CellId;
    Vector3_NetQuantize Position{};
    Rotator2_NetQuantize Rotation{};
    uint32_t ChangeFlags{};
    std::string AppearanceBuffer;
    ActionEvent LatestAction{};
    // The owner's behaviour graphs' state: the copy's fresh graph loads it instead of replaying LatestAction.
    std::string GraphState;
    // Its record's parts as its owner last declared them (CopyRecords): the copy holds them from the start.
    RecordParts Record{};
    // The effects showing on it, for the copy to play from the start (EffectVisualsService).
    std::vector<GameId> EffectIds;
    // The effects it holds, (spell, effect): the copy answers scripts and conditions with them (OwnerEffects).
    std::vector<struct Payloads::ActiveEffects::Held> HeldEffects;
    Tints FaceTints{};
    float Weight{50.f}; // the base's (TESNPC weight): the engine saves it with the actor, not in AppearanceBuffer
    ActorValues InitialActorValues;
    uint32_t PlayerId{};
    bool IsDead{};
    bool IsPlayer{};

    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        constexpr auto cMax = Payloads::ActiveEffects::kMaxEffects;
        aArchive(Tick, SessionId, FormId, BaseId, CellId, Position, Rotation, Wire::Bits<32>(ChangeFlags), AppearanceBuffer,
                 LatestAction, FaceTints, Weight, InitialActorValues, PlayerId, IsDead, IsPlayer, GraphState, Record,
                 Wire::ClampedList(EffectIds, cMax), Wire::ClampedList(HeldEffects, cMax));
    }
    bool operator==(const CharacterSpawn&) const noexcept = default;
};

struct RemoveCharacter
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(SessionId, Whereabouts); }
    bool operator==(const RemoveCharacter&) const noexcept = default;

    uint32_t SessionId{};
    // Where the owner's actor is now; its copies follow.
    ActorWhereabouts Whereabouts{};
};

struct Respawn
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(ActorId, AppearanceBuffer);
        if (!AppearanceBuffer.empty())
            aArchive(ChangeFlags, FaceTints, Weight);
    }
    bool operator==(const Respawn&) const noexcept = default;

    uint32_t ActorId{};
    // With looks, update the existing copy; otherwise make it again from the owner's live state.
    std::string AppearanceBuffer;
    uint32_t ChangeFlags{};
    Tints FaceTints;
    float Weight{50.f};
};

struct RespawnRequest
{
    uint32_t ActorId{};
    std::string AppearanceBuffer;
    uint32_t ChangeFlags{0};
    // With an appearance, the owner's looks beside it: its tints and its base's weight.
    Tints FaceTints{};
    float Weight{50.f};
    // The owner's state now, sent with its own respawn: what the new copies start from.
    bool HasState{false};
    ActionEvent LatestAction{};
    std::string GraphState;
    ActorData Data{};

    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(ActorId, AppearanceBuffer, ChangeFlags, FaceTints, Weight, HasState);
        if (HasState)
            aArchive(LatestAction, GraphState, Data);
    }
    bool operator==(const RespawnRequest&) const noexcept = default;
};
} // namespace Payloads

struct NotifyActorName final : MessageOf<Payloads::ActorName, kNotifyActorName> {};
// An action's hold (HostHolds: a ride, a kill move); NotifyHold: granted, to every game (the holder takes its taken
// members); NotifyHoldRefused: to every game, its holder ends the action.
struct HoldRequest final : MessageOf<Payloads::Hold, kHoldRequest> {};
struct NotifyHold final : MessageOf<Payloads::Hold, kNotifyHold> {};
// Its holder lets the hold go; NotifyHoldEnd: to every game, also when the host ends one itself (its holder left,
// a member gone). The host's game takes a taken member back at once.
struct HoldEndRequest final : MessageOf<Payloads::HoldEnd, kHoldEndRequest> {};
struct NotifyHoldEnd final : MessageOf<Payloads::HoldEnd, kNotifyHoldEnd> {};
struct BusyRequest final : MessageOf<Payloads::BusyAsk, kBusyRequest> {};
struct BusyEndRequest final : MessageOf<Payloads::BusyEnd, kBusyEndRequest> {};
struct NotifyBusy final : MessageOf<Payloads::Busy, kNotifyBusy> {};
struct NotifyBusyRefused final : MessageOf<Payloads::BusyRefused, kNotifyBusyRefused> {};
// A part of an actor's record from its owner; NotifyRecord: every other game's CopyRecords takes it.
struct RecordRequest final : MessageOf<Payloads::Record, kRecordRequest> {};
struct NotifyRecord final : MessageOf<Payloads::Record, kNotifyRecord> {};
// A game asks for a part again; NotifyRecordAsk: the actor's owner sends it under a new version.
struct RecordAskRequest final : MessageOf<Payloads::RecordAsk, kRecordAskRequest> {};
struct NotifyRecordAsk final : MessageOf<Payloads::RecordAsk, kNotifyRecordAsk> {};
struct AnnounceCharacterRequest final : MessageOf<Payloads::AnnounceCharacter, kAnnounceCharacterRequest> {};
struct NotifyCharacterSpawn final : MessageOf<Payloads::CharacterSpawn, kNotifyCharacterSpawn> {};
struct NotifyRemoveCharacter final : MessageOf<Payloads::RemoveCharacter, kNotifyRemoveCharacter> {};
struct RemoveCharacterRequest final : MessageOf<Payloads::RemoveCharacter, kRemoveCharacterRequest> {};
struct NotifyRespawn final : MessageOf<Payloads::Respawn, kNotifyRespawn> {};
struct RespawnRequest final : MessageOf<Payloads::RespawnRequest, kRespawnRequest> {};
