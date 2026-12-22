#pragma once
#include <DeferredRelease.h>
#include <copy/CopyPort.h>
#include <functional>
#include <map>
#include <utility>
#include <vector>

namespace Coop::Tests
{
struct FakeCopies final : CopyPort
{
    // The engine can report a stored package when its running package is do-nothing.
    std::map<SubjectId, std::pair<uint32_t, uint32_t>> storedPackage;
    std::map<SubjectId, uint32_t> localScene;
    uint32_t CurrentScene(SubjectId aId)
    {
        const SceneQuery query{guest, created.at(aId) == CopyKind::Player};
        return query.FromReport() ? actors.at(aId).state.scene : localScene[aId];
    }
    // Model a conditional/closest-match alias fill (25063 -> 25160) casting the first eligible living actor
    // into aScene: 25160 skips g_thePlayer; our detour applies AliasFillCandidate to exclude player copies too.
    SubjectId FillConditionalScene(uint32_t aScene, SubjectId aLocalPlayer, std::span<const SubjectId> aCandidates);
    bool busyBody{}, knocked{};
    unsigned seatCalls{};
    bool CanSavePackage(SubjectId aActor) const
    {
        const auto [package, data] = storedPackage.at(aActor);
        return (package == 0) == (data == 0);
    }
    std::map<SubjectId, FurnitureBodies> physics;
    std::map<uint32_t, unsigned> furnitureModels;
    std::map<SubjectId, ObjectAddress> linked;
    std::map<SubjectId, unsigned> managers;
    std::map<uint32_t, std::vector<uint16_t>> delivered;
    struct Base
    {
        Appearance looks;
        uint16_t level{1};
    };
    std::map<uint32_t, Base> bases;
    std::set<uint32_t> racesWithoutFaceMaterial;
    std::map<uint32_t, uint32_t> placedBase;
    std::map<std::string, std::string> names;
    std::map<uint32_t, std::string> aliasMessages; // A transferred save can still own the old quest name.
    std::map<uint64_t, std::string> customNames;
    void ClearCachedName(NativeActor& aCopy);
    std::optional<ActorReport> player;
    std::optional<std::vector<NpcObservation>> population;
    bool guest{}, raceMenu{}, saving{}, readingItems{};
    // Model a VM job outliving the render in which it was submitted.
    void Render()
    {
        if (m_pendingRenders)
            --m_pendingRenders;
    }
    [[nodiscard]] bool Deleting() const override
    {
        return m_pendingRenders != 0;
    }
    // Actor::Update (37348): a copy has no reason of its own to sneak, so Skyrim performs the sneak action to stand it up.
    void UpdateActors();
    std::vector<PoolWrite> valueWrites;
    std::map<uint32_t, Attributes> base;
    std::map<uint32_t, std::map<uint8_t, float>> defaults;
    std::function<void(SubjectId)> onWear;
    std::map<SubjectId, Attributes> values;
    std::vector<uint8_t> reads, writes;
    ValueChanges changed;
    void SetValue(uint32_t aForm, uint8_t aId, Attribute aValue)
    {
        base[aForm][aId] = aValue;
        changed.local[aForm].set(aId);
    }
    ValueChanges ChangedValues() override { return std::exchange(changed, {}); }
    std::optional<Attributes> ReadValues(const ActorSource& aSource, const AttributeMask& aMask,
                                         bool aSkipDefaults) override;
    bool WriteValues(const PlaybackActor& aActor, const Attributes& aValues, const AttributeMask& aMask) override;
    std::map<uint32_t, NpcDeparture> departures;
    std::map<uint32_t, Location> questTargets;
    std::set<uint32_t> aliases, persistent, disabled;
    // Actor::flags2 bit 5 (kNoBleedoutRecovery): keyed by form so placed NPCs keep a record-owned flag across release.
    std::set<uint32_t> noBleedoutRecovery;
    std::set<uint32_t> localModels;
    std::set<uint32_t> hidden;
    // A job remembers the loader's answer and the base form it started loading until 13022 or 13023, even across admission.
    struct QueuedLoad
    {
        bool load{};
        uint32_t base{};
    };
    std::map<uint32_t, QueuedLoad> loading;
    std::map<uint32_t, uint32_t> modelBase; // The template base whose 3D/behavior graph is currently attached.
    std::set<uint32_t> reloadAfterLoad;
    std::set<uint32_t> queuedByte; // +0x9A survives 13022 even after the handle is gone.
    bool StartModel(uint32_t aForm);
    void FinishModel(uint32_t aForm);
    std::map<SubjectId, CopyKind> created;
    // A live, fileless actor can survive a load even when the ESS omitted it.
    std::map<uint32_t, uint64_t> spawned;
    std::map<uint32_t, Appearance> placed;
    std::set<uint32_t> unavailable;
    std::map<uint32_t, ActorKey> missing;
    [[nodiscard]] std::optional<std::vector<NpcObservation>> ReadNpcs() override
    {
        auto result = population;
        if (population)
            for (auto& npc : *population)
                npc.revived = false;
        return result;
    }
    std::set<uint32_t> deaths;
    [[nodiscard]] std::set<uint32_t> Deaths() override
    {
        return std::exchange(deaths, {});
    }
    void Kill(uint32_t aForm) // 37896: the actor is dead when the call returns.
    {
        const auto npc = std::ranges::find(*population, aForm, &NpcObservation::form);
        auto& state = npc->actor->state;
        state.dead = true;
        state.raised = false;
        state.health.current = 0;
        deaths.insert(aForm);
    }
    void BeginGuest() override;
    std::vector<RegistrationChange> changes;
    std::map<SubjectId, NativeActor> actors;
    // Update3DModel_Impl (39395) bit 0x20 detaches Havok (37307) and Actor::Load3D (37177) omits InitHavok on NPCs.
    std::set<SubjectId> havokDetached;
    [[nodiscard]] bool HasHavok(SubjectId aId) const
    {
        return actors.contains(aId) && !havokDetached.contains(aId);
    }
    std::map<SubjectId, std::map<ItemId, int32_t>> carried;
    std::set<ItemId> refuseWear;
    bool containerEvents{};
    unsigned bagAdds{}, bagRemoves{};
    std::map<SubjectId, ActorKey> visible;
    std::vector<std::string> warnings;
    [[nodiscard]] std::optional<ActorReport> ReadPlayer() const override
    {
        return raceMenu ? std::nullopt : player;
    }
    std::vector<RegistrationChange> Changes() override
    {
        for (const auto form : std::exchange(m_finished, {}))
        {
            if (reloadAfterLoad.contains(form) && !loading.contains(form))
            {
                reloadAfterLoad.erase(form);
                if (const auto it = actors.find(SubjectId{form});
                    it != actors.end() && it->second.key.model && !disabled.contains(form))
                {
                    const auto before = it->second.key;
                    it->second.key.model = 0;
                    it->second.key.graph = 0;
                    localModels.erase(form);
                    modelBase.erase(form);
                    StartModel(form);
                    changes.push_back({before, it->second.key});
                    continue;
                }
            }
            UpdateModel(form);
        }
        std::erase_if(missing, [this](const auto& aRow) {
            if (unavailable.contains(aRow.first))
                return false;
            changes.push_back({aRow.second, {}});
            return true;
        });
        for (const auto& [id, actor] : actors)
        {
            if (actor.state.dead && m_heldBleedout.contains(id))
                HoldBleedout(id, actor.key.form, true, true, 0);
            if (!saving && m_waitingForSave.erase(actor.key.registration))
                changes.push_back({actor.key, actor.key});
            if (!readingItems && m_waitingForMenu.erase(actor.key.registration))
                changes.push_back({actor.key, actor.key});
            auto& previous = m_outfits[id];
            // Only the process slots and weapon flags are sampled. Tests post a registration
            // change when an equip or outfit reset ends, including clothing without a hand change.
            if (previous.hands != actor.hands || previous.drawn != actor.state.drawn ||
                previous.changing != actor.weaponChanging)
            {
                changes.push_back({actor.key, actor.key});
                previous = {actor.hands, actor.state.drawn, actor.weaponChanging};
            }
        }
        return std::exchange(changes, {});
    }
    void Clear(CopyCleanup aCleanup) override;
    [[nodiscard]] bool FinishRetirements();
    std::multiset<SubjectId> deleted;
    uint64_t registration{};
    uint32_t nextForm{0xFF000012};
    bool hasProcess{true};
    bool refuseDraw{};
    unsigned draws{};
    std::vector<BuildStep> calls;
    std::function<void()> reenter;
    std::optional<BuildStep> refuse;

