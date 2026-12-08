#pragma once

#include <combat/ActorUpkeep.h>
#include <ActorTokens.h>
#include <Events.h>
#include <TESObjectREFR.h>

#include <Magic/MagicTarget.h>
#include <Forms/TESActorBase.h>
#include <Misc/ActorState.h>
#include <Misc/IPostAnimationChannelUpdateFunctor.h>
#include <Forms/MagicItem.h>
#include <Magic/ActorMagicCaster.h>

#include <Structs/Inventory.h>
#include <Structs/Factions.h>
#include <Structs/ActorValues.h>
#include <Structs/ActionEvent.h>
#include <Structs/MagicEquipment.h>

struct TESNPC;
struct TESRace;
struct ExActor;
struct ExPlayerCharacter;
struct ActorExtension;
struct RefrInteraction;
struct AIProcess;
struct CombatController;
struct TESIdleForm;
struct SpellItem;
struct BGSPerk;
struct TESShout;

struct Actor : TESObjectREFR
{
    static constexpr FormType Type = FormType::Character;

    // Allocs and calls constructor
    static GamePtr<Actor> New() noexcept;
    // Places a brand new actor in the world
    static GamePtr<Actor> Create(TESNPC* apBaseForm) noexcept;

    virtual void sub_9C();
    virtual void sub_9D();
    virtual void sub_9E();
    virtual void sub_9F();
    virtual void sub_A0();
    virtual void UnequipObject(void* apUnk1, TESBoundObject* apObject, int32_t aUnk2, void* aUnk3);
    virtual void sub_A2();
    virtual void sub_A3();
    virtual void sub_A4();
    virtual void sub_A5();
    virtual void SetWeaponDrawn(bool aDraw);
    virtual void sub_A7();
    virtual void sub_A8();
    virtual void SetPosition(const NiPoint3& acPoint, bool aSyncHavok = true);
    virtual void sub_AA();
    virtual void Resurrect(bool aResetInventory);
    virtual bool PutActorOnMountQuick(); // AC (CommonLibSSE-NG; 38699): a linked rider seated at once (38704 resume)
    virtual void sub_AD();
    virtual void sub_AE();
    virtual void sub_AF();
    virtual void sub_B0();
    virtual void sub_B1();
    virtual void sub_B2();
    virtual void sub_B3();
    virtual void sub_B4();
    virtual void sub_B5();
    virtual void sub_B6();
    virtual void sub_B7();
    virtual void sub_B8();
    virtual void sub_B9();
    virtual void sub_BA();
    virtual void PayFine(TESFaction* apFaction, bool aGoToJail, bool aRemoveStolenItems);
    virtual void sub_BC();
    virtual void sub_BD();
    virtual void sub_BE();
    virtual void sub_BF();
    virtual void sub_C0();
    virtual void sub_C1();
    // C2 (CommonLibSSE-NG GetEyeVector; Actor 37479, PlayerCharacter 40505): a melee swing's cast starts here.
    virtual void GetEyeVector(NiPoint3& aOrigin, NiPoint3& aDirection, bool aIncludeCameraOffset);
    virtual void SetRefraction(bool aEnable, float aRefraction);
    virtual void sub_C4();
    virtual void sub_C5();
    virtual void sub_C6();
    virtual void sub_C7();
    // C8 (CommonLibSSE-NG Move, 37507): Havok's character step by a translation in its own frame (x right, y forward).
    virtual struct bhkCharacterController* Move(float aDelta, const NiPoint3& acLocalTranslation);
    virtual void sub_C9();
    virtual void sub_CA();
    virtual void sub_CB();
    virtual void sub_CC();
    virtual void AttachArrow();
    virtual void sub_CE();
    virtual bool AddShout(TESShout* apShout);         // CF (CommonLibSSE-NG): a player's, onto its base's spell list
    virtual void UnlockWord(TESForm* apWordOfPower); // D0: PlayerCharacter's 40630 sets the word's unlocked flag
    virtual void sub_D1();
    virtual bool sub_D2() const;
    virtual void sub_D3();
    virtual void sub_D4();
    virtual void sub_D5();
    virtual void sub_D6();
    virtual void sub_D7();
    virtual void sub_D8();
    virtual void sub_D9();
    virtual void sub_DA();
    virtual void sub_DB();
    virtual void sub_DC();
    virtual void sub_DD();
    virtual void sub_DE();
    virtual void PutCreatedPackage(struct TESPackage*, bool = false, bool = true, bool = true); // 14069BBF0
    virtual void UpdateAlpha();
    virtual void sub_E1();
    virtual void sub_E2();
    virtual void sub_E3();
    virtual void sub_E4();
    virtual void sub_E5();
    virtual void sub_E6();
    virtual void sub_E7();
    virtual void sub_E8();
    virtual void sub_E9();
    virtual void sub_EA();
    virtual void sub_EB();
    virtual void sub_EC();
    virtual void sub_ED();
    virtual void sub_EE();
    virtual void sub_EF();
    // these 4 are not virtual funcs in fallout 4
    virtual bool MoveToHigh();
    virtual bool MoveToLow();
    virtual bool MoveToMiddleLow();
    virtual bool MoveToMiddleHigh();
    virtual bool sub_F4();
    virtual void sub_F5();
    virtual void sub_F6();
    virtual void sub_F7();
    virtual void sub_F8();
    virtual void sub_F9();
    virtual void sub_FA();
    // CommonLibSSE-NG AddPerk/RemovePerk (0FB/0FC); the player's: PlayerCharacter 40681 (rank 0: one more), 40682 (queued).
    virtual void AddPerk(BGSPerk* apPerk, uint32_t aRank);
    virtual void RemovePerk(BGSPerk* apPerk);
    virtual void sub_FD();
    virtual void sub_FE();
    virtual void sub_FF();
    virtual void sub_100();
    virtual void ApplyPerksFromBase(); // CommonLibSSE-NG 0x101: its perks' abilities cast again
    virtual void sub_102();
    virtual void sub_103();
    virtual void HandleHealthDamage(Actor* apAttacker, float aDamage); // 38606
    virtual void sub_105();
    virtual void sub_106();
    virtual void sub_107();
    virtual void sub_108();
    virtual void InitializeMovementControllerNPC();
    virtual void sub_10A();
    virtual void sub_10B();
    virtual void sub_10C();
    virtual void sub_10D();
    virtual void KillImpl(Actor* apAttacker, float aDamage, bool aSendEvent, bool aRagdollInstant);
    virtual void DrinkPotion(TESBoundObject* apItem, ExtraDataList* apExtraDataList); // 90% sure about this
    virtual void sub_110();
    virtual void sub_111();
    virtual void sub_112();
    virtual void sub_113();
    virtual void sub_114();
    virtual bool sub_115();
    virtual bool sub_116();
    virtual void sub_117();
    virtual void sub_118();
    virtual void sub_119();
    virtual void sub_11A();
    virtual void sub_11B();
    virtual void sub_11C();
    virtual void sub_11D();
    virtual void sub_11E();
    virtual void sub_11F();
    virtual void sub_120();
    virtual void sub_121();
    virtual void sub_122();
    virtual void sub_123();
    virtual void sub_124();
    virtual void sub_125();
    virtual void sub_126();
    virtual void sub_127();

