#pragma once
#include <copy/CopyTypes.h>
#include <core/ReferenceTypes.h>
#include <set>
#include <span>
#include <string_view>

namespace Coop
{
// Resolve the registration again at each operation. Report missing 3D and process separately.
struct CopyPort
{
    virtual ~CopyPort() = default;
    [[nodiscard]] virtual std::optional<ActorReport> ReadPlayer() const = 0;
    // An unavailable process list is distinct from a loaded but empty cell.
    [[nodiscard]] virtual std::optional<std::vector<NpcObservation>> ReadNpcs() = 0;
    // Local actors Actor::KillImpl (37896) killed since the last call.
    [[nodiscard]] virtual std::set<uint32_t> Deaths() = 0;
    virtual void BeginGuest() = 0;
    [[nodiscard]] virtual ValueChanges ChangedValues() = 0;
    [[nodiscard]] virtual std::optional<Attributes> ReadValues(const ActorSource&, const AttributeMask&,
                                                             bool aSkipDefaults) = 0;
    [[nodiscard]] virtual bool WriteValues(const PlaybackActor&, const Attributes&, const AttributeMask&) = 0;
    // Include later changes to equipped hands. An earlier equip can finish after a newer report.
    [[nodiscard]] virtual std::vector<RegistrationChange> Changes() = 0;
    virtual void Clear(CopyCleanup aCleanup) = 0;
    // A queued post-render deletion can still be in the VM's save data.
    [[nodiscard]] virtual bool Deleting() const = 0;
    [[nodiscard]] virtual std::optional<NativeActor> Observe(WorldId aWorld, SubjectId aId) const = 0;
    virtual void Create(WorldId aWorld, ActorLife aBody, CopyKind aKind, const Appearance& aLooks) = 0;
    // Release only the model held for this registration. False if it changed during setup.
    // aOwnerAwayMs: how long the copy waited for its owner to arrive from another place.
    [[nodiscard]] virtual bool Reveal(const PlaybackActor& aActor, std::string_view aTimeout,
                                      uint64_t aOwnerAwayMs) = 0;
    [[nodiscard]] virtual NpcDeparture Departure(const ActorSource& aSource) const = 0;
    virtual void Retire(const PlaybackActor& aActor, const NpcDeparture& aDeparture) = 0;
    virtual void Choose(const PlaybackActor& aActor, const NpcChoice& aChoice) = 0;
    virtual void SetAppearance(const PlaybackActor& aActor, const Appearance& aLooks) = 0;
    // Observe model identity and native activity without taking either graph manager.
    [[nodiscard]] virtual std::optional<FurnitureReading> ReadFurniture(const PlaybackActor& aActor,
                                                                        ObjectAddress aFurniture) const = 0;
    virtual bool Seat(const PlaybackActor& aActor, FurnitureWork aWork, BipedState aBiped,
                      ObjectAddress aFurniture) = 0;
    virtual void Paint(const PlaybackActor& aActor, const std::vector<Tints::Entry>& aTints) = 0;
    virtual void Revive(const PlaybackActor& aActor, bool aRaised) = 0;
    virtual void Dress(const PlaybackActor& aActor, const std::vector<Garment>& aItems) = 0;
    virtual void Equip(const PlaybackActor& aActor, const Hands& aHands) = 0;
    virtual void Trim(const PlaybackActor& aActor, std::span<const CopyDrop> aDrops) = 0;
    [[nodiscard]] virtual std::set<uint32_t> ChangedFactions() = 0;
    [[nodiscard]] virtual std::optional<std::vector<FactionRank>> ReadFactions(const ActorSource& aSource) = 0;
    [[nodiscard]] virtual std::optional<std::vector<FactionRank>> ReadFactions(const PlaybackActor& aActor) = 0;
    [[nodiscard]] virtual bool SetFactions(const PlaybackActor& aActor, std::span<const FactionRank> aRanks) = 0;
    virtual void Restore(const PlaybackActor& aActor, const ActorCondition& aState,
                         std::span<const PoolWrite> aWrites, std::optional<bool> aDraw) = 0;
};
} // namespace Coop
