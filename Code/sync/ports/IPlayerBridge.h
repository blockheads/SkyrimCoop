#pragma once

#include <NoCopyMove.h>

#include <cstdint>
#include <string>
#include <vector>
#include <Structs/Tints.h>
#include <Structs/Inventory.h>
#include <Structs/ActionEvent.h>
#include <glm/vec3.hpp>
#include <core/ActorProof.h>

struct PartyMarkerSet;

/// PlayerCharacter::Get() and all pPlayer->* operations.
/// No SKSE types in any signature.
class IPlayerBridge
{
public:
    virtual ~IPlayerBridge() = default;
    IPlayerBridge() = default;
    NO_COPY_MOVE(IPlayerBridge);

    // Opens the authorized follower trade menu on this player's game.
    virtual bool OpenFollowerInventory(uint32_t aNpcFormId) noexcept = 0;

    // --- Identity ---
    [[nodiscard]] virtual uint32_t GetPlayerFormId() const noexcept = 0;
    [[nodiscard]] virtual uint32_t GetPlayerBaseNpcFormId() const noexcept = 0;

    // --- Position / world ---
    virtual void GetPlayerPosition(float& aX, float& aY, float& aZ) const noexcept = 0;
    [[nodiscard]] virtual uint32_t GetPlayerParentCellId() const noexcept = 0;
    [[nodiscard]] virtual uint32_t GetPlayerWorldSpaceId() const noexcept = 0;
    virtual void SetPlayerWaypoint(float aX, float aY, float aZ, uint32_t aWorldSpaceFormId) noexcept = 0;
    virtual void RemovePlayerWaypoint() noexcept = 0;
    // UI-only party locations; a complete replacement, including an empty set on disconnect.
    virtual void SetPartyMarkers(const PartyMarkerSet& acMarkers) noexcept = 0;

    // --- State ---
    [[nodiscard]] virtual bool IsPlayerAlive() const noexcept = 0;
    [[nodiscard]] virtual bool IsPlayerMounted() const noexcept = 0;
    // Its get-on or get-off not over: flags2 kGettingOnOffMount (37905 or 37906 until 42881), or its own pair clip still
    // running (bIsSynced, which outlasts the flag).
    [[nodiscard]] virtual bool IsPlayerGettingOnOffMount() const noexcept = 0;
    // Its get-on's flag cleared (42881) with its pair clip still running: sends it the PairEnd its pair's end would
    // (Deactivate 32797), true if sent. A refused ride's horse half can be gone, and that PairEnd with it (mounts.md).
    virtual bool PlayerEndsMountPair() noexcept = 0;
    // Off its mount, with no Dismount (a ride the host refused).
    virtual void PlayerStopRiding() noexcept = 0;
    // Onto a horse another player drives, seated at once: linked (40345, 41532; the horse keeps its driver), then the
    // engine's quick get-on (PutActorOnMountQuick, HorseEnterInstant, no paired clip). False when it refuses.
    virtual bool PlayerSitOnMountQuick(const CopyActor& acMount) noexcept = 0;
    // A passenger drives now: the horse names it (12074), its get-on's player step (40725: controls, the mount's
    // EnablePlayerControl 41710) and the horse's package evaluated again (player-mount.md, probe 4c).
    virtual void PlayerTakeReins(const OwnedActor& acMount) noexcept = 0;
    // In a session a dead player waits for the party instead of loading the last save.
    virtual void HoldPlayerDeathReload(bool aHold) noexcept = 0;
    // Back alive from a real death (docs/design/death.md, "Real death").
    virtual void RevivePlayer() noexcept = 0;
    // Its death's ragdoll out of the physics world, queued as the engine ends a ragdoll (a revive does not end it).
    virtual void EndPlayerRagdoll() noexcept = 0;
    // The player beside acAnchor on a floor rays found (CheckedPlacement), from bearing aSlot (one per player); false
    // while its cell's physics is not loaded or no spot passes.
    [[nodiscard]] virtual bool PlacePlayerBeside(const glm::vec3& acAnchor, uint32_t aSlot) noexcept = 0;
    virtual void SetSpectatorTarget(const CopyActor& acTarget) noexcept = 0;
    // The camera back on this game's player.
    virtual void ClearSpectatorTarget() noexcept = 0;
    // Each frame while spectating: the view stays third person (docs/design/death.md, "Spectating").
    virtual void KeepSpectatorView() noexcept = 0;
    virtual void HoldDeathControls(bool aHold) noexcept = 0;
    [[nodiscard]] virtual bool IsScriptCameraHeld() const noexcept = 0;

    // --- Difficulty / settings ---
    [[nodiscard]] virtual uint32_t GetDifficulty() const noexcept = 0;
    virtual void SetDifficulty(uint32_t aDifficulty) noexcept = 0;
    [[nodiscard]] virtual float GetGreetDistance() const noexcept = 0;
    virtual void SetGreetDistance(float aDistance) noexcept = 0;

    // --- Level ---
    [[nodiscard]] virtual uint16_t GetPlayerLevel() const noexcept = 0;

    // --- Actor values (player convenience accessors) ---
    [[nodiscard]] virtual float GetPlayerActorValue(uint32_t aIndex) const noexcept = 0;

    virtual void EquipSpell(uint32_t aSpellFormId, uint32_t aSlot) noexcept = 0;
    virtual void EquipShout(uint32_t aShoutFormId) noexcept = 0;

    // --- Race ---
    [[nodiscard]] virtual uint32_t GetPlayerRaceFormId() const noexcept = 0;

    // --- 3D loaded ---
    [[nodiscard]] virtual bool IsPlayerLoaded() const noexcept = 0;
    // Whether the engine teleported the player since the last call (PositionPlayerEvent).
    virtual bool ConsumeTeleported() noexcept = 0;
    // The way the player faces (radians clockwise from north).
    [[nodiscard]] virtual float GetPlayerHeading() const noexcept = 0;
    // Turns the player, and with it the camera, to face this way.
    virtual void SetPlayerHeading(float aHeading) noexcept = 0;
    // The players stacked on one spot, who pass through each other; everyone else collides as usual. Every frame
    // while it lasts: an actor's collision group comes from its current controller.
    virtual void SetPassThrough(const std::vector<uint32_t>& acActorFormIds) noexcept = 0;
    // Stops listening for teleports (CharacterService going away: the engine must not call into a
    // DLL that is being unloaded).
    virtual void StopTeleportEvents() noexcept = 0;

    // --- Show HUD message ---
    virtual void ShowHudMessage(const std::string& aMessage) noexcept = 0;
    // The engine's notice of an item added (aCount > 0) or removed: "Gold (40) Removed".
    virtual void ShowItemChangeMessage(uint32_t aItemFormId, int32_t aCount) noexcept = 0;
    // Shows that actor's health bar on the HUD, as when the player's hit lowers its health.
    virtual void ShowEnemyHealth(const CopyActor& acActor) noexcept = 0;

    [[nodiscard]] virtual Tints GetPlayerFaceTints() const noexcept = 0;


    // --- Player parent cell for actor MoveTo ---
    [[nodiscard]] virtual uint32_t GetPlayerParentCellFormId() const noexcept = 0;

};
