# The refactor: where it stands

The cleanup on `feature/ownership` (started 2026-12-07). One page: what is decided, what is done, what is running,
what is next, what was dropped and why. Details live in the documents it points to. Update it with every merge.

## How it runs

- Everything lands on `feature/ownership`; nothing merges to `dev` until the whole refactor is reviewed.
- Workers build, one PR each, base `feature/ownership`. A prototype on a few files is read before a pattern rolls out.
- `scripts/check.sh` gates every PR. No duo until the end; each PR lists its scenarios under "For the final gate".
- A claim that code is unneeded is checked against a named reader before anything is deleted (see Lessons).

## Decisions

1. **Ownership changes hands only when the response must be immediate**: kill moves, rides, physics. The host owns
   everything else; the rest are requests. `Lease` is the guard over a claim, not a mutex (`ownership.md`).
2. **Copy logic lives in one place.** Features never check for copies. Two folders, three rules: `sync/copy/` decides,
   `hooks/Copy/` does and decides nothing, a topic has the same file name in both (`ownership.md`, CLAUDE.md).
3. **One struct per hook**, its original protected, so a hook can only call its own (`Hooks/Sides.h`).
4. **Engine and hooks split**: Skyrim's structs in `Code/engine`, our hooks in `Code/hooks`. Two PRs
   (`engine-split.md`).
5. **The game holding a kill move's victim kills it**, at its own blow. The four pieces that kept the kill for the
   host go.
