# Actors

Who exists where: NPCs and players' characters being present on every game, being the same ones, and looking right
standing still. How they move, animate, fight and what they carry to trade are other files.

## Requirements

Skyrim's own behaviour is the base (README, "The base"); these are only what playing together adds.

- **R1. The same actors are there on every game.** Where the party is, each game shows every NPC the host's game
  has there and every player's character, each once, and no other. One that is enabled, summoned or placed appears
  on all; one disabled, deleted or gone elsewhere is gone from all.
- **R2. It is the same actor on every game.** Where Skyrim rolls who an actor is (a leveled NPC, leveled wildlife),
  the host's roll stands, each time it rolls. Its level, skills and perks are the same on every game.
- **R3. It looks the same on every game.** Race, sex, body, face, name, what it wears, what each hand holds, a
  werewolf's or vampire lord's form. As soon as it changes, and still so after a game builds the actor's 3D again.
- **R4. An actor that appears is already as it is now.** For a player who joins late or again, a party arriving in
  an area, and after the host loads a save: not as the game's files or the player's own save have it.

Checked by: `GameTests "[copies]"`, `"[names]"`, `"[equipment]"`, `"[summon]"`, `HostAuthorityTests "[Characters]"`;
by requirement: R1 `[guest-own-npc]`, `[copies]`, `[summon]`, on the duo `guest_shows_only_hosts_npcs`,
`guest-spawns-no-critters`, `host-ahead-npcs-reach-guest`, `guest-summons-familiar`; R2 `[npc-choice]`,
`[placed-identity]`, `[copy-level]`, `[perks]`, on the duo `leveled-placed-npc-is-hosts`,
`wildlife-takes-hosts-pick`, `party-shows-levels`; R3 `[copy-looks]`, `[names]`, `[equipment]`,
`[outfit-rebuild]`, `[hand-spell]`, on the duo `names-in-every-case`, `guest-changes-looks-in-session`,
`npc-equipment-lifecycle`, `player-equipment-guest`, `client-beast-form-stays-client`; R4 `[equipment]` (the two
joining flows), `[copies]`, `[names]`, on the duo `guest-joins-elsewhere`, `guest-makes-character-then-joins`,
`hands-survive-reload-host-player`. Nothing checks a roll the host's game makes again (R2: a cell's respawn) or the
first moment an actor is seen (R4: the checks wait for it to be right).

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

## Open questions

- **A player away from the host:** R1 only says "where the party is". The party is kept together today; what a
  player sees in a place the host's game has not loaded was never stated.
- **Whose level scales the world:** the host's roll stands (R2), and Skyrim rolls with its own player's level. A
  low-level guest then meets the host's world; nobody decided that.
- **Which stats belong here:** R2 names level, skills and perks. Known spells, factions and the size of the health,
  magicka and stamina pools are left to magic, crime and combat; the sources do not draw the line.
- **Mods' looks** (RaceMenu overlays, body morphs, an outfit distributor): in R3, or out of scope?
- **The first moment (R4):** may an actor be seen undressed or with a default face for a frame before it is right?
  No source gives a limit.
