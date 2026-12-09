#pragma once

#include <Messages/WorldMessages.h>

struct TESObjectREFR;

// A world reference's change flags as a guest gets them: a row per state, read on the host now and applied on a guest
// with the engine's own call (its side effects and events). The last row would take every other flag as its save
// data (FormState): off while vanilla's states get rows, so a flag with no row shows (logged once, `coop_test.py
// unsynced`). docs/design/world-state-sync.md, "As built".
namespace ReferenceStates
{
// The change flags worth sending: not the engine's bookkeeping, not the location header's.
uint32_t SentFlags() noexcept;
// The change flags a row takes (not the save-data row): what a cell's state is read for.
uint32_t RowFlags() noexcept;
// The row flags the reference's change record holds in this game (what a save keeps), a physics move counted as
// the move row; none for an actor (its owner's).
uint32_t RecordedRows(const TESObjectREFR& acObject) noexcept;
// The same, none for a reference the game created (an id of its own): what a cell's state names.
uint32_t ChangedRows(const TESObjectREFR& acObject) noexcept;
// The lock row of a load door with no lock of its own whose linked door's record holds a lock change: the lock is
// that door's and AddLockChange (19512) records it there, in a cell a guest may not have loaded.
uint32_t LinkedLockRows(const TESObjectREFR& acObject) noexcept;
// Makes its change record hold exactly these rows (RecordedRows): the others dropped, a physics move with the move
// row, the missing ones marked.
void RecordRows(TESObjectREFR& aObject, uint32_t aRows) noexcept;
// The reference's state now for aFlags: a change for each row that takes any of them.
void Read(const TESObjectREFR& acObject, const GameId& acId, uint32_t aFlags,
          std::vector<ObjectChange>& aChanges, bool aWhole = false) noexcept;
// aWhole: a cell's state (a script's motion type with it); else live, that row once for each script call.
// The motion and destruction rows that came before the reference's 3D, applied now it loaded.
void ApplyDeferred(TESObjectREFR& aObject) noexcept;
// A save is loading: the script motions and the rows waiting for a 3D are another save's (ScriptMotion::Clear too).
void ForgetDeferred() noexcept;
// The enabled row of a reference that is gone (deleted), for one no longer there to read.
ObjectChange Deleted(const GameId& acId) noexcept;
// The reference's row of that kind now, whatever its record holds; none for a state it has no value for.
std::optional<ObjectChange> ReadRow(const TESObjectREFR& acObject, const GameId& acId, ObjectChange::Kind aKind) noexcept;
// Whether the reference here already reads as the change (a row's kind only).
bool Matches(const TESObjectREFR& acObject, const ObjectChange& acChange) noexcept;
// False for a kind that is an event, not a state, or a change the engine refused.
bool Apply(TESObjectREFR& aObject, const ObjectChange& acChange) noexcept;
// A door's or container's lid put at its open state at once, as a 3D load does (InitNonNPCAnimation 19757).
void PoseOpenState(TESObjectREFR& aObject) noexcept;
} // namespace ReferenceStates