    // Real functions
    void DualCastSpell(TESObjectREFR* apDesiredTarget) noexcept;
    void InterruptCast(bool abRefund) noexcept;

    // Casting
    ActorExtension* GetExtension() noexcept;
    // A hook's question, answered by its side: Call::On(CopyRef, ...) or Call::On(OwnedRef, ...) (ActorTokens.h).
    template <class Call, class... Args> decltype(auto) Ask(Args&&... aArgs) noexcept
    {
        if (IsAskedAsCopy())
            return Call::On(CopyRef(this), std::forward<Args>(aArgs)...);
        return Call::On(OwnedRef(this), std::forward<Args>(aArgs)...);
    }
    ExActor* AsExActor() noexcept;
    ExPlayerCharacter* AsExPlayerCharacter() noexcept;

    Actor* GetCommandingActor() const noexcept;
    // in reality this is a BGSLocation
    TESForm* GetCurrentLocation();
    float GetActorValue(uint32_t aId) const noexcept;
    float GetActorPermanentValue(uint32_t aId) const noexcept;
    float GetActorValueModifier(ActorValueOwner::ForceMode aMode, uint32_t aId) const noexcept;
    float GetActorTemporaryValue(uint32_t aId) const noexcept;
    Inventory GetActorInventory() const noexcept;
    MagicEquipment GetMagicEquipment() const noexcept;
    Inventory GetEquipment() const noexcept;
    int32_t GetGoldAmount() const noexcept;
    uint16_t GetLevel() const noexcept;
    Factions GetFactions() const noexcept;
    [[nodiscard]] bool IsDead() const noexcept;
    // It lies in its ragdoll, dead or knocked down (Actor::IsInRagdollState 37491): the engine keeps it on the ragdoll.
    [[nodiscard]] bool LiesInRagdoll() const noexcept;
    [[nodiscard]] bool IsPlayerSummon() const noexcept;
    [[nodiscard]] bool IsInCombat() const noexcept;
    [[nodiscard]] Actor* GetCombatTarget() const noexcept;
    [[nodiscard]] bool HasPerk(uint32_t aPerkFormId) const noexcept;
    [[nodiscard]] uint8_t GetPerkRank(uint32_t aPerkFormId) const noexcept;
    [[nodiscard]] bool IsWearingBodyPiece() const noexcept;
    [[nodiscard]] bool ShouldWearBodyPiece() const noexcept;
    [[nodiscard]] bool IsVampireLord() const noexcept;
    // Actor::IsInRagdollState (37491).
    [[nodiscard]] bool IsInRagdollState() const noexcept;
    // Character 38619: in a deferred kill, as KillActorHandler tests it.
    [[nodiscard]] bool IsInDeferredKill() const noexcept;
    // Actor::GetCrimeFaction (37380): the faction its crimes go to, or null.
    [[nodiscard]] TESFaction* GetCrimeFaction() const noexcept;
    // Actor::GetFactionReaction (37666): 2 ally, 3 friend (CommonLibSSE-NG FIGHT_REACTION).
    [[nodiscard]] int32_t GetFactionReaction(Actor* apOther) const noexcept;
    // Actor::IsHostileToActor (37537).
    [[nodiscard]] bool IsHostileToActor(Actor* apOther) noexcept;
    // Actor::CanBeKilledBy (37229): a kill move's victim test.
    [[nodiscard]] bool CanBeKilledBy(Actor* apKiller) noexcept;
    // Actor::EngagingInCombat (38563).
    [[nodiscard]] bool EngagingInCombat() noexcept;
    // Actor::HasLineOfSight (53829).
    [[nodiscard]] bool HasLineOfSight(TESObjectREFR* apTarget, bool& aUnknown) noexcept;

