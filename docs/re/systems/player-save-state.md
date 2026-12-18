# What a save keeps of its player beside the character (2026-11-23)

Read in IDA (1.7.104) for bug 17: a guest's favorites reset when the party reloads or the guest rejoins. A guest
loads the host's save and `JoinBridge::ApplyPlayer` puts its character record on the save's player. Whatever the
record leaves out stays the save's player's, the host's. Below is everything the save keeps of its player that is
the player's own and the record did not carry, where the engine keeps it, and how it goes back.

## Where the save writes the player

```
BGSSaveLoadManager::SaveGlobalData 35639 / LoadGlobalData 35642 / RevertGlobalData 35650, by type:
  0    misc stats       MiscStatManager::SaveGame 36834 / LoadGame 36835: u32 count, per stat a name, a category
                        byte, a u32 value; the load sets each stat found by name
  109  MagicFavorites   52012 / 52013 / 52014: spells, then hotkeys, each a count and form ids
  110  PlayerControls   PlayerControls::LoadGame 42363: three handler states, then data+0x28 (2 bytes), version-gated
  113  MenuControls     one byte to two handlers, one at +0x81 (not the player's: left alone)

The player's change form: Actor::SaveGame 37649 then PlayerCharacter::SaveGame (0x14074CEC0):
  TESObjectREFR::SaveGame       its inventory: each stack's ExtraDataList, ExtraHotkey with them
  AIProcess::SaveGame           its active effects through SaveActiveEffectList 34076
  Modifiers +0x230..+0x258      health, magicka, stamina, voice: permanent, temporary, damage
  SavePowerCooldowns 38743      the power cooldown list (Actor+0x188)
  +0x940                        skillTrainingsThisLevel
  PlayerCamera::SaveGame 50846  the camera's states and its current one (0 first person, 9 third)
```

## Each piece

Favorites, items. `ExtraHotkey` (type 0x49, byte +0x10: -1 favorited and unbound, 0-7 a number key) on the stack's
list. `InventoryChanges::SetFavorite` 16098: nothing if the list has one; else a stackable list of the stack, or a new
list split off it, gets `ExtraDataList::SetHotkey` 11664 (-1). When the given list is one of the stack's own, it
takes the *given entry's* first list: the menus pass a fresh entry holding only the selected list
(`GetInventoryItemAt` 16106), so we pass a one-list entry too. `InventoryEntryData::GetFavoriteExtraList` 15998,
`ExtraDataList::GetHotkey` 11666.

Favorites, spells and shouts. `MagicFavorites` (singleton 403337): `spells` (+0x10, sorted by pointer, SPEL 22 or SHOU
119 only: `SetFavorite` 52004) and `hotkeys` (+0x28, `hotkeys[slot]`: `GetHotkeyForm` 52008). `PruneUnknown` 52011
grows `hotkeys` with nulls and drops the favorites and keys whose spell or shout the player lacks
(`Actor::HasSpell`/`HasShout`). `FavoritesHandler::UseHotkey` 51543: the magic key first, else the item whose favorite
list's hotkey is the slot. `MagicMenu::ToggleFavorite` 52045.

Timed effects. The actor's list is `MiddleHighProcessData+0x1A0` (`MagicTarget::GetActiveEffectList` 38795).
`SaveActiveEffectList` 34076: per effect its spell, its effect's index in the spell, its archetype, its own SaveGame
(vfunc 8). `LoadActiveEffectList` 34077 reverts and deletes every current effect first. `ActiveEffect::Dispel` 34061
sets `kDispelled` (flags +0x7C, 0x40000) and, forced, finishes it at once. A timed effect is one with a duration and
time left. Abilities, worn enchantments and diseases have none; they come back with the record's spells and items.

Power cooldowns. Actor+0x188, nodes `{SpellItem*, float seconds left, next}` (24 bytes). `AddCastPower` 38736 sets
one day in real seconds (86400 / timescale) when a power is cast. `SetPowerCooldown` 38738 adds a node unless the
power has one (and then leaves its time alone). `UpdatePowerCooldowns` 38824 counts down and frees at zero.
`ClearPowerCooldowns` 38825 frees them all; `Actor::Revert` calls it, so a load replaces them.

Trainings. `TrainingMenu::Train` 52667 refuses at `iTrainingNumAllowedPerLevel` and increments player+0x940.

## What we do (`PlayerSaveState`, the record's `Own`)

