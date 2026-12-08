#pragma once

// The bridges a game's services read the engine through, standing still: every call does nothing or returns nothing,
// but who the player is. Generated once from the interfaces; an interface's new method fails the build here, add it.
#include <ports/IActorBridge.h>
#include <ports/IFormBridge.h>
#include <ports/IPlayerBridge.h>
#include <ports/IWorldBridge.h>

#include <string>

struct StillBridges : IActorBridge, IPlayerBridge, IFormBridge, IWorldBridge
{
    std::string Name;
    uint16_t Level = 1;

    [[nodiscard]] uint32_t GetPlayerBaseNpcFormId() const noexcept override
    {
        return 0x7;
    }
    [[nodiscard]] uint16_t GetPlayerLevel() const noexcept override
    {
        return Level;
    }
    void EquipSpell(uint32_t aSpellFormId, uint32_t aSlot) noexcept override
    {
    }
    void EquipShout(uint32_t aShoutFormId) noexcept override
    {
    }
    void StopTeleportEvents() noexcept override
    {
    }
    void ShowHudMessage(const std::string& aMessage) noexcept override
    {
        HudLines.push_back(aMessage);
    }
    // The HUD lines shown, oldest first.
    std::vector<std::string> HudLines;
    void ShowItemChangeMessage(uint32_t aItemFormId, int32_t aCount) noexcept override
    {
    }

    std::map<uint32_t, std::string> FormNames; // a form's own name (an item's), else Name
    [[nodiscard]] float GetGlobalValue(uint32_t  /*aFormId*/) const noexcept override
    {
        return {};
    }
    void SetGlobalValue(uint32_t aFormId, float aValue) noexcept override
    {
    }
    [[nodiscard]] bool IsWardSpell(uint32_t  /*aFormId*/) const noexcept override
    {
        return {};
    }
    [[nodiscard]] bool IsBoundWeaponSpell(uint32_t  /*aFormId*/) const noexcept override
    {
        return {};
    }
    [[nodiscard]] uint8_t GetObjectLockLevel(uint32_t  /*aObjectFormId*/) const noexcept override
    {
        return {};
    }
    bool SetObjectLock(uint32_t  /*aObjectFormId*/, bool  /*aLocked*/, uint8_t  /*aLockLevel*/) noexcept override
    {
        return {};
    }
    [[nodiscard]] uint8_t GetObjectOpenState(uint32_t  /*aObjectFormId*/) const noexcept override
    {
        return {};
    }
    [[nodiscard]] bool IsObjectBaseFormType(uint32_t  /*aObjectFormId*/, uint8_t  /*aFormType*/) const noexcept override
    {
        return {};
    }
    [[nodiscard]] bool IsLoadDoor(uint32_t  /*aObjectFormId*/) const noexcept override
    {
        return {};
    }
    void ActorDropOrPickUpObject(uint32_t aActorFormId, const Inventory::Entry& aItem) noexcept override
    {
    }
    [[nodiscard]] bool ActorIsWearingBodyPiece(uint32_t  /*aActorFormId*/) const noexcept override
    {
        return {};
    }
    [[nodiscard]] bool ActorShouldWearBodyPiece(uint32_t  /*aActorFormId*/) const noexcept override
    {
        return {};
    }
    void ActorResetInventory(uint32_t aActorFormId, bool aBroadcast) noexcept override
    {
    }

    [[nodiscard]] uint32_t GetCurrentWeatherId() const noexcept override
    {
        return {};
    }
    [[nodiscard]] float GetGameTimeHours() const noexcept override
    {
        return {};
    }
    [[nodiscard]] float GetGameTimeScale() const noexcept override
    {
        return {};
    }
    [[nodiscard]] float GetRealFrameSeconds() const noexcept override
    {
        return 1.f / 60.f;
    }
    [[nodiscard]] float GetGameYear() const noexcept override
    {
        return {};
    }
    [[nodiscard]] float GetGameMonth() const noexcept override
    {
        return {};
    }
    [[nodiscard]] float GetGameDay() const noexcept override
    {
        return {};
    }

    // IActorBridge
    [[nodiscard]] uint32_t GetCommandingActor(uint32_t  /*aFormId*/) const noexcept override
    {
        return {};
    }
    [[nodiscard]] bool IsWeaponDrawn(uint32_t  /*aFormId*/) const noexcept override
    {
        return {};
    }
    void GenerateMagicCasters(uint32_t aFormId) noexcept override
    {
    }
    void SetMagicCasterDualCasting(uint32_t aFormId, uint32_t aCastingSource, bool aDual) noexcept override
    {
    }
    void RemoveSpell(uint32_t aActorFormId, uint32_t aSpellFormId) noexcept override
    {
    }
    void PayCrimeGoldToAllFactions(uint32_t aFormId) noexcept override
    {
    }
    [[nodiscard]] uint32_t GetActiveMagicItemFormId(uint32_t  /*aFormId*/, uint32_t  /*aSlot*/) const noexcept override
    {
        return {};
    }
    [[nodiscard]] uint32_t GetCombatTargetFormId(uint32_t  /*aFormId*/) const noexcept override
    {
        return {};
    }
    [[nodiscard]] bool IsActorVampireLord(uint32_t  /*aFormId*/) const noexcept override
    {
        return {};
    }
    void SetActorIgnoreFriendlyHit(uint32_t aFormId, bool aIgnore) noexcept override
    {
    }
    void ActorFixVampireLordModel(uint32_t aFormId) noexcept override
    {
    }
    [[nodiscard]] Tints GetActorFaceTints(uint32_t  /*aFormId*/) const noexcept override
    {
        return {};
    }
    void SetupActorFaceGen(uint32_t aFormId) noexcept override
    {
    }
};