    // Setters
    void SetLevelMod(uint32_t aLevel) noexcept;
    void SetActorValue(uint32_t aId, float aValue) noexcept;
    void ForceActorValue(ActorValueOwner::ForceMode aMode, uint32_t aId, float aValue) noexcept;
    // Health damage as the engine's hits take it, with the attacker for its death rules and kill credit.
    void DamageHealth(float aDamage, Actor* apAttacker) noexcept;
    void SetActorValues(const ActorValues& acActorValues) noexcept;
    void SetCommandingActor(BSPointerHandle<TESObjectREFR> aCommandingActor) noexcept;
    void SetFactions(const Factions& acFactions) noexcept;
    void SetFactionRank(const TESFaction* apFaction, int8_t aRank) noexcept;
    void ForcePosition(const NiPoint3& acPosition) noexcept;
    // Its capsule's collision (filter bit 0x8000 on layer 30, set by the engine in furniture: 40063); true without one.
    [[nodiscard]] bool CapsuleCollides() const noexcept;
    // Turns its capsule's collision off or on; false without a capsule.
    bool SetCapsuleCollision(bool aCollides) noexcept;
    // The collision layer its own 3D's bodies are on in the physics world, 0 when out of it: its AI puts them there,
    // keyframed on layer 33, as it sits or sleeps (40063).
    [[nodiscard]] uint8_t BodiesLayer() const noexcept;
    // Its own 3D's bodies on that layer in the world (its capsule's group) or out of it for 0, keyframed either way
    // (BodiesLayer::For's steps, queued as the engine queues them: 36922 to 36929). False: as wanted already, or no 3D.
    bool SetBodiesLayer(uint8_t aLayer, const Actor* apGroupOf = nullptr) noexcept;
    void SetWeaponDrawnEx(bool aDraw) noexcept;
    void ShowWeaponDrawn(bool aDrawn) noexcept;
    void InitiateDoNothingPackage() noexcept;
    // No longer a copy: its own do-nothing package ends, and it picks one of its own.
    void EndReleasedCopyPackage() noexcept;
    // A guest's own NPC, without AI or 3D until the host spawns its copy (GuestNpcs::Held).
    [[nodiscard]] bool IsHeldOnGuest() noexcept;
    // Load3D (19727), from the loader threads: true refuses it while held; false lets it load.
    [[nodiscard]] bool RefuseHeld3D() noexcept;
    // A load job of its ended (QueuedReference::Finish 13022): NpcHeldEvent if refused, then ApplyHeld3D.
    void FinishLoad3D() noexcept;
    // Its 3D as the held rule says: none while held (reloaded, so refused), queued once not after a refused load.
    void ApplyHeld3D() noexcept;
    // The package conditions and Papyrus see (37399): the running one, or for an engine-made one the form package
    // under it (ExtraPackage).
    [[nodiscard]] TESPackage* GetCurrentPackage() const noexcept;
    // A copy: holds its owner's package in its running slot, without a target; UpdateAI, which runs it, is cut.
    void PutOwnerPackage(TESPackage* apPackage) noexcept;
    // The scene it plays a part in, as this game runs it (Actor::GetCurrentScene 37247, not a copy's owner's).
    [[nodiscard]] struct BGSScene* GetOwnCurrentScene() const noexcept;
    // Actor::GetCurrentScene (37247) through its hook: a copy answers its owner's.
    [[nodiscard]] BGSScene* GetCurrentScene() const noexcept;
    // Actor::GetCombatState (38556): 0 none, 1 fighting, 2 searching (its group's search state).
    [[nodiscard]] uint8_t GetCombatState() const noexcept;
    void SetActorInventory(const Inventory& acInventory) noexcept;
    void SetMagicEquipment(const MagicEquipment& acEquipment) noexcept;
    // Its own flag and its base's.
    void SetEssentialEx(bool aSet) noexcept;
    // A player's copy: in the player's faction (0xDB1), as the player's allies take the player.
    void JoinPlayerFaction() noexcept;
    // Its abilities and worn enchantments cast again (CommonLibSSE-NG CastPermanentMagic, 38753).
    void CastPermanentMagic(bool aWornItemEnchantments, bool aBaseSpells, bool aRaceSpells, bool aEveryActorAbility) noexcept;
    // Its 3D rebuilt from its reference (CommonLibSSE-NG DoReset3D, 40255).
    void DoReset3D(bool aUpdateWeight) noexcept;

