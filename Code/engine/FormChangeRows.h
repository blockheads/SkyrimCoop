#pragma once

#include <cstdint>

// Which of a form's recorded changes the host sends its guests as rows (HostEngine::OnFormChange): a world
// reference's states (ReferenceStates), a cell's owner (the party's house) and flags (a shop opened), and an actor's
// owner (the party's horse).
// An actor's other states are its owner's game's.
namespace FormChangeRows
{
enum class Form
{
    kReference,
    kCell,
    kActor,
    kOther,
};
// TESObjectCELL::ChangeFlags::kOwnership: Cell.SetFactionOwner / SetActorOwner (a house bought).
inline constexpr uint32_t cCellOwnership = 1u << 3;
// TESObjectCELL::ChangeFlags::kFlags: the flags a save keeps (cCellSavedFlags).
inline constexpr uint32_t cCellFlags = 1u << 1;
// What TESObjectCELL::SaveGame keeps: public (0x20, Cell.SetPublic 19014), its owner's door unlocked (0x40, 19015 from
// 12981) and warn to leave (0x200, 19017). Either of the first two, and nobody trespasses there (18909, crime.md).
inline constexpr uint16_t cCellSavedFlags = 0x260;
inline constexpr uint16_t cCellOpen = 0x60;
// TESObjectREFR::CHANGE_REFR_EXTRA_OWNERSHIP: SetActorOwner / SetFactionOwner on a reference (a horse bought).
inline constexpr uint32_t cReferenceOwnership = 1u << 6;

// A form type's kind (TESForm FormType: Cell 60, Reference 61, Character 62; a script's placed hazard 70 is a reference).
[[nodiscard]] constexpr Form OfFormType(uint8_t aType) noexcept
{
    switch (aType)
    {
    case 60: return Form::kCell;
    case 61:
    case 70: return Form::kReference;
    case 62: return Form::kActor;
    default: return Form::kOther;
    }
}

// The flags of aFlags sent as rows; aReferenceFlags: a reference's (ReferenceStates::SentFlags).
[[nodiscard]] constexpr uint32_t Sent(Form aForm, uint32_t aFlags, uint32_t aReferenceFlags) noexcept
{
    switch (aForm)
    {
    case Form::kReference: return aFlags & aReferenceFlags;
    case Form::kCell: return aFlags & (cCellOwnership | cCellFlags);
    case Form::kActor: return aFlags & cReferenceOwnership;
    default: return 0;
    }
}
} // namespace FormChangeRows