    [[nodiscard]] std::optional<NativeActor> Observe(WorldId aWorld, SubjectId aId) const override;
    void Create(WorldId aWorld, ActorLife aBody, CopyKind aKind, const Appearance& aLooks) override;
    [[nodiscard]] bool Reveal(const PlaybackActor& aActor, const FirstFrameWait& aWait) override;
    std::vector<uint64_t> ownerWaits;
    std::vector<std::pair<uint64_t, uint64_t>> lateAges; // a late copy's age when last checked, and when shown
    [[nodiscard]] NpcDeparture Departure(const ActorSource& aSource) const override;
    void Retire(const PlaybackActor& aActor, const NpcDeparture& aDeparture) override;
    void Choose(const PlaybackActor& aActor, const NpcChoice& aChoice) override;
    void SetAppearance(const PlaybackActor& aActor, const Appearance& aLooks,
                       AppearanceUpdate (*aDecide)(bool, bool)) override;
    [[nodiscard]] std::optional<FurnitureReading> ReadFurniture(const PlaybackActor& aActor,
                                                                ObjectAddress aFurniture) const override;
    bool Seat(const PlaybackActor& aActor, FurnitureWork aWork, BipedState aBiped, ObjectAddress aFurniture) override;
    void Paint(const PlaybackActor& aActor, const std::vector<Tints::Entry>& aTints) override;
    bool hasDeathPort{}, dying{};
    unsigned resurrections{}, reanimations{};
    void FinishDeath(SubjectId aId);
    void Revive(const PlaybackActor& aActor, bool aRaised) override;
    void Dress(const PlaybackActor& aActor, const std::vector<Garment>& aItems) override;
    void Equip(const PlaybackActor& aActor, const Hands& aHands) override;
    void Trim(const PlaybackActor& aActor, std::span<const CopyDrop> aDrops) override;
    std::map<uint32_t, std::vector<FactionRank>> factions;
    std::set<uint32_t> factionChanges;
    unsigned factionReads{};
    [[nodiscard]] std::set<uint32_t> ChangedFactions() override;
    [[nodiscard]] std::optional<std::vector<FactionRank>> ReadFactions(const ActorSource& aSource) override;
    [[nodiscard]] std::optional<std::vector<FactionRank>> ReadFactions(const PlaybackActor& aActor) override;
    [[nodiscard]] bool SetFactions(const PlaybackActor& aActor, std::span<const FactionRank> aRanks) override;
    void Restore(const PlaybackActor& aActor, const ActorCondition& aState,
                 std::span<const PoolWrite> aWrites, std::optional<bool> aDraw) override;
    void Rebuild(SubjectId aId);

  private:
    std::set<SubjectId> m_heldBleedout;
    void HoldBleedout(SubjectId aId, uint32_t aForm, bool aCopy, bool aDead, uint8_t aDown);
    std::set<SubjectId> m_corpses;
    struct Outfit
    {
        Hands hands;
        bool drawn{}, changing{};
    };
    mutable std::map<SubjectId, Outfit> m_outfits;
    void UpdateModel(uint32_t aForm);
    std::set<uint64_t> m_waitingForSave;
    std::set<uint64_t> m_waitingForMenu;
    std::set<uint32_t> m_finished;
    std::set<uint32_t> m_refused;
    DeferredRelease<ActorKey> m_pending;
    unsigned m_pendingRenders{};
    void Remove(const ActorKey& aKey);
    NativeActor* Resolve(const PlaybackActor& aActor, BuildStep aCall);
};
} // namespace Coop::Tests