    // Actions
    void UnEquipAll() noexcept;
    void RemoveFromAllFactions() noexcept;
    void QueueUpdate() noexcept;
    // On its mount at once, with no package or animation, as InitiateMountPackage links a low-process rider. For a
    // copy, which runs no AI: its owner's actions play the rest, the replayed getting off unlinking it too.
    bool PutOnMount(Actor* apMount) noexcept;
    // Off its mount with no Dismount, as jail and PayFine do (StopRidingQuick 38705, mode 2): the exit clip, else at once.
    bool StopRidingQuick() noexcept;
    // Off its mount at once, no exit clip, as MountInteraction 40352 does when the exit pair is refused: sit state 0
    // (AIProcess::SetSitSleepState 39912), then FinishDismount (38696: beside the mount, flags cleared, Detach).
    void EndRideNow() noexcept;
    // Off its mount as a get-off clip ends (Actor::FinishDismount 38696: beside the mount, Detach), its sit state left.
    void FinishDismount() noexcept;
    // Onto a mount another rider holds: linked (unless already), then seated as a get-on's clip ends (sit state 3, then
    // Actor::OnInteractionSeated 41533, as PairedStopHandler 42868).
    void SeatOnMount(Actor* apMount) noexcept;
    // Actor::OnInteractionSeated (41533): what a get-on's end runs once seated.
    void OnInteractionSeated() noexcept;
    // Linked and seated at once by the engine's quick get-on (HorseEnterInstant, no paired clip), a ridden mount too.
    bool SitOnMountQuick(Actor* apMount) noexcept;
    // The furniture it sits or sleeps in: Character::GetOccupiedFurniture (38708), not a mount; null while standing.
    [[nodiscard]] TESObjectREFR* GetSeatFurniture() const noexcept;
    // A copy: that furniture's graphs get its graphs' events, as 39912 links an owner's (AddDependent 63364, the last
    // one unlinked by RemoveDependent 63366); null unlinks (docs/re/systems/furniture-graphs.md).
    void LinkFurnitureGraphs(TESObjectREFR* apFurniture) noexcept;
    // Its own ExtraInteraction's link (a rider's to its mount), else null.
    [[nodiscard]] RefrInteraction* GetOwnInteraction() const noexcept;
    // The mount it rides, driver or passenger: its own link's target while it is the link's rider (a mount's slot holds
    // its rider's link too), else null.
    [[nodiscard]] TESObjectREFR* GetRiddenMount() const noexcept;
    // On a mount: its one slot (ExtraDataList::SetInteractionData 12074, which adds only to an empty one) set to
    // the rider's link; aReplace empties it first.
    void HoldRider(Actor* apRider, bool aReplace) noexcept;
    // Actor::EvaluatePackage (37401): the package chosen again now.
    void EvaluatePackageNow(bool aResetAI = false) noexcept;
    // A mount's half of a pair (MountBehavior DismountSynced, HorseBehavior.hkx) ends on PairEnd, which only the
    // pair's instance sends (BGSSynchronizedAnimationInstance::Deactivate 32797): none where the horse changed hands.
    void EndMountPair() noexcept;
    void GenerateMagicCasters() noexcept;
    // Its power cooldowns emptied (38825, as Actor::Revert does), and one added unless that power has one (38738).
    void ClearPowerCooldowns() noexcept;
    void SetPowerCooldown(SpellItem* apPower, float aSeconds) noexcept;
    // Its active effects (MagicTarget::GetActiveEffectList, 38795), null without a process.
    [[nodiscard]] GameList<ActiveEffect>* GetActiveEffects() noexcept;
    void Reset() noexcept;
    void Kill() noexcept;
    // The engine keeps the actor alive whatever its health until EndDeferredKill (papyrus StartDeferredKill).
    void StartDeferredKill() noexcept;
    void EndDeferredKill() noexcept;
    // Taken by this game for a claimed kill move: the copy's scripted deferred kill kept (its clip's KillActor only counts,
    // 37896), its pose held from there; or released: the hold ended, its counted kills dropped (40036 would queue one).
    void HoldKill(bool aHold) noexcept;
    // A kill counted under the deferred kill (DeferKill 38617: KillActor 42838 or KillMoveEnd 38614's QueueKill).
    [[nodiscard]] bool KillCounted() const noexcept;
    [[nodiscard]] bool KillQueued() const noexcept; // QueueKill 37316's task has not run yet (MiddleHigh +0x331)
    // Dies now, credited to apKiller: the hold ended, then KillImpl.
    void KillBy(Actor* apKiller) noexcept;
    // The action again with no target and no events, as PlayerControls' second try (42350) after a refused pair:
    // the idle tree picks a plain swing.
    bool PerformPlainly(BGSAction* apAction) noexcept;
    // A kill move's victim: the kill move kills it (KillActorHandler 42838, crediting its partner).
    [[nodiscard]] bool IsHeldByKillMove() const noexcept;
    [[nodiscard]] bool IsInKillMove() const noexcept;
    // What the KillMoveEnd event does (KillMoveEndHandler 42871).
    void EndKillMove() noexcept;
    // Character::EnterKillMove (38613): the kill move flag, a deferred kill, its killer (none for the attacker).
    void EnterKillMove(Actor* apKiller) noexcept;
    // Ends every pair it is in, as the engine does when its graphs change: its clips stop on both halves.
    void EndPairs() noexcept;
    // A participant of a running pair (BGSSynchronizedAnimationManager::IsInInstance 32808): from before its half's event.
    [[nodiscard]] bool InPair() const noexcept;
    [[nodiscard]] bool InPairClip() noexcept;
    void StopPairClip() noexcept;
    // A copy on its owner's stream dies with its owner: KillImpl's effects (37896: life state, death items, its
    // drops), its own death action refused as any action of a copy's: the death's clip is its stream's.
    void KillBesideGraph(const ActionEvent& acAction) noexcept;
    // A copy's kill as its owner's went: KillImpl performs the owner's death action (true if taken).
    bool KillWithDeathAction(const ActionEvent& acAction) noexcept;
    void Respawn() noexcept;
    // A copy's half of Character::FinishReanimate (38820), which needs a reanimator a copy lacks: life state 4 by
    // Actor::SetReanimated (37490), the get-up flag cleared. docs/re/systems/reanimate.md
    void Reanimate() noexcept;
    void DropObject(TESBoundObject* apObject, ExtraDataList* apExtraData, int32_t aCount, NiPoint3* apLocation, NiPoint3* apRotation) noexcept;
    void DropOrPickUpObject(const Inventory::Entry& arEntry, NiPoint3* apLocation, NiPoint3* apRotation) noexcept;
    void SpeakSound(const char* pFile);
    void FixVampireLordModel() noexcept;
    bool RemoveSpell(MagicItem* apSpell) noexcept;
    // Actor::AddSpell (38716): false when it already has it.
    bool AddSpell(SpellItem* apSpell) noexcept;
    // Actor::SwitchRace (37925): its race and 3D, as the engine's race change does.
    void SwitchRace(TESRace* apRace, bool aPlayer) noexcept;

