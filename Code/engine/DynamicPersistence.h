#pragma once

// The manager that keeps references a quest or script holds persistent (BGSDynamicPersistenceManager: PromoteList
// 15328, PromoteReference 15330, DemoteReference 15331; form-state.md).
struct TESObjectREFR;
struct TESForm;

struct BGSDynamicPersistenceManager
{
    // Null before the game made it (400326).
    static BGSDynamicPersistenceManager* Get() noexcept;
    // 15330: the owner holds the reference persistent (ExtraPromotedRef), beside any other owner.
    bool Promote(TESObjectREFR* apRef, TESForm* apOwner) noexcept;
    // 15331 with `now`: the owner lets go; the last owner's let-go clears persistence and, with its cell detached,
    // saves the reference's changes and hands it to the garbage collector.
    bool Demote(TESObjectREFR* apRef, TESForm* apOwner) noexcept;
};
