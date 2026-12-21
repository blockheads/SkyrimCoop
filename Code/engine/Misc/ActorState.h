#pragma once

#include <Misc/IMovementState.h>
#include <atomic>

struct ActorState : IMovementState
{
    ~ActorState() override;

    uint32_t flags1;
    uint32_t flags2;

    // 39004 starts attacks and sets recoil, 42810/42828/42814 advance or end them. See actor-state.md.
    [[nodiscard]] uint8_t GetAttackState() const noexcept { return flags1 >> 28; }
    [[nodiscard]] bool IsRecoiling() const noexcept { return (flags2 & 0xC00) != 0; }

    [[nodiscard]] bool IsWeaponDrawn() const noexcept { return (flags2 >> 5 & 7) >= 3; }

    // 0 sheathed, 1 wants to draw, 2 drawing, 3 drawn, 4 wants to sheathe, 5 sheathing.
    [[nodiscard]] uint8_t GetWeaponState() const noexcept { return flags2 >> 5 & 7; }
    [[nodiscard]] bool IsWeaponChanging() const noexcept
    {
        return GetWeaponState() != 0 && GetWeaponState() != 3;
    }
    void SetWeaponStateFlags(uint8_t aState) noexcept { flags2 = (flags2 & ~(7u << 5)) | (static_cast<uint32_t>(aState & 7) << 5); }

    // Set by GetUpStartHandler (42879) for a reanimation's get-up, cleared by Character::FinishReanimate (38820).
    static constexpr uint32_t kGettingUpReanimated = 1u << 4;

    // ActorState1::sneaking (CommonLibSSE-NG), what detection and Actor::IsSneaking read.
    [[nodiscard]] bool IsSneaking() const noexcept { return flags1 & (1u << 9); }
    void SetSneakingFlag(bool aValue) noexcept { flags1 = (flags1 & ~(1u << 9)) | (uint32_t{aValue} << 9); }

    // ActorState1::sprinting (CommonLibSSE-NG): no stamina regeneration while set (38452).
    [[nodiscard]] bool IsSprinting() const noexcept { return flags1 & (1u << 8); }

    // ActorState1::swimming (CommonLibSSE-NG).
    [[nodiscard]] bool IsSwimming() const noexcept { return flags1 & (1u << 10); }

    // ActorState1::sitSleepState (CommonLibSSE-NG SIT_SLEEP_STATE): 3 sitting, 7 sleeping, 1-2/4-6/8 on the way.
    [[nodiscard]] uint8_t GetSitSleepState() const noexcept { return flags1 >> 14 & 0xF; }
    // Preserve unrelated bits if an engine write lands first. A later engine store can still
    // replace ours. Each replayed input supplies the sit state again.
    void SetSitSleepStateFlags(uint8_t aState) noexcept
    {
        const std::atomic_ref<uint32_t> flags(flags1);
        const uint32_t cSit = static_cast<uint32_t>(aState & 0xF) << 14;
        uint32_t before = flags.load(std::memory_order_relaxed);
        while ((before & (0xFu << 14)) != cSit &&
               !flags.compare_exchange_weak(before, (before & ~(0xFu << 14)) | cSit, std::memory_order_relaxed))
        {}
    }

    // ActorState1::lifeState (CommonLibSSE-NG ACTOR_LIFE_STATE): 0 alive, 1 dying, 2 dead, ...
    static constexpr uint8_t kLifeAlive = 0;
    static constexpr uint8_t kLifeDying = 1;
    static constexpr uint8_t kLifeDead = 2;
    static constexpr uint8_t kLifeReanimated = 4; // Actor::IsDead (37483) counts it alive
    static constexpr uint8_t kLifeRestrained = 6;
    static constexpr uint8_t kLifeEssentialDown = 7;
    static constexpr uint8_t kLifeBleedout = 8;
    [[nodiscard]] bool IsEssentialDown() const noexcept { return LifeStateOf(flags1) == kLifeEssentialDown; }
    void ReleaseEssentialDown() noexcept
    {
        if (IsEssentialDown())
            flags1 &= ~(0xFu << 21);
    }
    static uint8_t LifeStateOf(uint32_t aFlags1) noexcept { return aFlags1 >> 21 & 0xF; }

    // ActorState1::knockState (CommonLibSSE-NG KNOCK_STATE_ENUM): 1 explode and 3 out lie in the ragdoll, 2 and 4
    // their lead-ins, 5 and 6 getting up.
    static constexpr uint32_t kKnockMask = 7u << 25;
    [[nodiscard]] uint8_t GetKnockState() const noexcept { return flags1 >> 25 & 7; }
    [[nodiscard]] bool IsKnockedDown() const noexcept { return GetKnockState() >= 1 && GetKnockState() <= 4; }

    [[nodiscard]] bool IsBleedingOut() const noexcept { return (flags1 & 0x1E00000) == 0x1000000 || (flags1 & 0x1E00000) == 0xE00000; }
};