    enum ActorFlags : uint32_t
    {
        IS_A_MOUNT = 1 << 1,
        MOUNT_POINT_CLEAR = 1 << 2,    // the rider fits at the dismount point (UpdateMovement 37350); else a get-off
                                       // takes the mount's ClearMountPosition package (37864, 37907)
        GETTING_ON_OFF_MOUNT = 1 << 3, // from InitiateMountPackage or Dismount until MountDismountEndHandler (42881)
        SHOULD_ANIM_GRAPH_UPDATE = 1 << 8, // its graph runs (holder vfunc 0x0E, 37985); KillImpl clears it
        ANGRY_WITH_PLAYER = 1 << 11,       // kAngryWithPlayer: Actor__SetAngryWithPlayer (37463), read by ShouldAttack (37534)
        CAN_SPEAK = 1 << 13,               // cleared for the dead (Character::UpdateAI 37347)
        IS_COMMANDED_ACTOR = 1 << 16,
        IS_ESSENTIAL = 1 << 18,
    };

    bool IsMount() const noexcept { return flags2 & ActorFlags::IS_A_MOUNT; }

    bool IsEssential() const noexcept { return flags2 & ActorFlags::IS_ESSENTIAL; }
    void SetEssential(bool aSetEssential) noexcept
    {
        if (aSetEssential)
            flags2 |= ActorFlags::IS_ESSENTIAL;
        else
            flags2 &= ~ActorFlags::IS_ESSENTIAL;
    }

