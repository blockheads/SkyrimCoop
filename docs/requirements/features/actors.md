# Actors

Who exists where: NPCs and players' characters being present on every game, being the same ones, and looking right
standing still. How they move, animate, fight and what they carry to trade are other files.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **Which actors are there:** every NPC the host's game has and every player's character, each once. One enabled,
  summoned or placed appears on all; one disabled, deleted or gone elsewhere is gone from all.
- **Only the host's actors are shown**
  ([the same on every game](../general/same-on-every-game.md) R3): none that a guest's own game placed, spawned or
  walked there. The party is kept together, so no player is where the host's game has nothing loaded
  ([travel](travel.md) R2).
- **Who each is:** where Skyrim rolls a leveled NPC or leveled wildlife, the one the host's game rolled, at the
  host's player's level, each time it rolls ([the same on every game](../general/same-on-every-game.md) R5).
- **How it looks:** race, sex, body, face, name, what it wears, what each hand holds, a werewolf's or vampire
  lord's form, how see-through it is. Its looks are the same after its 3D is built again
  ([arriving later](../general/arriving-later.md) R1).
- **What it is made of:** health, magicka, stamina and its other values (an NPC's other values as they are when a
  game arrives: **new**); its level (an NPC's: **new**); its factions; and of a player's character its skills,
  perks and spells, which a spell's or a line's conditions judge by on any game.
- **What is on it:** its active effects, when each ends, what each makes of it (invisible, paralysed, calmed,
  behind a ward) and how each looks.
- **What it is doing:** drawn or sheathed, sneaking, seated, blocking; in combat or not, and whom it fights; the
  package an NPC runs.
- **Whether it lives:** alive, bleeding out, dead, turned to ash, raised.

## Requirements

None of its own: everything owed about who is there and how each looks is the [general rules](../general/) and
[the party](../party/) applied to actors, as listed above.

Out of scope: looks that mods add (RaceMenu overlays, body morphs).

Checked by: the same on every game `GameTests "[copies]"`, `"[names]"`, `"[equipment]"`, `"[summon]"`,
`"[copy-looks]"`, `"[hand-spell]"`, `"[copy-level]"`, `"[perks]"`, `"[values]"`, `"[fortified-pools]"`,
`"[factions]"`, `"[actor-state]"`, `"[copy-combat]"`, `"[instant-visuals]"`, `HostAuthorityTests "[Characters]"`,
`"[Values]"`, `UnitTests "[OwnerEffects]"`, on the duo `names-in-every-case`, `guest-changes-looks-in-session`,
`npc-equipment-lifecycle`, `player-equipment-guest`, `client-beast-form-stays-client`, `party-shows-levels`,
`enchanted-npc-pools-match-owner`, `copy-holds-owners-factions`, `guest-summons-familiar`, `ability-stays-on-copy`,
`burning-shows-on-copy`, `copy-in-owners-combat`, `death-host-npc`, `reanimated-npc-stands-on-copies`; arriving
later `GameTests "[equipment]"` (the two joining flows), `"[copies]"`, `"[names]"`, `"[reanimate][join]"`, on the
duo `guest-joins-elsewhere`, `guest-makes-character-then-joins`, `hands-survive-reload-host-player`,
`reanimated-npc-kept-on-rejoin`; only the host's actors `GameTests "[guest-own-npc]"`, on the duo
`guest_shows_only_hosts_npcs`, `guest-spawns-no-critters`, `host-ahead-npcs-reach-guest`; the host's roll `GameTests
"[npc-choice]"`, `"[placed-identity]"`, on the duo `leveled-placed-npc-is-hosts`, `wildlife-takes-hosts-pick`; looks
after a rebuild `GameTests "[outfit-rebuild]"`. Nothing checks a roll the host's game makes again (a cell's
respawn); invisibility, paralysis, calm, fear or a ward on another game; an essential or protected NPC going down
and recovering, or an ash pile. Today an NPC's values other than its three pools reach another game only when they
change, not when that game arrives, and only a player's level is sent: an NPC's is each game's own reckoning.

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date) or **measured** (seen on the duo).

- **E1. Each game rolls a leveled actor by itself, and the result is a new NPC.**
  `TESLevCharacter::ResolveForReference` 14374 rolls the list (14752), builds a temporary NPC from the pick (24720),
  records the original and the pick on the reference (`ExtraLeveledCreature`) and sets the temporary as its base.
  The name and the stats are that temporary's, not the picked face's: a Bandit Chief on the Bandit Outlaw's face, a
  guard whose level follows the player's on a face of level 1; its save data is empty. *Read 2026-11-23 (IDA,
  1.7.104). Name, level and the empty save data measured 2026-10-30 and 2026-11-04 (`leveled-placed-npc-is-hosts`);
  two games picking differently measured 2026-11-23 (a skeever against a wolf).*
- **E2. A new roll destroys the actor's current base, whatever it is.** 37323 (a cell's respawn, `Reset`,
  `RecycleActor`, an alias's fill, a quest's start) and 37292 (a cell's reset) hand the old base to 36460, which
  deletes the form; a reference's load does the same to a temporary base (`ExtraDataList::LoadGame` 12095, the only
  one that checks it is temporary). *Read 2026-11-23 and 2026-11-27 (IDA, 1.7.104). Measured: the playtest crash
  of 2026-11-22, and 2026-11-27 with a heap guard (a base destroyed under a second reference, its form id given to
  a new NPC 10 ms later).*
- **E3. A name is the reference's own text, else its base's.** `TESObjectREFR::GetDisplayFullName` 19781 is what the
  crosshair, the activate text, the enemy's health bar, barter and dialogue read. A quest's alias names a reference
  in the game that runs the quest (24011 sets, 24012 clears). A base's name is in its save data only once the race
  menu named it (24387, change flag 0x20, set by 52415). *Read (IDA, 1.7.104, noted 2026-11-05). Measured on
  the duo: a player's character nobody renamed carried no such flag.*
  When `TESQuest::ForceRefIntoAlias` (25052) fills an alias with flag `0x100` (stores text),
  `TESQuestInstanceData::StoreAliasText` (23894) and `TESQuest::ClearAliasNameCaches` (25111) call
  `ExtraTextDisplayData::ClearCachedName` (12769) on every reference alias with a display name, emptying its cached
  string (`+0x10`). On the next `ExtraTextDisplayData::GetDisplayName` (12768), `GenerateName` (12775) regenerates a
  quest alias's message name from its message, whereas a custom name (no message, no quest, instance `-2`) has only
  that cache and reads back empty (`""`), which `CrosshairPickData::CanPickRef` (26130) refuses to pick. *Read (IDA,
  1.7.104, 2026-11-23, `names.md`, "A stores-text alias's fill empties a custom name"). Measured 2026-11-23
  (`party-buys-horse-host`: a custom-named horse read `""` after Stables filled alias `PlayersHorse` and the crosshair
  ignored it).*
- **E4. A player's face tints are not in its NPC record, and a head keeps none.** With
  `bUseFaceGenPreprocessedHeads` on (the default) the engine renders tint masks at run time for its own player
  only, from `PlayerCharacter` (26838, 27040); any other NPC gets its base's FaceTint file, found through the plugin
  of its face (24728, 24708), and a base made in play has none: a black face. Each build of an actor's 3D makes a
  new head and face material (39395, `TESNPC::BuildHead` 24731), attached on the loader thread for a queued actor
  (13108). *Read 2026-11-08 and 2026-12-04 (IDA, 1.7.104). Measured 2026-11-09 (`guest-changes-looks-in-session`): a
  player's base holds no tint layers, its `PlayerCharacter` 34 masks.*
  A player's tint masks belong to its race and sex: they point at the race's tint layers for its sex, 40696 builds
  them again from the race at default colours (40697 then takes an NPC's tint layers), and masks loaded from a save
  have type 0, so only a mask's texture says which it is. *Stated in `save-game.md`, "The player in a save" (found
  2026-10-24 by `guest-makes-character-then-joins`), not said how.* `TESNPC::BuildHead` builds from the base's own
  head parts unless `TESNPC::HasOverlays` 24790 holds (`overlayRace`, `+0x1E8`, set and not its race, `+0x158`): then
  from the base's overlays (24791, 24792), as a vampire keeps its old face. *Stated in `copy-face-tints.md`, "Which
  head part is the face" (a note of 2026-11-08, its engine path read in IDA, 1.7.104), not said how for this part;
  measured there (`guest-changes-looks-in-session`): a vampire's face looked up by its own part had no geometry.*
- **E5. What the hands hold is kept apart from what is marked worn,** and either changes without the other
  (`AIProcess::equippedObjects`; `ExtraWorn`, `ExtraWornLeft`). An equip fills each hand the item's slot covers
  (38929, 39192): a torch always the left (17619). A 3D load fills hands by the mark's side, not the item's slot,
  and clears none (24725, 24736). *Read (IDA, 1.7.104, `hand-slots.md`, date not recorded); the torch and a bow in
  both hands measured 2026-11-23.* A build of an NPC's 3D can also clear its worn marks and put its own outfit on
  (39395, 16100). *Measured (call stacks, 2026-10-30); what started that build was not established.*
  Passing no slot to `ActorEquipManager::EquipObject` (38894) defaults a weapon to `RightHand` (38911), which `38926`
  keeps for a race with flags bit 30 even for a two-handed weapon whose own slot is `BothHands` (`0x13F45`), whereas
  passing `BothHands` explicitly is kept by `38929`. `ActorEquipManager::EquipSpell` (38928) puts a spell into
  `AIProcess::equippedObjects` (`ActorProcess::AddEquippedObject` 39192) only when the actor has a process
  (`Actor+0xF8`), while selecting it (`Actor::SelectSpell` 38826) either way; `Actor::Set3D(null)` (37178) reverts
  selected spells and reloading 3D re-equips nothing. *Read (IDA, 1.7.104, `hand-slots.md`, "The equip", date not
  recorded; and 2026-11-07, `copy-hand-spells.md`, "Selected, not held"). Empty hand with selected spell measured
  2026-11-07 (`copy-keeps-spell-after-party-travel`).* `ActorEquipManager::EquipObject` (38894) does not ask
  whether the actor carries the item: `Character::MarkEquippedWorn` (38001) counts it and at 0 marks nothing worn and
  sends no equip event, though 38929 has by then put an item with an equip slot into the hands of an actor with a
  process. *Read (IDA, 1.7.104, 2026-12-11, `inventory-changes.md`, "Equipping an item the actor does not carry").*
- **E6. A disabled or deleted reference gets no 3D, and a game frees actors whose cell it has not loaded.**
  `TESObjectREFR::Load3D` 19727 returns null for either flag first. `UpdateProcessLevel` 37501 gives up a
  non-persistent actor below high process whose cell is not loaded; a cell's unload frees its references except
  persistent ones and those not from an ESM (19113, 19230). *Read 2026-11-07 (IDA, 1.7.104). Measured 2026-11-06
  and 2026-11-07: a guard that followed to a cell one game had not loaded no longer existed there.*
  A cell's unload (`19113`, `19230`) frees disabled non-persistent references as well. Dynamic persistence is
  owner-counted in `ExtraPromotedRef`: `BGSDynamicPersistenceManager::PromoteReference` (15330) adds an owner and sets
  the persistent flag (`19597`), refusing some references, and `DemoteReference` (15331) removes an owner (`12059`)
  and, when none remain on a reference not originally persistent in its plugin (`19596`), clears persistence (`19597`)
  and saves and collects it (`StoreChangesOnUnload` 35570, `GarbageCollector::Add` 36459) if its cell is missing or
  detached. Outdoors, `Character::UpdateCellAttachment` (37352, called from `UpdateAI` 37347) moves an actor into the
  cell it stands in; while an actor's parent cell is detached, `Character::GetDesiredProcessLevel` (37503) caps it at
  level 1 (below high process). *Read (IDA, 1.7.104, 2026-11-07 and 2026-12-05, `copy-lifecycle.md`, "A held copy and
  a quest alias"). Measured 2026-11-07 (a disabled guard freed on cell unload), 2026-11-22 (`actor-ai-and-copies.md`,
  "A copy in a detached cell is never moved to its new one": an actor in a detached cell stayed at process level 1
  with 0 calls to `37352`), and 2026-12-05 (a demoted wolf collected at once).* A persistent outdoor reference outside
  the loaded cells can have no parent cell, only its worldspace: when an exterior cell (not the worldspace's
  persistent one) is destroyed, its persistent references are left alive with no parent cell (19410, 19468), and
  `GetWorldSpace` (19816) then answers the worldspace of the reference's `ExtraPersistentCell` (19817). *Read (IDA,
  1.7.104, 2026-12-11, `copy-lifecycle.md`, "A reference's place when it is not loaded"); when an unloaded cell is
  destroyed not read. Measured (same note, date not recorded): Olava and Skulvar with cell 0 and a worldspace.*
- **E7. Every game runs every NPC it has, on its own clock.** `Character::UpdateAI` 37347 is called at each process
  level (41369, 41305, 41304, 41302), so a persistent NPC outside the loaded area walks its schedule. *Read
  2026-11-09 (IDA, 1.7.104). Measured the same day: two NPCs walked into Whiterun on one game only.*
- **E8. A summon or a script's actor is made in the game that runs the effect or the script.**
  `SummonCreatureEffect` creates the actor from its update (34992, `CreateSummon` 34993) and ends it at its finish
  (34991); `PlaceAtMe` 56203 and `PlaceActorAtMe` 56204 create theirs directly; all through 13723. *Read 2026-11-21
  (IDA, 1.7.104). Measured the same day: a game's own familiar under a form id of its own, gone with the spell's
  60 s.*
- **E9. Loading a save over a deleted plugin-placed NPC can crash in cell attachment.** During `LoadGame` (`35600` →
  deferred change-form load `35604` → `TESObjectCELL` `19032`), a plugin-placed `Character` flagged `kDeleted` and
  disabled with no parent cell caused `19032` to call virtual function `+0x120` on a freed cell. *Measured 2026-10-30
  (1.6.1170, `2026-10-30-deleted-placed-ref-load.md`, "Observed failure", two crashes in `follower-anchor-saved`;
  `19032` disassembled on 1.6.1170; not reproduced in vanilla or shorter runs, and what freed the cell was not
  established).*
- **E10. A newly loaded Vampire Lord is not levitating by default and lacks its body piece unless equipped.** When a
  Vampire Lord loads, its default animation state is non-levitating even if the `isLevitating` animation variable is
  set, according to the old `LevitationToggle` comment in `Code/hooks/ItemCalls.cpp`. Dawnguard equips
  `DLC1ClothesVampireLordArmor` (local 011A84) separately from the race's default skin, then removes it
  on return. *Read in the [Dawnguard records and transformation script](../../re/systems/actor-ai-and-copies.md#transformed-player-clothing-and-face-materials-steam-17104-2026-12-12).
  The levitation observation still needs visual confirmation.*
- **E11. `Actor::AddSpell` casts an added ability onto the actor.** `Actor::AddSpell` (38716), given a permanent spell
  (`MagicItem::IsPermanent`) whose effects the actor does not hold yet, casts it on the actor at once through the
  actor's instant caster, and then records the spell in `Actor::addedSpells` unless the actor already has it. *Read
  (IDA, 1.7.104, 2026-12-11, `actor-values.md`, "Adding a spell casts an ability; an invisibility's end").*
- **E12. An ending invisibility shows the actor only if its actor value is then 0 or less.**
  `InvisibilityEffect::Finish` (34370) runs `ValueModifierEffect`'s finish (35085), then reads the actor's value of
  the effect's actor value: at 0 or less it clears the refraction and updates the actor's alpha; above 0 it only sets
  a refraction for that value and the actor stays unseen. *Read (IDA, 1.7.104, 2026-12-11, `actor-values.md`, "Adding
  a spell casts an ability; an invisibility's end").*
- **E13. Package slots, creation, and interrupt storage have strict engine invariants.** `Actor::GetCurrentPackage`
  (37399) reads `AIProcess::currentPackage.package`, falling back to `ExtraPackage` when the running slot holds an
  interrupt package (procedure types `0x14`–`0x26` except `0x1A` and `0x1E`, including do-nothing); interrupt packages
  store `ExtraPackage` (`0x19`) and `ExtraPackageData` (`0x6C`) together (`AIProcess::StorePackageInExtra` 39186), and
  saving a reference with non-null `ExtraPackageData` but no `ExtraPackage` crashes `CustomActorPackageData::SaveGame`
  (42528) → `TESPackage::GetCustomTemplate` (29555). `TESPackage::CreatePackage` (29496) leaves procedure type
  (`+0xD8`) at `-1`, which `GetCurrentAIProcedure` (21521) and `CheckForNewPackageDefault` (39213) index unchecked
  unless filled by `TESPackage::FillProcedureType` (29582) (as `Actor::InitiateDoNothingPackage` 37402 and
  `Actor::PutCreatedPackage` 37570 do). `CheckForNewPackageDefault` (39213) picks no new package while a
  delete-when-done do-nothing package (type 27, `packFlags & 4`) stays in the running slot until
  `Actor::EndInterruptPackage` (37474) clears it, and every package entering an actor's slot passes through
  `ActorPackage::InitFromPackage` (38959) (or `PutCreatedPackage` 37570 for engine-created packages). *Read (IDA,
  1.7.104, 2026-10-22, 2026-11-02, 2026-11-06, and 2026-12-03, `actor-ai-and-copies.md`, "The cut", "The package and
  the other AI state fields", "Empty copied packages", and "A copy's stored package"). Measured 2026-11-06
  (`crash-2026-11-06-14-31-22`), 2026-11-07 (Lucan standing still 38 s on a delete-when-done do-nothing package), and
  2026-12-03 (`copy-unloads-with-stored-package`).* `Actor::PutCreatedPackage` 37570 does nothing for an actor with
  no process or one flagged getting on or off a mount (`flags2` 0x8), and `Actor::InitiateDoNothingPackage` 37402
  makes its package only in high or middle-high process. *Read (IDA, 1.7.104, 2026-12-11, `actor-ai-and-copies.md`,
  "When a created package is refused").*
- **E14. An actor's alpha lives on its middle-high process and encodes instant snaps above `1.5`.**
  `MiddleProcess::alphaMult` (`+0x2C8`, initialized to `1.0f` by 40098, read by `ActorProcess::GetAlpha` 39960 and
  written by `ActorProcess::SetAlpha` 39961) exists only once the actor has a middle-high process.
  `papyrus::Actor::SetAlpha` (54746) and console `SetActorAlpha` (22391) encode `!abFade` (instant snap) as
  `clamp(alpha, 0.0, 1.0) + 2.0f`; `Actor::UpdateAlpha` (38721) and `BSFadeNode::UpdateFade` (105486) snap
  `currentFade` immediately to `alpha - 2.0f` when `> 1.5f` instead of fading (and `ShaderReferenceEffect::Update`
  34913 subtracts `2.0f` when `> 1.9f`). *Read (IDA, 1.7.104 and 1.6.1170, 2026-12-01, `actor-state.md`, "Actor
  alpha"). Measured (QASmoke NPC Eurydice showing `2.25` vs `1.0`).*
- **E15. A write to the Dragon Souls value announces a soul.** Actor value 133 has an update sink of its own (38505,
  reached from `Actor::SendActorValueUpdate` 38470 in the same call as the write): a gain shows the HUD's "Dragon
  Soul Acquired" message and sends `DragonSoulsGained`; a loss does neither. *Read (IDA, 1.7.104, 2026-12-11,
  `actor-values.md`, "The Dragon Souls value's sink").*
- **E16. A race switch resets the actor, not only its race.** `Actor::SwitchRace` 37925 returns at once for the race
  the actor has (`+0x1F8`) and for a dead actor. `TESNPC::SetRaceForm` 24669 does nothing when the base already has
  that race; when it sets it, the actor's state is zeroed (`ActorState::ResetForResurrect` 38989: weapon state 0,
  sheathed) and what it was using is let go. Either way the damaged flags of its values are worked out again
  (38480), its permanent magic is cast (`CastPermanentMagic` 38753), its magic and regeneration updated (38785),
  and it gets a new graph. *Read (IDA, 1.7.104, 2026-11-28, `actor-state.md`, "A race switch and a copy's hands");
  the new graph measured, which call builds it not read.* Unless asked to keep the original, the switch also runs
  the actor's `InitValues` (37922): an auto-calc NPC's base gets its skills and its health, magicka and stamina
  worked out again from the new race and its class (24765); for any actor the cached values are reset. *Read (IDA,
  1.7.104, 2026-12-11, `actor-state.md`, "A race switch and a copy's hands").*
- **E17. An NPC base's save data holds only the sections its change flags name.** `TESNPC::SaveGame` 24777 writes
  by change flag. *Stated in `save-game.md`, "The player in a save" (2026-10-24), not said how.* A new base loaded
  from such data starts with no race, class, combat style or default outfit (`TESNPC::InitializeData` 24659), and
  `TESNPC::LoadGame` 24778 reads its class and race only under their change flags (0x400, 0x2000000). *Read (IDA,
  1.7.104, 2026-12-11, `save-game.md`, "The player in a save").* Its attack data and spell list start empty the
  same way: the constructor leaves both with no data, and 24659 writes neither. *Read (same note); where a load
  fills them not read.*
- **E18. An actor placed in play raised no loaded event when its 3D came.** No `TESObjectLoadedEvent` was seen for
  the 3D of an actor the mod had placed and queued itself (a familiar's and a bandit's alike); where the engine
  sends that event was not found. *Measured 2026-11-21 (`summons.md`, "A copy's effect visuals at its spawn"); not
  measured for an actor Skyrim places.*

Not listed: what a deleted speaker does to a conversation (37541, dialogue's); a draw or a sheathe the graph refuses
([animation](animation.md)'s E15); that another mod (po3_FEC) copies the first bytes of `TESNPC::UpdateHeadState`
24724 (`hook-coexistence.md`). The first two belong to other files; the third limits how a head's build is noticed,
not what a player sees.
