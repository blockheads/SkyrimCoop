#pragma once

#include <NoCopyMove.h>

#include <cstdint>
#include <string>
#include <vector>

#include <core/ActorProof.h>
#include <Structs/Inventory.h>

/// TESForm lookups and typed Cast<> operations.
/// No SKSE types in any signature — all IDs use uint32_t.
class IFormBridge
{
public:
    /// Flat mod descriptor returned by GetLoadedMods().
    struct ModEntry
    {
        uint16_t    Id{};       ///< Effective mod ID (lite or standard)
        bool        IsLite{};   ///< True if the mod is an ESL/lite plugin
        std::string Filename;   ///< Plugin filename (e.g. "Skyrim.esm")
    };

    virtual ~IFormBridge() = default;

    IFormBridge() = default;

    NO_COPY_MOVE(IFormBridge);

    // --- Generic form queries ---
    [[nodiscard]] virtual bool FormExists(uint32_t aFormId) const noexcept = 0;
    [[nodiscard]] virtual uint8_t GetFormType(uint32_t aFormId) const noexcept = 0;
    // A weapon whose equip slot covers both hands (BothHands: a bow, a greatsword).
    [[nodiscard]] virtual bool IsTwoHandedWeapon(uint32_t aFormId) const noexcept = 0;
    [[nodiscard]] virtual std::string GetFormName(uint32_t aFormId) const noexcept = 0;

    // --- TESGlobal ---
    [[nodiscard]] virtual float GetGlobalValue(uint32_t aFormId) const noexcept = 0;
    virtual void SetGlobalValue(uint32_t aFormId, float aValue) noexcept = 0;

    // --- Cell / world ---
    [[nodiscard]] virtual uint32_t LookupCellByCoords(uint32_t aWorldSpaceFormId, int32_t aX, int32_t aY) const noexcept = 0;

    /// Returns a flat list of all currently loaded mods (IsLoaded() == true).
    /// Used by TransportService to build the authentication mod list without touching ModManager directly.
    [[nodiscard]] virtual std::vector<ModEntry> GetLoadedMods() const noexcept = 0;

    [[nodiscard]] virtual bool IsConcentrationSpell(uint32_t aFormId) const noexcept = 0;
    [[nodiscard]] virtual bool IsHealingSpell(uint32_t aFormId) const noexcept = 0;
    [[nodiscard]] virtual bool IsBuffSpell(uint32_t aFormId) const noexcept = 0;
    [[nodiscard]] virtual bool IsWardSpell(uint32_t aFormId) const noexcept = 0;
    [[nodiscard]] virtual bool IsInvisibilitySpell(uint32_t aFormId) const noexcept = 0;
    [[nodiscard]] virtual bool IsBoundWeaponSpell(uint32_t aFormId) const noexcept = 0;
    [[nodiscard]] virtual bool IsMagicItem(uint32_t aFormId) const noexcept = 0;
    /// Apply a spell's effect on an actor as the engine adds any (MagicTarget::AddTarget 34526): its own add check
    /// (34525: the effect's conditions, resistance, invulnerability) decides whether it lands.
    virtual void AddMagicTargetEffect(const OwnedActor& acTarget, uint32_t aCasterFormId,
                                       uint32_t aSpellFormId, uint32_t aEffectFormId,
                                       float aMagnitude, bool aIsDualCasting,
                                       bool aApplyHealPerkBonus, bool aApplyStaminaPerkBonus) noexcept = 0;

    // --- Object (TESObjectREFR) operations ---
    /// Returns true if the object has a lock component.
    [[nodiscard]] virtual bool ObjectHasLock(uint32_t aObjectFormId) const noexcept = 0;
    /// Returns true if the object's lock is currently locked.
    [[nodiscard]] virtual bool ObjectIsLocked(uint32_t aObjectFormId) const noexcept = 0;
    /// Returns the lock level of the object (0 = no lock).
    [[nodiscard]] virtual uint8_t GetObjectLockLevel(uint32_t aObjectFormId) const noexcept = 0;
    /// Set the lock state on an object (creates lock if needed).
    virtual bool SetObjectLock(uint32_t aObjectFormId, bool aLocked, uint8_t aLockLevel) noexcept = 0;
    /// Returns the open state of an object (for door sync).
    [[nodiscard]] virtual uint8_t GetObjectOpenState(uint32_t aObjectFormId) const noexcept = 0;
    /// Puts a door's or container's lid at its open state at once, as a 3D load does. False while it is disabled or
    /// its 3D is not loaded; true once done, or for one that is gone or has no lid.
    virtual bool PoseObjectOpenState(uint32_t aObjectFormId) noexcept = 0;
    /// Returns true if the object's base form is of the specified FormType enum value.
    [[nodiscard]] virtual bool IsObjectBaseFormType(uint32_t aObjectFormId, uint8_t aFormType) const noexcept = 0;
    /// A door that leads to another cell.
    [[nodiscard]] virtual bool IsLoadDoor(uint32_t aObjectFormId) const noexcept = 0;
    /// Get the current inventory contents of an object (container).
    [[nodiscard]] virtual Inventory GetObjectInventory(uint32_t aObjectFormId) const noexcept = 0;