    bool IsCommandedActor() const noexcept { return flags2 & ActorFlags::IS_COMMANDED_ACTOR; }
    bool IsAngryWithPlayer() const noexcept { return flags2 & ActorFlags::ANGRY_WITH_PLAYER; }

public:
    enum ChangeFlags : uint32_t
    {
        CHANGE_ACTOR_LIFESTATE = 1 << 10,
        CHANGE_ACTOR_EXTRA_PACKAGE_DATA = 1 << 11,
        CHANGE_ACTOR_EXTRA_MERCHANT_CONTAINER = 1 << 12,
        CHANGE_ACTOR_EXTRA_DISMEMBERED_LIMBS = 1 << 17,
        CHANGE_ACTOR_LEVELED_ACTOR = 1 << 18,
        CHANGE_ACTOR_DISPOSITION_MODIFIERS = 1 << 19,
        CHANGE_ACTOR_TEMP_MODIFIERS = 1 << 20,
        CHANGE_ACTOR_DAMAGE_MODIFIERS = 1 << 21,
        CHANGE_ACTOR_OVERRIDE_MODIFIERS = 1 << 22,
        CHANGE_ACTOR_PERMANENT_MODIFIERS = 1 << 23,
    };

    struct ActorValueModifiers
    {
        float permanentModifier;
        float temporaryModifier;
        float damageModifier;
    };

