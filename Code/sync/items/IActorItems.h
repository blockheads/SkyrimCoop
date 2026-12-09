#pragma once

#include <NoCopyMove.h>

#include <animation/WeaponState.h>
#include <core/ActorProof.h>
#include <cstdint>

// What an actor carries and holds. One part of IActorBridge (ports/IActorBridge.h).
struct IActorItems
{
    virtual ~IActorItems() = default;
    IActorItems() = default;
    NO_COPY_MOVE(IActorItems);

    [[nodiscard]] virtual bool IsWeaponDrawn(uint32_t aFormId) const noexcept = 0;
    [[nodiscard]] virtual uint32_t GetEquippedWeaponFormId(uint32_t aActorFormId, uint32_t aSlot) const noexcept = 0;
    virtual void SetActorWeaponDrawnEx(const CopyActor& acCopy, bool aDraw) noexcept = 0;
    // The draw or sheathe's result with no action or animation: for a copy whose graph is already its owner's.
    virtual void ShowActorWeaponDrawn(const CopyActor& acCopy, bool aDrawn) noexcept = 0;
    [[nodiscard]] virtual WeaponState GetWeaponState(uint32_t aFormId) const noexcept = 0;
};
