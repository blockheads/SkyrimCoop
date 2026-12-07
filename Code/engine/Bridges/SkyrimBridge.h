#pragma once

#include <core/ActorProof.h>
#include <ports/IActorBridge.h>
#include <ports/IFormBridge.h>
#include <ports/IPlayerBridge.h>
#include <ports/IWorldBridge.h>

#include <atomic>
#include <string>

/// Real SKSE implementation of all five bridge interfaces.
/// This is the ONLY file (along with SkyrimBridge.cpp) that is allowed to
/// include SKSE headers (Actor.h, PlayerCharacter.h, Sky.h, etc.).
/// Compiled only as part of SkyrimCoop — never into test targets.
class SkyrimBridge
    : public IActorBridge
    , public IFormBridge
    , public IPlayerBridge
    , public IWorldBridge
{
public:
    SkyrimBridge() = default;
    ~SkyrimBridge() override = default;

    // -----------------------------------------------------------------
    // IActorBridge
    // -----------------------------------------------------------------
    bool ActorExists(uint32_t aFormId) const noexcept override;
    bool IsActorDead(uint32_t aFormId) const noexcept override;
    bool IsPlayerSummon(uint32_t aFormId) const noexcept override;
    bool IsOtherPlayer(uint32_t aFormId) const noexcept override;
    void SetActorCopy(uint32_t aFormId, bool aCopy) noexcept override;
    bool SetActorPersistent(uint32_t aFormId, bool aPersistent = true) noexcept override;
    bool KeepActor(uint32_t aFormId, bool aKeep) noexcept override;
    bool IsActorCopy(uint32_t aFormId) const noexcept override;
    void SetActorPlayer(uint32_t aFormId, bool aPlayer) noexcept override;
    uint32_t GetCommandingActor(uint32_t aFormId) const noexcept override;
    void KillActor(const CopyActor& acCopy) noexcept override;
    bool DamageActorHealth(const OwnedActor& acOwn, uint32_t aAttackerFormId, float aDamage) noexcept override;
    void RespawnActor(const CopyActor& acCopy) noexcept override;
    void ResurrectActor(const CopyActor& acCopy) noexcept override;
    void ReanimateActor(const CopyActor& acCopy) noexcept override;
    void ResumeActorAnimation(const CopyActor& acCopy) noexcept override;
    void DeleteActor(uint32_t aFormId) noexcept override;
    void MoveActorTo(uint32_t aFormId, uint32_t aCellId, float aX, float aY, float aZ) noexcept override;
    void SetActorRotation(uint32_t aFormId, float aX, float aZ) noexcept override;
    bool ApplyRemoteMovement(const CopyActor& acCopy, const float aPosition[3],
        const float aRotation[3], float aDirection, CopyMove aMove) noexcept override;
    void GetActorPosition(uint32_t aFormId, float& aX, float& aY, float& aZ) const noexcept override;
    bool IsKnockedDown(uint32_t aFormId) const noexcept override;
    bool IsLyingInRagdoll(uint32_t aFormId) const noexcept override;
    bool IsOnGround(uint32_t aFormId) const noexcept override;
    bool CapsuleCollides(uint32_t aFormId) const noexcept override;
    void SetCapsuleCollision(const CopyActor& acCopy, bool aCollides) noexcept override;
    uint8_t BodiesLayer(uint32_t aFormId) const noexcept override;
    bool GraphsStepPhysics(uint32_t aFormId) const noexcept override;
    void SetCopyPhysics(const CopyActor& acCopy, uint8_t aBodiesLayer, bool aGraphsStep) noexcept override;
    void GetActorRotation(uint32_t aFormId, float& aX, float& aY, float& aZ) const noexcept override;
    float GetActorValue(uint32_t aFormId, int32_t aIndex) const noexcept override;
    float GetActorPermanentValue(uint32_t aFormId, int32_t aIndex) const noexcept override;
    float GetActorTemporaryValue(uint32_t aFormId, int32_t aIndex) const noexcept override;
    float GetActorBaseValue(uint32_t aFormId, int32_t aIndex) const noexcept override;
    void SetActorValue(const CopyActor& acCopy, int32_t aIndex, float aValue) noexcept override;
    void ForceActorValue(uint32_t aFormId, int32_t aForceMode, int32_t aIndex, float aValue) noexcept override;
    int32_t GetActorValueCount() const noexcept override;
    bool IsWeaponDrawn(uint32_t aFormId) const noexcept override;
    uint32_t GetEquippedWeaponFormId(uint32_t aActorFormId, uint32_t aSlot) const noexcept override;
    void GenerateMagicCasters(const CopyActor& acCopy) noexcept override;
    void SetMagicCasterDualCasting(const CopyActor& acCopy, uint32_t aCastingSource, bool aDual) noexcept override;
    void CastSpell(const CopyActor& acCopy, uint32_t aSpellFormId, uint32_t aCastingSource,
                   uint32_t aDesiredTargetFormId) noexcept override;
    void InterruptCast(uint32_t aFormId, uint32_t aCastingSource) noexcept override;
    uint32_t GetCastingSpellFormId(uint32_t aFormId, uint32_t aCastingSource) const noexcept override;
    void RemoveSpell(uint32_t aActorFormId, uint32_t aSpellFormId) noexcept override;
    bool IsBleedingOut(uint32_t aFormId) const noexcept override;
    uint32_t GetActiveMagicItemFormId(uint32_t aFormId, uint32_t aSlot) const noexcept override;
    uint32_t GetCombatTargetFormId(uint32_t aFormId) const noexcept override;
    uint32_t GetActorBaseFormId(uint32_t aFormId) const noexcept override;
    bool SetActorBaseFormId(const CopyActor& acCopy, uint32_t aBaseFormId) noexcept override;
    std::string GetActorDisplayName(uint32_t aFormId) const noexcept override;
    void SetActorDisplayName(uint32_t aFormId, const std::string& acName) noexcept override;
    float GetActorBaseWeight(uint32_t aFormId) const noexcept override;
    void SetActorBaseLevel(const CopyActor& acCopy, uint16_t aLevel) noexcept override;
    uint32_t GetActorRaceFormId(uint32_t aFormId) const noexcept override;
    bool ActorHas3D(uint32_t aFormId) const noexcept override;
    bool IsAnimationGraphReady(uint32_t aFormId) const noexcept override;
    std::vector<ActiveEffectInfo> GetActorActiveEffects(uint32_t aFormId) const noexcept override;
    void ReactToAttack(const OwnedActor& acVictim, uint32_t aAttackerFormId) noexcept override;
    uint32_t GetKillerFormId(uint32_t aFormId) const noexcept override;
    std::vector<uint32_t> GetLoadedActorFormIds() const noexcept override;
    void SetActorValues(const CopyActor& acCopy, const ActorValues& acValues) noexcept override;
    Inventory GetActorInventory(uint32_t aFormId) const noexcept override;
    Factions GetActorFactions(uint32_t aFormId) const noexcept override;
    void SetActorFactions(const CopyActor& acCopy, const Factions& acFactions) noexcept override;
    void SetActorWeaponDrawnEx(const CopyActor& acCopy, bool aDraw) noexcept override;
    void ShowActorWeaponDrawn(const CopyActor& acCopy, bool aDrawn) noexcept override;
    WeaponState GetWeaponState(uint32_t aFormId) const noexcept override;
    ActorStateFields GetActorStateFields(uint32_t aFormId) const noexcept override;
    void SetCopyActorStateFlags(const CopyActor& acCopy, uint32_t aFlags1, uint32_t aFlags2) noexcept override;
    void SetCopyNoise(const CopyActor& acCopy, int32_t aNoise) noexcept override;
    bool SetCopyAlpha(const CopyActor& acCopy, float aAlpha) noexcept override;
    void CopyEnterKillMove(const CopyActor& acCopy, uint32_t aKillerFormId) noexcept override;
    void CopyLeaveKillMove(const CopyActor& acCopy) noexcept override;
    void ActorHoldKill(const OwnedActor& acOwn, bool aHold) noexcept override;
    [[nodiscard]] bool ActorKillCounted(uint32_t aFormId) const noexcept override;
    [[nodiscard]] bool ActorKillQueued(uint32_t aFormId) const noexcept override;
    void KillActorBy(const OwnedActor& acOwn, uint32_t aKillerFormId) noexcept override;
    void ActorYieldPair(const OwnedActor& acOwn, uint32_t aCopyFormId) noexcept override;
    bool ActorPerformPlainly(const OwnedActor& acActor, uint32_t aActionId) noexcept override;
    [[nodiscard]] bool ActorCanPair(uint32_t aFormId) const noexcept override;
    bool IsActorTemporary(uint32_t aFormId) const noexcept override;
    bool IsActorMount(uint32_t aFormId) const noexcept override;
    bool IsActorVampireLord(uint32_t aFormId) const noexcept override;
    bool IsActorDisabled(uint32_t aFormId) const noexcept override;
    bool IsActorStillLoading(uint32_t aFormId) const noexcept override;
    bool IsActorDeleted(uint32_t aFormId) const noexcept override;
    void EnableActor(uint32_t aFormId) noexcept override;
    void SetActorHidden(uint32_t aFormId, bool aHidden) noexcept override;
    void DisableActor(const CopyActor& acCopy, bool aDelete) noexcept override;
    void ActorSpeakSound(const CopyActor& acCopy, const std::string& acFilename) noexcept override;
    void ActorStopCurrentDialogue(const CopyActor& acCopy) noexcept override;
    void ActorShowSubtitle(const CopyActor& acCopy, const std::string& acText, uint32_t aTopicInfoFormId, bool aForce) noexcept override;
    void SetActorIgnoreFriendlyHit(const CopyActor& acCopy, bool aIgnore) noexcept override;
    void SetActorNotOnStealthMeter(const CopyActor& acCopy, bool aNotShown) noexcept override;
    void SetActorPlayerFaction(const CopyActor& acCopy) noexcept override;
    void SetActorCommandingActor(const CopyActor& acCopy, uint32_t aCommanderFormId) noexcept override;
    uint32_t GetActorCommandingActorFormId(uint32_t aFormId) const noexcept override;
    ActorAiFields GetActorAiFields(uint32_t aFormId) const noexcept override;
    void TakeTrapHit(const OwnedActor& acOwn, uint32_t aTrapFormId, const Payloads::TrapHit& acHit) noexcept override;
    void StaggerActor(const OwnedActor& acOwn, float aMagnitude, uint32_t aHitterId) noexcept override;
    Perks GetPlayerPerks() const noexcept override;
    void SetCopyPerks(const CopyActor& acCopy, const Perks& acPerks) noexcept override;
    void SetCopyAiFields(const CopyActor& acCopy, const ActorAiFields& acFields) noexcept override;
    void SetCopyCombat(const CopyActor& acCopy, const CopyCombatFields& acFields) noexcept override;
    CombatGroupRead GetCombatGroup(uint32_t aFormId) const noexcept override;
    std::string SaveActorGraphState(uint32_t aFormId) const noexcept override;
    bool LoadActorGraphState(const CopyActor& acCopy, const std::string& acState) noexcept override;
    ActionEvent GetActorLatestAnimation(uint32_t aFormId) const noexcept override;
    void ActorFixVampireLordModel(const CopyActor& acCopy) noexcept override;
    void ActorPutOnMount(const CopyActor& acRider, uint32_t aMountFormId) noexcept override;
    void ActorEndRide(const CopyActor& acRider) noexcept override;
    void ActorSeatOnMount(const CopyActor& acRider, uint32_t aMountFormId) noexcept override;
    [[nodiscard]] uint32_t GetActorMount(uint32_t aRiderFormId) const noexcept override;
    void ActorHoldMount(uint32_t aRiderFormId, uint32_t aMountFormId) noexcept override;
    void ActorEndMountPair(uint32_t aMountFormId) noexcept override;
    [[nodiscard]] uint8_t GetActorSitState(uint32_t aFormId) const noexcept override;
    void ActorFinishDismount(const CopyActor& acRider) noexcept override;
    uint32_t GetActorParentCellFormId(uint32_t aFormId) const noexcept override;
    uint32_t GetActorWorldSpaceFormId(uint32_t aFormId) const noexcept override;
    bool IsActorCellAttached(uint32_t aFormId) const noexcept override;
    uint32_t SpawnActorFromNpc(uint32_t aNpcFormId) noexcept override;
    uint32_t CreateCustomActor(const std::string& acAppearance, uint32_t aChangeFlags, float aWeight) noexcept override;
    bool ApplyActorLooks(const CopyActor& acCopy, const std::string& acAppearance, uint32_t aChangeFlags, float aWeight) noexcept override;
    uint32_t SerializeActorNpc(uint32_t aFormId, std::string& aBuffer) noexcept override;
    void MarkActorNpcChanged(const OwnedActor& acOwned, uint32_t aFlags) noexcept override;
    uint32_t GetActorNpcTemplateBaseFormId(uint32_t aFormId) const noexcept override;
    bool IsActorNpcTemporary(uint32_t aFormId) const noexcept override;
    bool IsActorLeveled(uint32_t aFormId) const noexcept override;
    bool RelevelActor(const CopyActor& acCopy, uint32_t aPickId) noexcept override;
    Tints GetActorFaceTints(uint32_t aFormId) const noexcept override;
    void SetupActorFaceGen(uint32_t aFormId) noexcept override;
    bool IsActorFacePainted(uint32_t aFormId) const noexcept override;
    bool PaintActorFace(uint32_t aFormId, const Tints& acTints) noexcept override;
    std::vector<uint32_t> GetEffectsDrawnOn(uint32_t aFormId) const noexcept override;
    bool EffectHasHitVisuals(uint32_t aEffectFormId) const noexcept override;
    bool PlayEffectHitVisuals(const CopyActor& acCopy, uint32_t aEffectFormId) noexcept override;
    void StopEffectHitVisuals(uint32_t aFormId, uint32_t aEffectFormId) noexcept override;
    void SetCopyEffects(const CopyActor& acCopy, std::vector<OwnerEffects::Held> aHeld) noexcept override;
    bool IsPlayingEffectHitVisuals(uint32_t aFormId, uint32_t aEffectFormId) const noexcept override;
    bool FlashEffectHitVisuals(const CopyActor& acCopy, uint32_t aEffectFormId) noexcept override;

    // -----------------------------------------------------------------
    // IFormBridge
    // -----------------------------------------------------------------
    bool FormExists(uint32_t aFormId) const noexcept override;
    uint8_t GetFormType(uint32_t aFormId) const noexcept override;
    bool IsTwoHandedWeapon(uint32_t aFormId) const noexcept override;
    std::string GetFormName(uint32_t aFormId) const noexcept override;
    float GetGlobalValue(uint32_t aFormId) const noexcept override;
    void SetGlobalValue(uint32_t aFormId, float aValue) noexcept override;
    uint32_t LookupCellByCoords(uint32_t aWorldSpaceFormId, int32_t aX, int32_t aY) const noexcept override;
    std::vector<ModEntry> GetLoadedMods() const noexcept override;
    bool IsConcentrationSpell(uint32_t aFormId) const noexcept override;
    bool IsHealingSpell(uint32_t aFormId) const noexcept override;
    bool IsBuffSpell(uint32_t aFormId) const noexcept override;
    bool IsWardSpell(uint32_t aFormId) const noexcept override;
    bool IsInvisibilitySpell(uint32_t aFormId) const noexcept override;
    bool IsMagicItem(uint32_t aFormId) const noexcept override;
    bool IsBoundWeaponSpell(uint32_t aFormId) const noexcept override;
    void AddMagicTargetEffect(const OwnedActor& acTarget, uint32_t aCasterFormId,
                               uint32_t aSpellFormId, uint32_t aEffectFormId,
                               float aMagnitude, bool aIsDualCasting,
                               bool aApplyHealPerkBonus, bool aApplyStaminaPerkBonus) noexcept override;
    // --- Object operations ---
    bool ObjectHasLock(uint32_t aObjectFormId) const noexcept override;
    bool ObjectIsLocked(uint32_t aObjectFormId) const noexcept override;
    uint8_t GetObjectLockLevel(uint32_t aObjectFormId) const noexcept override;
    bool SetObjectLock(uint32_t aObjectFormId, bool aLocked, uint8_t aLockLevel) noexcept override;
    uint8_t GetObjectOpenState(uint32_t aObjectFormId) const noexcept override;
    bool PoseObjectOpenState(uint32_t aObjectFormId) noexcept override;
    bool IsObjectBaseFormType(uint32_t aObjectFormId, uint8_t aFormType) const noexcept override;
    bool IsLoadDoor(uint32_t aObjectFormId) const noexcept override;
    Inventory GetObjectInventory(uint32_t aObjectFormId) const noexcept override;
    // --- Projectile launch ---
    void LaunchProjectile(uint32_t aShooterFormId, uint32_t aCellFormId,
                           float aOriginX, float aOriginY, float aOriginZ,
                           uint32_t aProjectileBaseId, uint32_t aWeaponId, uint32_t aAmmoId,
                           uint32_t aSpellId, uint32_t aCastingSource,
                           float aZAngle, float aXAngle, float aYAngle,
                           int32_t aArea, float aPower, float aScale,
                           bool aAlwaysHit, bool aNoDamageOutsideCombat, bool aAutoAim,
                           bool aDeferInit, bool aForceConeOfFire,
                           bool aUnkBool1, bool aUnkBool2) noexcept override;
    // --- Actor inventory / equipment helpers ---
    Inventory GetActorEquipment(uint32_t aActorFormId) const noexcept override;
    void ActorDropOrPickUpObject(uint32_t aActorFormId, const Inventory::Entry& aItem) noexcept override;
    int32_t TagStackInPlace(uint32_t aObjectFormId, uint32_t aItemFormId, const std::string& acName, int32_t aCount) noexcept override;
    void ObjectAddOrRemoveItem(uint32_t aObjectFormId, const Inventory::Entry& aItem) noexcept override;
    void SetCopyItemCount(const CopyActor& acCopy, const GameId& acItem, int32_t aCount, const std::vector<Inventory::Entry>& acStacks) noexcept override;
    bool ActorIsWearingBodyPiece(uint32_t aActorFormId) const noexcept override;
    bool ActorShouldWearBodyPiece(uint32_t aActorFormId) const noexcept override;
    void ActorResetInventory(const OwnedActor& acActor, bool aBroadcast) noexcept override;
    void ActorEquipShout(const CopyActor& acCopy, uint32_t aShoutFormId) noexcept override;
    void ActorUnequipShout(const CopyActor& acCopy, uint32_t aShoutFormId) noexcept override;
    void ActorResetEquipment(const CopyActor& acCopy, const MagicEquipment& acMagic) noexcept override;
    void ActorEquipItem(const CopyActor& acCopy, uint32_t aItemFormId, uint32_t aEquipSlotFormId, int32_t aCount) noexcept override;
    void ActorWearStack(const OwnedActor& acActor, const Inventory::Entry& acStack) noexcept override;
    void ActorUnequipItem(const CopyActor& acCopy, uint32_t aItemFormId, uint32_t aEquipSlotFormId, int32_t aCount) noexcept override;

    // -----------------------------------------------------------------
    // IPlayerBridge
    // -----------------------------------------------------------------
    bool OpenFollowerInventory(uint32_t aNpcFormId) noexcept override;
    uint32_t GetPlayerFormId() const noexcept override;
    uint32_t GetPlayerBaseNpcFormId() const noexcept override;
    void GetPlayerPosition(float& aX, float& aY, float& aZ) const noexcept override;
    uint32_t GetPlayerParentCellId() const noexcept override;
    uint32_t GetPlayerWorldSpaceId() const noexcept override;
    void SetPlayerWaypoint(float aX, float aY, float aZ, uint32_t aWorldSpaceFormId) noexcept override;
    void RemovePlayerWaypoint() noexcept override;
    void SetPartyMarkers(const PartyMarkerSet& acMarkers) noexcept override;
    bool IsPlayerAlive() const noexcept override;
    bool IsPlayerMounted() const noexcept override;
    bool IsPlayerGettingOnOffMount() const noexcept override;
    bool PlayerEndsMountPair() noexcept override;
    void PlayerStopRiding() noexcept override;
    bool PlayerSitOnMountQuick(const CopyActor& acMount) noexcept override;
    void PlayerTakeReins(const OwnedActor& acMount) noexcept override;
    void HoldPlayerDeathReload(bool aHold) noexcept override;
    void RevivePlayer() noexcept override;
    void EndPlayerRagdoll() noexcept override;
    bool PlacePlayerBeside(const glm::vec3& acAnchor, uint32_t aSlot) noexcept override;
    void SetSpectatorTarget(const CopyActor& acTarget) noexcept override;
    void ClearSpectatorTarget() noexcept override;
    void KeepSpectatorView() noexcept override;
    void HoldDeathControls(bool aHold) noexcept override;
    bool IsScriptCameraHeld() const noexcept override;
    uint32_t GetDifficulty() const noexcept override;
    void SetDifficulty(uint32_t aDifficulty) noexcept override;
    float GetGreetDistance() const noexcept override;
    void SetGreetDistance(float aDistance) noexcept override;
    uint16_t GetPlayerLevel() const noexcept override;
    float GetPlayerActorValue(int32_t aIndex) const noexcept override;
    void EquipSpell(uint32_t aSpellFormId, uint32_t aSlot) noexcept override;
    void EquipShout(uint32_t aShoutFormId) noexcept override;
    uint32_t GetPlayerRaceFormId() const noexcept override;
    bool IsPlayerLoaded() const noexcept override;
    bool ConsumeTeleported() noexcept override;
    float GetPlayerHeading() const noexcept override;
    void SetPlayerHeading(float aHeading) noexcept override;
    void SetPassThrough(const std::vector<uint32_t>& acActorFormIds) noexcept override;
    void StopTeleportEvents() noexcept override;
    void ShowHudMessage(const std::string& aMessage) noexcept override;
    void ShowItemChangeMessage(uint32_t aItemFormId, int32_t aCount) noexcept override;
    void ShowEnemyHealth(const CopyActor& acActor) noexcept override;
    Tints GetPlayerFaceTints() const noexcept override;
    uint32_t GetPlayerParentCellFormId() const noexcept override;

    // -----------------------------------------------------------------
    // IWorldBridge
    // -----------------------------------------------------------------
    uint32_t GetCurrentWeatherId() const noexcept override;
    float GetGameTimeHours() const noexcept override;
    void SetSharedTimeScale(float aMultiplier) noexcept override;
    float GetGameTimeScale() const noexcept override;
    float GetRealFrameSeconds() const noexcept override;
    TimeModel GetGameTime() const noexcept override;
    float GetGameYear() const noexcept override;
    float GetGameMonth() const noexcept override;
    float GetGameDay() const noexcept override;

};