    // A power's cooldown (Actor+0x188): real seconds left, counted down and freed by 38824 (docs/re/systems/player-save-state.md).
    struct SpellItemEntry
    {
        SpellItem* pItem;
        float seconds;
        SpellItemEntry* pNext;
    };

    MagicTarget magicTarget;
    ActorValueOwner actorValueOwner;
    ActorState actorState;
    BSTEventSink<void*> tdEvent;
    BSTEventSink<void*> cmfEvent;
    IPostAnimationChannelUpdateFunctor unk78;
    uint32_t flags1; // CommonLib boolBits
    // flags1: the engine updates the actor this frame (CommonLib BOOL_BITS::kProcessMe).
    static constexpr uint32_t kProcessMe = 1u << 1;
    // flags1: a follower of the player (CommonLib BOOL_BITS::kPlayerTeammate): off its eye (41408).
    static constexpr uint32_t kPlayerTeammate = 1u << 26;
    float headTrackingUpdateDelay;
    uint32_t unk84;
    AIProcess* currentProcess;
    uint32_t dialogueHandle;
    uint32_t combatHandle;
    uint32_t killerHandle;
    uint32_t unk98;
    float fVoiceTimer; // seconds left of the voice line (CommonLib voiceTimer)
    float fUnderWaterTimer; // seconds the head has been under water (CommonLib underWaterTimer)
    int32_t iThiefCrimeStamp;
    int32_t iActionValue;  // the noise its actions make, a detection's sound term (SetActionValue 37711, read by 37774)
    float fTimerOnAction;  // seconds the noise lasts (fActorAlertSoundTimer); 0 clears it (0x14075FA50)
    uint32_t unk124;
    uint32_t unkB4[5];
    void* pad138[2];
    struct IMovementDrivenControl* movementDrivenControl; // MovementControllerNPC
    uint32_t unk0D4;
    CombatController* pCombatController;
    void* unkDC;
    uint32_t unkE0;
    uint32_t unkE4;
    uint32_t unkE8;
    uint32_t unkEC;
    uint32_t unk178;               // F0
    uint32_t unk17C;               // F4
    SpellItemEntry* powerCooldowns; // 188 (Actor::SetPowerCooldown 38738)
    BSTSmallArray<SpellItem> addedSpells; // spells added to this actor (AddSpell)
    ActorMagicCaster* casters[4];
    MagicItem* magicItems[4];
    TESForm* equippedShout;
    uint32_t someRefrHandle;
    TESRace* race;
    float weight; // set to -1.0 by extra container changes data ctor, asuming it's the weight
    uint32_t flags2; // CommonLib boolFlags
    // flags2: run the animation graph update even while the actor is off-screen (CommonLib
    // BOOL_FLAGS::kForceAnimGraphUpdate; read by Actor::ModifyAnimationUpdateData, 38054).
    static constexpr uint32_t kForceAnimGraphUpdate = 1u << 29;
    // flags2: the head is under water (CommonLib BOOL_FLAGS::kUnderwater; set by Actor::Update, 37348).
    static constexpr uint32_t kUnderwater = 1u << 31;
    // flags2: never counted on the player's stealth eye (CommonLib BOOL_FLAGS::kDoNotShowOnStealthMeter; read by
    // 41408, written by Actor::SetNotShowOnStealthMeter 37722, Papyrus 54969).
    static constexpr uint32_t kDoNotShowOnStealthMeter = 1u << 26;
    void SetNotShowOnStealthMeter(bool aNotShow) noexcept
    {
        flags2 = aNotShow ? flags2 | kDoNotShowOnStealthMeter : flags2 & ~kDoNotShowOnStealthMeter;
    }
    void* unk200[4];
    struct BGSDialogueBranch* dialogueBranch;
    ActorValueModifiers healthModifiers;
    ActorValueModifiers staminaModifiers;
    ActorValueModifiers magickaModifiers;
    ActorValueModifiers voiceModifiers;
    float fLastUpdate;
    uint32_t iLastSeenTime;
    void* actorWeightData;
    float fArmorRating;
    float fArmorBaseFactorSum;
    // Voice line state (CommonLib soundCallBackSet): 3 queued, -1 playing, 1/2 ended.
    int8_t soundCallBackSet;
    uint8_t unk195;
    // Character vfunc 0xC5 (40292) reads it, 0xC4 (40295) sets it: AIProcess::KnockExplosion (39895) knocks the
    // actor into its ragdoll only with it, else pushes its controller.
    uint8_t knockRagdolls;
    uint8_t flag197;