```
ReadPlayer  -> Own: stacks with ExtraHotkey (as Inventory entries + key), globals 0/109/110 as the engine's bytes
               (SaveGlobalData, form ids as session ids), damage modifiers, timed effects (spell, index, elapsed),
               cooldowns, trainings, first person
ApplyPlayer -> after SetActorInventory: SetFavorite + SetHotkey per stack, LoadGlobalData per global, the save's
               timed effects dispelled and the record's cast again (instant caster) with their elapsed time,
               damage restored to the record's, cooldowns cleared and set, trainings, the view
```

Recast effects the record lacks (a spell's shorter effect that had ended) are dispelled again. A favorite's key goes
on the stack the record names: the given list, or for a plain stack the unbound list 16098 marked or split off
(15998 returns the entry's first favorite, not the one just set).

Time between a record and a save. A guest's record is sent on its changes; timed state keeps running after. The host's
`CharacterRecords` keeps when each guest record came and ages its effects and cooldowns by the time since then in what a
save writes (`PlayerOwnState::Age`); a guest leaving settles it, so time does not run while it is away.

The engine's loaders check no bounds: the count reader 36004 (low 2 bits: 1, 2 or 4 bytes; 3 reads nothing), the
string reader 36002 (a u16 length copied into a 1024-byte stack buffer: a longer one overflows the stack). A global
is kept and loaded only for types 0, 109 and 110 and only when its bytes parse in that loader's layout within their
size (`PlayerOwnState::GlobalReadable`); a record whose global is cut short keeps no own state.

An older record (no `Own`) applies nothing: the save's player's stays, as before. A player-made potion's effect has no
session id and is left out. Effects are recast by the player on itself, so their magnitude is this character's.

## Measured on the duo (scenario `guest_keeps_own_state_on_reload`)

Before the fix, after a party reload the guest had the host's spell favorite (Healing on key 2) instead of its own,
no item favorites, no damage, no timed effects, and the host's first-person view. The host's own favorites stayed. Always Run
was unchanged by the reload.

## Hands (2026-12-04)

IDA 1.7.104 and the duo, read for `guest_keeps_own_state_on_reload` (0 of 6 in the timed run of 2026-12-03).

- **Selected is not held.** `Actor::selectedSpells` (`+0x1C8`, four slots) is what a hand would cast; what it holds is
  `AIProcess::equippedObject` (`+0xF0` left, `+0xF8` right). A cast from the console selects without readying: measured, its
  `player.cast FB99A player left` gave the guest's player selected left `FB99A` and hands `[0, 13790]`.
- **A load equips no selected spell.** Read in IDA: `Actor::FinishLoadGame` (37652, its loop at `0x14069b3c2`) only
  prepares each selected spell's assets (MagicItem 11303) or reverts it (`RevertSelectedSpell` 38768). Which load
  routine writes the hands back (`AIProcess::equippedObject`; its writer in play is `AddEquippedObject` 39192,
  `copy-hand-spells.md`) was not read: that the hands come back as saved is measured on the duo, not read.
- **Ours had.** The record's `CurrentMagicEquipment` was the selection (`Actor::GetMagicEquipment`), and applying it
  (`JoinBridge` `ApplyItems` -> `Actor::SetMagicEquipment` -> `EquipSpell` 38896) put each in its hand: after a host
  load or a rejoin the guest held the blessing it had only cast, and its readied Healing was gone. A copy's spawn read
  the same selection: the host's copy of the guest held the blessing its owner did not. Now `Actor::GetMagicEquipment`
  (the record's and a copy's spells) reports what the hands hold, the selection only without a process; GameTests "A
  guest's hands hold after a host load and a rejoin what they held, not a spell a cast only selected".
- **The apply was add-only for magic.** Items are clear-then-apply (the save's own stacks go, worn ones unequipped,
  then the record's), but spells and shouts are no inventory items: a hand's spell is `AIProcess::equippedObject`, the
  voice `Actor::equippedShout` (`+0x1E8`), and `SetMagicEquipment` only equips. So the guest kept a spell or a shout
  the loaded save's player (the host's) had where its record has none. Now `ApplyItems` starts with
  `Actor::UnEquipAll`: worn stacks and the hands' spells (38899 lowers each hand's `SpellItem` after its worn walk,
  read), then the voice (`UnequipShout` 38904 -> 38935 -> `Actor__SetEquippedShout` 38770 with null, read; it was
  gated on form types 41 and 42, never a shout 119 nor a power 22). Duo: `host_loads_party` has the host ready
  Flames and Unrelenting Force before its save, and the guest's hands and shout stay its own.
- **The harness reset's `unequipall` did nothing on the guest:** the guest's console sends it to the host
  (`console.md`, "A guest's `player.unequipall`"). The reset unequips through `unequip_all` (`Actor::UnEquipAll`).
  Since the port of 2026-12-12 that command is 38899 alone (worn items and hand spells, read), so a flow's shout stayed
  equipped ("left behind: player's voice 0:13E07"). The reset clears it as its own step, `clear_voice` (38904).
- **The record a leave sends was lost.** A guest's leave sends its record (`GuestRecord::OnLeaving`) and closes the
  connection. `enet_peer_disconnect` resets the peer's queues (`enet_peer_reset_queues`), and a host receiving the
  disconnect in the same `enet_host_service` as the record resets its queues too (`enet_protocol_handle_disconnect`):
  measured 2026-12-04, the host never kept the record the leave sent (the hand Healing readied 175 ms before was lost
  on the rejoin, which takes the host's copy). `Net::Client::Close` now uses `enet_peer_disconnect_later` and lets
  `Update` finish it (a new connect ends a pending one at once). GameTests, same flow: "the host keeps the record the
  guest's leave sent".

## `CastSpellImmediate` skips `FinishCast` on missed target-location effects (2026-12-02)

Verified in both 1.7.104 and 1.6.1170 unpacked binaries (flows `host-loads-party`, `host-menu-loads-party` after
`guest-summons-familiar`, `Conjure Familiar` `0x640B6` = `409782`):

- `MagicCaster::CastSpellImmediate` (34404; 1.7.104 `0x1405ca500`) sets `pCurrentSpell` (`+0x28`) and calls
  `MagicCaster::FindTargets` (34410; `0x1405caca0`), which sets `eState = kCasting` (6).
- For `TARGET_LOCATION` (`4`, `0x1405caf28`), `FindTargets` ignores `apDesiredTarget` and raycasts from the camera
  (`FindPickTarget`, `0x1405cafb9`). Aimed horizontally (looking at the host), `FindPickTarget` misses and branches
  (`0x1405cb029` / `0x1405cb32f`) to the early exit, skipping `MagicCaster::FinishCast` (34435) — unlike
  `DirectlyApplySpell` (34409), which calls `InterruptCast(false)` on failure.
- `MagicCaster::UpdateImpl` (34400, `0x1405ca151`) leaves `eState == kCasting` alone for non-concentration spells, so
  `casters[3]` (`MagicSystem::INSTANT`) stays stuck at `pCurrentSpell = 0x640B6` (`409782`).
- `MagicCaster::FinishCast` (Address Library ID `34435`; 1.7.104 `0x1405cd6b0` / rva `0x5cd6b0`, 1.6.1170
  `0x1405beb60` / rva `0x5beb60`; single `MagicCaster*` argument) calls `FinishCastImpl` (`vtable +0x38`), clears
  `pCurrentSpell`, `eState`, and desired target, and calls `SetCurrentSpellImpl(nullptr)`.
- `PlayerEffectRules::ShouldCarryTimedEffect` excludes `kSummonCreature` (`18`), `CONCENTRATION` (`2`), `AIMED` (`2`),
  and `TARGET_LOCATION` (`4`) in both `PlayerSaveState::Read` and `ApplyEffects`, and `ApplyEffects` calls
  `pCaster->FinishCast()` if `pCurrentSpell` remains non-null after `CastSpellImmediate`.

### Borrowed favorite entry, Steam 1.7.104

Read in IDA on 2026-12-12. InventoryChanges::SetFavorite (16098, RVA 2374c0) borrows the menu
entry for this call. It matches its form against the changes list at 23757f, or allocates a real
entry from the form at 2375e1. For a matching non-null extra list (23767e), it dereferences the
first list of the supplied menu entry at 237684 and sets the hotkey on that game-owned extra
list (23769a). The other path allocates a new list and copies the count (237921).
Neither branch retains or frees the supplied entry or its list wrapper. The adapter therefore supplies
a one-list view and looks up the tagged stack again after the call.

Character installation checks the selected forms and spell effects before use. Automatic recasts
cover self-targeted fire-and-forget spells made only of value, dual or peak value, invisibility,
light and night-eye effects, and an instant Cure Disease beside them: every shrine's blessing (the ten
Altar*Spell records in Skyrim.esm, FB99A Talos) pairs a lasting Fortify (archetype 34) with Cure Disease
(archetype 3, duration 0), and the recast casts the whole spell, so it cures once more. Recasting a script,
transformation or summon could run its start behavior again. Other timed effects still need a safe restore
mechanism.
