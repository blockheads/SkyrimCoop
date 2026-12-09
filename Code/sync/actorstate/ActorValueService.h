#pragma once

#include <NoCopyMove.h>
#include <Structs/ActorStateMessages.h>
#include <Structs/CharacterMessages.h>
#include <Structs/ActorValues.h>
#include <core/ActorProof.h>
#include <map>
#include <optional>
#include <set>

struct World;
struct DisconnectedEvent;
struct ActorRemovedEvent;
struct UpdateEvent;
struct HealthChangeEvent;
struct ActorValueChangeEvent;
struct ActorDeathChangeEvent;
struct DeathActionReplayedEvent;
struct ReferenceLoadedEvent;
struct NotifyCharacterSpawn;
struct NotifyRemoveCharacter;
struct TransportService;
class IActorBridge;

// Owner writes send discrete values and death; regenerating pools are compared every 100 ms.
struct ActorValueService
{
    // ActorValue::kDragonSouls: never synced, setting it shows "Dragon soul collected".
    static constexpr uint32_t kDragonSouls = 133;

    ActorValueService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~ActorValueService() noexcept = default;
    NO_COPY_MOVE(ActorValueService);

    // SwitchRace recalculates the copy's values: restore its owner's latest values afterward.
    void RestoreCopyValues(uint32_t aSessionId) noexcept;

private:
    void OnLocalComponentAdded(entt::registry& aRegistry, entt::entity aEntity) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnActorRemoved(const ActorRemovedEvent&) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnValueChanged(const ActorValueChangeEvent&) noexcept;
    void OnDeathChanged(const ActorDeathChangeEvent&) noexcept;
    void OnDeathActionReplayed(const DeathActionReplayedEvent&) noexcept;
    void OnReferenceLoaded(const ReferenceLoadedEvent&) noexcept;
    void OnSpawn(const NotifyCharacterSpawn&) noexcept;
    void OnRemove(const NotifyRemoveCharacter&) noexcept;
    void OnActorValueChanges(const NotifyActorValueChanges&) noexcept;
    void OnActorMaxValueChanges(const NotifyActorMaxValueChanges&) noexcept;
    void OnHealthChange(const HealthChangeEvent&) noexcept;
    void OnHealthChangeBroadcast(const NotifyHealthChangeBroadcast&) noexcept;
    void ApplyForwardedHit(const NotifyHealthChangeBroadcast& acMessage, const OwnedActor& acOwn) const noexcept;
    // Blows of claimed kill moves on this game's actors: dropped once the pair plays here (its clip kills, 42838),
    // applied as a plain hit if the pair ends first (never played here).
    void RunHeldBlows() noexcept;
    void OnDeathStateChange(const NotifyDeathStateChange&) noexcept;
    void ApplyDeathState(uint32_t aSessionId) noexcept;
    void ApplyCopyPools() noexcept;
    void RunSmallHealthUpdates() noexcept;
    void RunPoolUpdates() noexcept;
    void RunDeathStateUpdates() noexcept;
    void BroadcastActorValues() noexcept;
    void CreateActorValuesComponent(entt::entity aEntity, uint32_t aFormId) noexcept;

    struct CopyDeath
    {
        bool IsDead{};
        std::optional<uint64_t> ActionTick;
        bool Reanimated = false;
        uint32_t KillerId{};
    };

    World& m_world;
    entt::dispatcher& m_dispatcher;
    TransportService& m_transport;
    IActorBridge& m_actorBridge;
    std::unordered_map<uint32_t, float> m_smallHealthChanges;
    std::vector<NotifyHealthChangeBroadcast> m_heldBlows;
    std::map<uint32_t, std::set<uint32_t>> m_changedValues;
    std::map<uint32_t, bool> m_changedDeaths; // form id -> final engine event seen
    std::map<uint32_t, std::optional<uint64_t>> m_resurrections;
    std::set<uint32_t> m_reanimations; // form ids up by a Reanimate effect since the last update
    // Kept after convergence too: a delayed death action must not undo a newer resurrection.
    std::unordered_map<uint32_t, CopyDeath> m_copyDeathStates;

public:
    // Its owner's game said it died.
    [[nodiscard]] bool OwnerDead(uint32_t aSessionId) const noexcept
    {
        const auto cState = m_copyDeathStates.find(aSessionId);
        return cState != m_copyDeathStates.end() && cState->second.IsDead;
    }

private:
    std::unordered_map<uint32_t, uint64_t> m_replayedDeaths; // form id -> owner action tick
    std::unordered_map<uint32_t, ActorValues> m_copyValues; // session id -> the owner's values
    std::set<uint32_t> m_copyPoolsPending;
    std::chrono::steady_clock::time_point m_lastPoolSend;
};