    uint32_t cullingState; // CommonLib ACTOR_RUNTIME_DATA::unk274; Precision's HighActorCuller hook
    uint8_t pad198[4];
    BSRecursiveLock actorLock;
    uint8_t padActorEnd[0x2B0 - 0x284];

private:
    [[nodiscard]] bool IsAskedAsCopy() noexcept; // Ask's read of the copy flag
};

static_assert(offsetof(Actor, currentProcess) == 0xF8);
static_assert(offsetof(Actor, tdEvent) == 0xD0); // BSTEventSink<BSTransformDeltaEvent> (CommonLib-NG)
static_assert(offsetof(Actor, combatHandle) == 0x104); // currentCombatTarget, what GetCombatTarget reads (54680, 22318)
static_assert(offsetof(Actor, killerHandle) == 0x108); // a kill move's killer, written by EnterKillMove (38613)
static_assert(offsetof(Actor, flags1) == 0xE8);
static_assert(offsetof(Actor, actorValueOwner) == 0xB8);
static_assert(offsetof(Actor, actorState) == 0xC0);
static_assert(offsetof(Actor, flags2) == 0x204);
static_assert(offsetof(Actor, soundCallBackSet) == 0x278);
static_assert(offsetof(Actor, knockRagdolls) == 0x27A);
static_assert(offsetof(Actor, cullingState) == 0x27C);
static_assert(offsetof(Actor, iLastSeenTime) == 0x264);
static_assert(offsetof(Actor, fVoiceTimer) == 0x110);
static_assert(offsetof(Actor, fUnderWaterTimer) == 0x114);
static_assert(offsetof(Actor, iActionValue) == 0x11C); // CommonLib actionValue
static_assert(offsetof(Actor, fTimerOnAction) == 0x120);
static_assert(offsetof(Actor, unk84) == 0xF0);
static_assert(offsetof(Actor, unk17C) == 0x184);
static_assert(offsetof(Actor, movementDrivenControl) == 0x150); // MovementControllerNPC (CommonLib movementController)
static_assert(offsetof(Actor, pCombatController) == 0x160);
static_assert(offsetof(Actor, magicItems) == 0x1C8);
static_assert(offsetof(Actor, equippedShout) == 0x1E8);
static_assert(offsetof(Actor, addedSpells) == 0x190);
static_assert(offsetof(Actor, race) == 0x1F8);
static_assert(offsetof(Actor, actorLock) == 0x284);
static_assert(sizeof(Actor) == 0x2B8);
static_assert(sizeof(Actor::SpellItemEntry) == 0x18);

// The engine's "angry with the player" exists only for its own player. For a remote player, an
// actor pushed past its friendly-hit tolerance is marked angry with that player's character here,
// and Actor::IsHostileToActor reports it hostile (see HookIsHostileToActor).
void MarkAngryWithRemotePlayer(const Actor* apActor, const Actor* apRemotePlayer) noexcept;
