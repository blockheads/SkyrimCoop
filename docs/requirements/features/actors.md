# Actors

Who exists where: NPCs and players' characters being present on every game, being the same ones, and looking right
standing still. How they move, animate, fight and what they carry to trade are other files.

## The same on every game

What the general rules cover here ([the same on every game](../general/same-on-every-game.md),
[arriving later](../general/arriving-later.md), [once](../general/once.md)):

- **Which actors are there:** every NPC the host's game has and every player's character, each once. One enabled,
  summoned or placed appears on all; one disabled, deleted or gone elsewhere is gone from all.
- **Who each is:** where Skyrim rolls a leveled NPC or leveled wildlife, the one the host's game rolled.
- **How it looks:** race, sex, body, face, name, what it wears, what each hand holds, a werewolf's or vampire
  lord's form, how see-through it is.
- **What it is made of:** level, skills, perks; health, magicka, stamina and its other values; its factions.
- **What is on it:** its active effects, when each ends, what each makes of it (invisible, paralysed, calmed,
  behind a ward) and how each looks.
- **What it is doing:** drawn or sheathed, sneaking, seated, blocking; in combat or not, and whom it fights; the
  package an NPC runs.
- **Whether it lives:** alive, bleeding out, dead, turned to ash, raised.

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. Only the host's actors are shown.** None that a guest's own game placed, spawned or walked there. The party
  is kept together, so no player is where the host's game has nothing loaded.
- **R2. The host's roll is made with the host's player's level,** each time it rolls.
- **R3. Its looks survive its 3D being built again.**

Out of scope: looks that mods add (RaceMenu overlays, body morphs).

Checked by: the same on every game `GameTests "[copies]"`, `"[names]"`, `"[equipment]"`, `"[summon]"`,
`"[copy-looks]"`, `"[hand-spell]"`, `"[copy-level]"`, `"[perks]"`, `"[values]"`, `"[fortified-pools]"`,
`"[factions]"`, `"[actor-state]"`, `"[copy-combat]"`, `"[instant-visuals]"`, `HostAuthorityTests "[Characters]"`,
`"[Values]"`, `UnitTests "[OwnerEffects]"`, on the duo `names-in-every-case`, `guest-changes-looks-in-session`,
`npc-equipment-lifecycle`, `player-equipment-guest`, `client-beast-form-stays-client`, `party-shows-levels`,
`enchanted-npc-pools-match-owner`, `copy-holds-owners-factions`, `guest-summons-familiar`, `ability-stays-on-copy`,
`burning-shows-on-copy`, `copy-in-owners-combat`, `death-host-npc`, `reanimated-npc-stands-on-copies`; arriving later
`GameTests "[equipment]"` (the two joining flows), `"[copies]"`, `"[names]"`, `"[reanimate][join]"`, on the duo
`guest-joins-elsewhere`, `guest-makes-character-then-joins`, `hands-survive-reload-host-player`,
`reanimated-npc-kept-on-rejoin`; R1 `GameTests "[guest-own-npc]"`, on the duo `guest_shows_only_hosts_npcs`,
`guest-spawns-no-critters`, `host-ahead-npcs-reach-guest`; R2 `GameTests "[npc-choice]"`, `"[placed-identity]"`, on
the duo `leveled-placed-npc-is-hosts`, `wildlife-takes-hosts-pick`; R3 `GameTests "[outfit-rebuild]"`. Nothing
checks a roll the host's game makes again (R2: a cell's respawn); invisibility, paralysis, calm, fear or a ward on
another game; an essential or protected NPC going down and recovering, or an ash pile.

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
- **E4. A player's face tints are not in its NPC record, and a head keeps none.** With
  `bUseFaceGenPreprocessedHeads` on (the default) the engine renders tint masks at run time for its own player
  only, from `PlayerCharacter` (26838, 27040); any other NPC gets its base's FaceTint file, found through the plugin
  of its face (24728, 24708), and a base made in play has none: a black face. Each build of an actor's 3D makes a
  new head and face material (39395, `TESNPC::BuildHead` 24731), attached on the loader thread for a queued actor
  (13108). *Read 2026-11-08 and 2026-12-04 (IDA, 1.7.104). Measured 2026-11-09 (`guest-changes-looks-in-session`): a
  player's base holds no tint layers, its `PlayerCharacter` 34 masks.*
- **E5. What the hands hold is kept apart from what is marked worn,** and either changes without the other
  (`AIProcess::equippedObjects`; `ExtraWorn`, `ExtraWornLeft`). An equip fills each hand the item's slot covers
  (38929, 39192): a torch always the left (17619). A 3D load fills hands by the mark's side, not the item's slot,
  and clears none (24725, 24736). *Read (IDA, 1.7.104, `hand-slots.md`, date not recorded); the torch and a bow in
  both hands measured 2026-11-23.* A build of an NPC's 3D can also clear its worn marks and put its own outfit on
  (39395, 16100). *Measured (call stacks, 2026-10-30); what started that build was not established.*
- **E6. A disabled or deleted reference gets no 3D, and a game frees actors whose cell it has not loaded.**
  `TESObjectREFR::Load3D` 19727 returns null for either flag first. `UpdateProcessLevel` 37501 gives up a
  non-persistent actor below high process whose cell is not loaded; a cell's unload frees its references except
  persistent ones and those not from an ESM (19113, 19230). *Read 2026-11-07 (IDA, 1.7.104). Measured 2026-11-06
  and 2026-11-07: a guard that followed to a cell one game had not loaded no longer existed there.*
- **E7. Every game runs every NPC it has, on its own clock.** `Character::UpdateAI` 37347 is called at each process
  level (41369, 41305, 41304, 41302), so a persistent NPC outside the loaded area walks its schedule. *Read
  2026-11-09 (IDA, 1.7.104). Measured the same day: two NPCs walked into Whiterun on one game only.*
- **E8. A summon or a script's actor is made in the game that runs the effect or the script.**
  `SummonCreatureEffect` creates the actor from its update (34992, `CreateSummon` 34993) and ends it at its finish
  (34991); `PlaceAtMe` 56203 and `PlaceActorAtMe` 56204 create theirs directly; all through 13723. *Read 2026-11-21
  (IDA, 1.7.104). Measured the same day: a game's own familiar under a form id of its own, gone with the spell's
  60 s.*

Not listed: what a deleted speaker does to a conversation (37541, dialogue's), a race switch's new graph and weapon
state (37925, animation's), how an actor's alpha is stored (39961). Those belong to other files or constrain nothing
here.
