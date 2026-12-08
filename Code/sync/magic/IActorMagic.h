#pragma once

#include <NoCopyMove.h>

#include <Structs/Inventory.h>
#include <core/ActorProof.h>
#include <magic/OwnerEffects.h>
#include <vector>
#include <cstdint>

// An actor's spells, shouts and the effects on it. One part of IActorBridge (ports/IActorBridge.h).
struct IActorMagic
{
    virtual ~IActorMagic() = default;
    IActorMagic() = default;
    NO_COPY_MOVE(IActorMagic);

    virtual void GenerateMagicCasters(const CopyActor& acCopy) noexcept = 0;
    virtual void SetMagicCasterDualCasting(const CopyActor& acCopy, uint32_t aCastingSource, bool aDual) noexcept = 0;
    /// Casts immediately from the actor's caster for that source (remote spell cast sync);
    /// aDesiredTargetFormId 0 = no target.
    virtual void CastSpell(const CopyActor& acCopy, uint32_t aSpellFormId, uint32_t aCastingSource,
                           uint32_t aDesiredTargetFormId) noexcept = 0;
    // Either side: a copy's held cast its owner ended, or this game's own (the harness's interrupt).
    virtual void InterruptCast(uint32_t aFormId, uint32_t aCastingSource) noexcept = 0;
    /// Spell currently being cast from that source (0 if none).
    [[nodiscard]] virtual uint32_t GetCastingSpellFormId(uint32_t aFormId, uint32_t aCastingSource) const noexcept = 0;
    virtual void RemoveSpell(uint32_t aActorFormId, uint32_t aSpellFormId) noexcept = 0;
    [[nodiscard]] virtual uint32_t GetActiveMagicItemFormId(uint32_t aFormId, uint32_t aSlot) const noexcept = 0;
    // One active magic effect on an actor (debugging / desync checks).
    struct ActiveEffectInfo
    {
        uint32_t EffectFormId{};
        uint32_t SpellFormId{};
        uint32_t CasterFormId{};
        bool CasterIsActor{}; // false for no caster or an object's (a trap, an explosion, a hazard)
        float Magnitude{};
        float Duration{};
        float Elapsed{};
        uint32_t Flags{};
    };
    [[nodiscard]] virtual std::vector<ActiveEffectInfo> GetActorActiveEffects(uint32_t aFormId) const noexcept = 0;
    [[nodiscard]] virtual Inventory GetActorInventory(uint32_t aFormId) const noexcept = 0;
    // The magic effects whose hit visuals this game's engine draws on that actor, whoever holds them (a reanimate's on
    // its corpse, not its caster: ActiveEffect::GetVisualsTarget).
    [[nodiscard]] virtual std::vector<uint32_t> GetEffectsDrawnOn(uint32_t aFormId) const noexcept = 0;
    // Whether that magic effect shows on its target while it runs (a hit shader or hit art, FX Persist).
    [[nodiscard]] virtual bool EffectHasHitVisuals(uint32_t aEffectFormId) const noexcept = 0;
    // A copy's owner's active effects, its answer to "has this effect / spell" (OwnerEffects.h).
    virtual void SetCopyEffects(const CopyActor& acCopy, std::vector<OwnerEffects::Held> aHeld) noexcept = 0;
    // Plays only that effect's hit visuals on the actor until stopped; true if they now play (not
    // before the actor has 3D, nor the first time a shader is used in this game: it loads).
    virtual bool PlayEffectHitVisuals(const CopyActor& acCopy, uint32_t aEffectFormId) noexcept = 0;
    // Either side: also stopped on an actor that is no longer a copy (a dropped copy, EffectVisualsService::StopShown).
    virtual void StopEffectHitVisuals(uint32_t aFormId, uint32_t aEffectFormId) noexcept = 0;
    [[nodiscard]] virtual bool IsPlayingEffectHitVisuals(uint32_t aFormId, uint32_t aEffectFormId) const noexcept = 0;
    // Plays that effect's hit visuals once on the actor, as its start does when it is not FX Persist (each runs its
    // own pass and ends); false if it has none or the actor has no 3D.
    virtual bool FlashEffectHitVisuals(const CopyActor& acCopy, uint32_t aEffectFormId) noexcept = 0;
};