6. **Dialogue keeps its model** (the host says every line, judges for each player, the party's list). What changes is
   where the code lives: one shared-dialogue place, so a feature sees one ordinary conversation
   (`dialogue-on-guests.md`).
7. **No general sync mechanism ahead of the need.** The data sent about an actor is needed almost everywhere; what is
   wrong with sync is how it is written, fixed a feature at a time.

## Done (merged)

- **Ownership phases 1-4, 6**: kill moves and rides on `Lease`, the proof tokens, every one-sided port method takes
  its side's proof, bodies publish with a proof (#230-#242, #246).
- **Combat**: just notify; `HookIsFleeing` and `ClashUntil` gone; hang diagnostics and party aggro moved out
  (#248, #250, #251).
- **Hooks**: every engine hook is one struct; copy sides in `hooks/Copy/`; `HOOK_ID` deleted; namespace and
  trampoline layout linted (#252, #253, #255).
- **Copy rows, prototype**: perks, factions and the name are one line each in `hooks/Copy/`; `PerkService` deleted;
  the three rules' checks (#258). Not rolled out further: see Dropped.
- **Engine split PR A** (#260): our methods off Skyrim's structs (free functions in `<Folder>Calls.h`),
  `ExtensionOf(actor)`, engine struct headers include nothing of ours, no engine include of the harness.
- **Engine split PR B** (#262): the mixed files split, what is ours in `Code/hooks` (280 files), 17 rules to
  sync, the `SkyrimCoopEngine` target and the layout rule: an engine file that includes or names anything of ours
  fails. Hooked IDs identical (315).
- **Audits**: engine split survey (#254), encoding (#256), sync (#257), dialogue on guests (#259), shared dialogue
  in one place (#261).

- **The holder kills** (#264): decision 5. The game holding a kill move's victim kills it at its blow; the death
  message carries the killer; the four pieces of the pause deleted (+103 / -215). Unshown without Skyrim: the
  ragdoll's switch to the host mid-fall, a death reaching the host before the take-back.
- **Actor leftovers** (#263): `IsMount`, the commander's second path and two duplicate last-sent caches deleted.
  A lossy-line test moved seed; its edge is an open entry in `docs/bugs.md`.

- **The hand-over in the copy places** (#266): `Lease`, `ClaimService`, `HostClaims`, `HostTakeBacks` to
  `sync/copy/HandOver/`, kill moves to `sync/copy/KillMoves` (named claim targets, a victim kind enum, the
  plain-swing fallback its own piece). Side mentions in features 669 to 644. Lease's five flags left: two axes, an
  enum saves nothing.

- **Picker menus** (#265): follower trade in barter's form: the routed call (51140 a sink, the forced argument), the
  dialogue menu hidden while the item menu is open. No lock, no message, no timer. `FollowerService` deleted;
  production +40 / -256. `check_dialogue_place.py` holds shared-conversation mentions outside the dialogue place at
  0. Unshown without Skyrim: input with the reactive hide; two players in one follower's inventory.

- **Copy-flag reads in the hooks** (#267): 57 to 50 outside `hooks/Copy` (seven mixed hooks split, `OnNotCopy<Id>`
  added; +154 / -98). The flag is not private: the 50 left are rule inputs, bridges answering ports, "is it another
  player's character" and hooks whose actor is not an argument. Listed in the PR; the limit holds them at 50.

- **The `thread_local` audit** (#268, `thread-local-flags.md`): 56 variables, 44 of them hidden arguments. The typed
  scope and its lint already exist (`ScopedSet`, `hand_scoped`; 41 use it); none leaks, none found on a wrong thread,
  nesting works. Three are dead. No new scope type: it would add code and remove no risk. Left: about 20 lines of
  dead flags and hand-set leftovers, two cheap lint rules. Not urgent.

- **Encoding layout PR 1** (#269): `Structs/` is `Messages/` (19) and `Values/` (26); ten headers no message
  names in `sync/<feature>/` with their six test cases. Pure moves by `scripts/encoding_layout_move.py`, which a
  branch on the old paths reruns after merging. The recorded bytes have no diff.
- **Encoding layout PR 2** (#270): one `Payloads` block per messages file (90 to 19), 16 wedged types to four new
  `Values/` headers, two port types to sync, `MetaMessage.h` deleted, about 160 unused include lines gone, three
  encoding rules in `check_layout.py` at 0 (+729 / -984). The recorded bytes have no diff.
- **Encoding layout PR 3** (#271), the user's answers of 2026-12-09: the ten `Request*` messages end in `Request`
  (bytes identical); `ObjectChange`'s hand packing gone, `Placement`, `Contents` and kMove's floats through
  `Wire::ToBytes` (nothing persists `Data`: the co-save, join files and records were read); `PlayerRespawn::AnchorId`
  deleted; `AiStatePart`, `FactionsPart`; `DateTime` in `sync/time`, common off encoding (+297 / -349). Left by
  decision: `Inventory::Entry`'s rules, the `*_NetQuantize` names. For the final gate: a created reference, a
  container's leveled contents (an emptied one too) and a moved reference reaching a guest; a respawn beside the
  standing player.

## Running

- **`keep-corpse`**: a kill move's victim was given back mid-fall, so the host's later kill played over the
  holder's (seen on the duo 2026-12-08; a guest's wolf kill lost on the host). The holder keeps a dead victim until
  its body rests. Uses the duo.

## Next, in order

1. **Shared dialogue, the rest**: the gate at 0, speech out of `dialogue/`, gifts on the rule. After the prototype
   is read. The audit found the pattern fits only partly: shared dialogue was already in one place (3 mentions
   outside it, against 690 for copies), so the gain is about 100 lines and one generic rule, not the copy effect.
4. **Request features as written state machines**: dialogue, waiting, crime. One feature a PR; an enum where states
   share data, a variant where they do not. (Followers' goes with the prototype.)
5. **Streams and the hand-over, one at a time**: animation replay, movement, physics wiring, `ClaimService`. Each
   has real logic and gets its own design.
6. **Hooks regrouped by feature**: `Code/hooks` is still in the engine's folders (`hooks/Combat/`, `hooks/Misc/`);
   `hooks/<feature>/` rewrites about 90 include strings and meets two same-name files. Optional.
7. **Enforcement left to build**: the passkey on `Copy()`/`Own()` (about 70 calls first); `IsCopy` private (50 readers left after #267, most not side
   splits: likely not worth forcing).

## Open questions

- Suspected, from #266: kill-move code reads the attacker's state by form id without `Find`. To check after
  `keep-corpse` lands.

- Unit tests beside the code or in a `tests/` folder per feature.
- A `Code/diagnostics` layer, or the callbacks #260 used.
- #262's list: the copy rules that went to hooks, not `sync/copy` (`CopyPackage`, `CopyCombat`, `HiddenCopies`);
  three feature picks (`MenuAutoClose` in core, `CheckedPlacement` in movement, `CriticalStageRules` in death).
- Whether a follower's inventory needs its one-at-a-time lock at all (chests have none): try on the duo.
- Whether polled state (flags, noise, alpha every frame; names and perks every frame) gets events.

## Dropped, and why

- **Phase 5 as `AsCopy()` tokens in hooks** (#244): a check and its action three lines apart need no proof.
- **A declaration struct per sync feature**: boilerplate.
- **Rows for effect visuals, level, looks**: the data is not one kind of thing; one form was forced.
- **A guest's character sheet sent to the host only**: wrong. Factions are read on guests (37537's callers off the AI)
  and a caster's perks on any game its spell lands (`conditions.md`).
- **Guests judging their own dialogue**: judging is 200 lines; the mess is the shared list, which stays.
- **Syncing actors through Skyrim's save data**: a mechanism ahead of the need.
- **Follower trade and the passenger seat on `Lease`**: requests, not ownership.

## Lessons

- Generalise from the simple instance, not the odd one: three menus had one shape, two written simply and one with
  a lock; the prototype spread the lock. A unification that adds code took the wrong instance as its model.

- "No reader found" is not "no reader". Three of nine one-direction items had readers one IDA check found.
- A mechanism designed before the need is traced gets redesigned. Trace first: what changes it, what reads it, how
  it travels.
- Code that looks pointless usually answers something Skyrim did. Find what before deleting.

## Suspected bugs found on the way (not fixed here)

- `ItemCalls::DropObject` runs 40454, the player's drop original, for any actor.
- `MovementService.cpp:140` compares a form id with a session id.
- `Fixes/PortalGraphFix.cpp` reads raw byte offsets.
- `EquipManager.cpp`: a `static_assert` on `MagicEquipData` placed after `ShoutEquipData`.
- `party-buys-horse-host` and the physics set are flaky with or without this work (`docs/bugs.md`).

## The final gate (the user's)

`scripts/check.sh`, the scenario matrix, `net_check.sh` once (the wire changed), then the merge to `dev`. Each merged
PR's "For the final gate" section names what to watch.