    // --- Projectile launch (for CombatService) ---
    /// Launch a projectile from a remote shooter.
    virtual void LaunchProjectile(uint32_t aShooterFormId, uint32_t aCellFormId,
                                   float aOriginX, float aOriginY, float aOriginZ,
                                   uint32_t aProjectileBaseId, uint32_t aWeaponId, uint32_t aAmmoId,
                                   uint32_t aSpellId, uint32_t aCastingSource,
                                   float aZAngle, float aXAngle, float aYAngle,
                                   int32_t aArea, float aPower, float aScale,
                                   bool aAlwaysHit, bool aNoDamageOutsideCombat, bool aAutoAim,
                                   bool aDeferInit, bool aForceConeOfFire,
                                   bool aUnkBool1, bool aUnkBool2) noexcept = 0;

    // --- Actor inventory / equipment helpers (for InventoryService) ---
    /// Get the full equipment (worn items) of an actor as an Inventory.
    [[nodiscard]] virtual Inventory GetActorEquipment(uint32_t aActorFormId) const noexcept = 0;
    /// Drop or pick up an item from an actor's inventory.
    virtual void ActorDropOrPickUpObject(uint32_t aActorFormId, const Inventory::Entry& aItem) noexcept = 0;
    /// Add or remove an item from an object/actor's inventory.
    // Names up to aCount of the item where they are (an alias's stack, else a worn or favorite one); how many it named.
    virtual int32_t TagStackInPlace(uint32_t aObjectFormId, uint32_t aItemFormId, const std::string& acName, int32_t aCount) noexcept = 0;
    virtual void ObjectAddOrRemoveItem(uint32_t aObjectFormId, const Inventory::Entry& aItem) noexcept = 0;
    // A copy carries aCount of the item, acStacks of them with their extra data (worn flags and charge aside), changed
    // only where they differ; nothing raised or equipped (InventoryService's items part).
    virtual void SetCopyItemCount(const CopyActor& acCopy, const GameId& acItem, int32_t aCount,
                                  const std::vector<Inventory::Entry>& acStacks) noexcept = 0;
    /// Returns true if the actor is wearing a body piece.
    [[nodiscard]] virtual bool ActorIsWearingBodyPiece(uint32_t aActorFormId) const noexcept = 0;
    /// Returns true if the actor should be wearing a body piece (NPC check).
    [[nodiscard]] virtual bool ActorShouldWearBodyPiece(uint32_t aActorFormId) const noexcept = 0;
    /// Reset an actor's inventory to defaults.
    virtual void ActorResetInventory(const OwnedActor& acActor, bool aBroadcast) noexcept = 0;
    /// Equip a shout on an actor using EquipManager.
    virtual void ActorEquipShout(const CopyActor& acCopy, uint32_t aShoutFormId) noexcept = 0;
    /// Unequip a shout from an actor using EquipManager.
    virtual void ActorUnequipShout(const CopyActor& acCopy, uint32_t aShoutFormId) noexcept = 0;
    // Clears stale worn state, retaining the owner's spells and shout.
    virtual void ActorResetEquipment(const CopyActor& acCopy, const MagicEquipment& acMagic) noexcept = 0;
    /// Full equip via EquipManager (item, no extra data, count, equip slot).
    virtual void ActorEquipItem(const CopyActor& acCopy, uint32_t aItemFormId, uint32_t aEquipSlotFormId,
                                  int32_t aCount) noexcept = 0;
    // Equips the carried stack of acStack's base named as it is (its own list), unforced: the player can take it off.
    virtual void ActorWearStack(const OwnedActor& acActor, const Inventory::Entry& acStack) noexcept = 0;
    /// Full unequip via EquipManager (item, no extra data, count, equip slot).
    virtual void ActorUnequipItem(const CopyActor& acCopy, uint32_t aItemFormId, uint32_t aEquipSlotFormId,
                                    int32_t aCount) noexcept = 0;
};
