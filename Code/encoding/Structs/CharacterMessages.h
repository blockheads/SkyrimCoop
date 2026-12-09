#pragma once

#include <Wire/Message.h>
#include <Structs/MagicMessages.h>
#include <Structs/ActionEvent.h>
#include <Structs/ActorData.h>
#include <Structs/ActorValues.h>
#include <Structs/ActorWhereabouts.h>
#include <Structs/BodyFrame.h>
#include <Structs/Factions.h>
#include <Structs/GameId.h>
#include <Structs/GraphOps.h>
#include <Structs/Inventory.h>
#include <Structs/Perks.h>
#include <Structs/Recipe.h>
#include <Structs/RecordPart.h>
#include <Structs/Rotator2_NetQuantize.h>
#include <Structs/ScriptValue.h>
#include <Structs/Tints.h>
#include <Structs/Vector3_NetQuantize.h>
#include <Wire/Archive.h>
#include <Wire/Buffer.h>
#include <algorithm>
#include <array>
#include <optional>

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

// An action's claim on the actors it involves (HostClaims; one-simulator.md, "Action claims"): the host grants all or
// none. A taken member is the claimer's game's until given back; a locked one keeps its owner, busy meanwhile.
struct ClaimMember
{
    bool operator==(const ClaimMember&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(ActorId, Take); }
    uint32_t ActorId{};
    bool Take{};
};

struct Claim
{
    bool operator==(const Claim&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(ClaimId, Kind, Reason, ForId, Tick, Wire::List(Members, kMaxMembers)); }

    enum Kind : uint8_t
    {
        kRide,     // a rider's get-on: its horse taken
        kKillMove, // a kill move: its attacker and its victim locked, each its owner's still
    };
    enum Refusal : uint8_t
    {
        kNone,
        kHeld,       // a member is in another claim (crossed kill moves, two riders): a kill move drops its blow
        kCannotTake, // its kind's rule (a victim dead or frozen) or a summon: a kill move swings plainly (42350)
    };

    uint32_t ClaimId{}; // the host's, granted
    uint8_t Kind{};
    uint8_t Reason{}; // a refusal's
    uint32_t ForId{}; // the acting actor (a rider, a kill move's attacker), its owner's game the holder
    uint64_t Tick{};  // the action's
    std::vector<ClaimMember> Members;
    static constexpr uint64_t kMaxMembers = 16;
};

// A claimed actor back to the host, with its holder's current placement (a native travel's implicit dismount too). One
// that died meanwhile died on its holder's game, as any actor a game owns: its death went out as an owner's.
struct ActorGiveBack
{
    bool operator==(const ActorGiveBack&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(ActorId, ClaimId, Whereabouts, Tick, Taken, Ended); }
    uint32_t ActorId{};
    uint32_t ClaimId{}; // the claim it ends
    ActorWhereabouts Whereabouts;
    // The holder's last graph update sent (an exit pair's PairEnd due with it, 32797): the host's game takes the actor
    // once its copy has run that far (ReplayState::TakesOverMount); 0 at once.
    uint64_t Tick{};
    bool Taken{};  // the host's: a taken member (the host's game takes it back), not a locked one
    bool Ended{};  // the host's: its claim's last member back
};

// A kill move's victim died by its clip on the game holding the move's claim: its owner's game kills it by that word.
struct ClaimedKill
{
    bool operator==(const ClaimedKill&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(VictimId, KillerId); }
    uint32_t VictimId{};
    uint32_t KillerId{}; // the holder's actor, in the claim with it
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
} // namespace Payloads

struct NotifyActorName final : MessageOf<Payloads::ActorName, kNotifyActorName> {};
// An action's claim (HostClaims: a ride, a kill move); NotifyClaim: granted, to every game (the holder takes its taken
// members); NotifyClaimRefused: to every game, its claimer ends the action.
struct ClaimRequest final : MessageOf<Payloads::Claim, kClaimRequest> {};
struct NotifyClaim final : MessageOf<Payloads::Claim, kNotifyClaim> {};
struct NotifyClaimRefused final : MessageOf<Payloads::Claim, kNotifyClaimRefused> {};
// Its holder gives it back; NotifyActorGiveBack: the host's game takes it once its copy ran the holder's ops.
struct ActorGiveBackRequest final : MessageOf<Payloads::ActorGiveBack, kActorGiveBackRequest> {};
struct NotifyActorGiveBack final : MessageOf<Payloads::ActorGiveBack, kNotifyActorGiveBack> {};
// The claim's holder killed its kill move's victim; NotifyClaimedKill: to the victim's owner alone, which kills it.
struct ClaimedKillRequest final : MessageOf<Payloads::ClaimedKill, kClaimedKillRequest> {};
struct NotifyClaimedKill final : MessageOf<Payloads::ClaimedKill, kNotifyClaimedKill> {};
// A part of an actor's record from its owner; NotifyRecord: every other game's CopyRecords takes it.
struct RecordRequest final : MessageOf<Payloads::Record, kRecordRequest> {};
struct NotifyRecord final : MessageOf<Payloads::Record, kNotifyRecord> {};
// A game asks for a part again; NotifyRecordAsk: the actor's owner sends it under a new version.
struct RecordAskRequest final : MessageOf<Payloads::RecordAsk, kRecordAskRequest> {};
struct NotifyRecordAsk final : MessageOf<Payloads::RecordAsk, kNotifyRecordAsk> {};

namespace Payloads
{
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
} // namespace Payloads
struct AnnounceCharacterRequest final : MessageOf<Payloads::AnnounceCharacter, kAnnounceCharacterRequest> {};

namespace Payloads
{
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
} // namespace Payloads
struct NotifyCharacterSpawn final : MessageOf<Payloads::CharacterSpawn, kNotifyCharacterSpawn> {};

namespace Payloads
{
struct RemoveCharacter
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(SessionId, Whereabouts); }
    bool operator==(const RemoveCharacter&) const noexcept = default;

    uint32_t SessionId{};
    // Where the owner's actor is now; its copies follow.
    ActorWhereabouts Whereabouts{};
};
} // namespace Payloads
struct NotifyRemoveCharacter final : MessageOf<Payloads::RemoveCharacter, kNotifyRemoveCharacter> {};

struct RequestRemoveCharacter final : MessageOf<Payloads::RemoveCharacter, kRequestRemoveCharacter> {};

namespace Payloads
{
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
} // namespace Payloads
struct NotifyRespawn final : MessageOf<Payloads::Respawn, kNotifyRespawn> {};

namespace Payloads
{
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
struct RequestRespawn final : MessageOf<Payloads::RespawnRequest, kRequestRespawn> {};
