# World

The one shared world and its story: quests and the journal, what scripts do and whom they mean by "the player", and
the things players use in it (doors, locks, levers, traps, plants).

## Requirements

Skyrim's own behaviour is the base (README, "The base"); these are only what playing together adds. A quest's
dialogue and its cutscenes are dialogue's, the items a quest gives or counts are items', where a moved object lies
is physics', who exists is actors', a trap's blow is combat's and its flames magic's.

- **R1. There is one story, and every game shows it.** Which quests run, their stages, objectives and markers, who
  fills each role (a radiant quest's picks too), done or failed: the same on every game, in its journal as each
  stage is set. A joiner has it as it stands, nothing announced again. The map's custom marker is the party's one.
- **R2. Any player's deed is the player's.** What Skyrim waits for its player to do counts whichever player does it,
  once, in the one world: a kill, a hit, a lever pulled, a step on a plate or into a trigger, an item taken or
  handed in, a place reached, a thing crafted, a stage a player's own item sets.
- **R3. To a script, "the player" is the player who set it off.** What it then takes from, gives to, casts at,
  measures or moves is that player and no other: the statue fires at who walked in, the altar takes the sword of who
  offered it. A script nobody set off (a quest's timer) asks the party: the nearest player, any player seen.
- **R4. A script's work is done once.** However many games play, what a world script does (a stage set, an actor
  placed, a door opened, a spell cast) happens once and is the same for all. A script on one player's own body or
  screen (an effect on it, its beast form, a mod's menu) works for that player alone, as when playing alone.
- **R5. Every game has the world in the same state,** whatever changed it (a player, a script, an NPC): a door, a
  lock and its level, a lever's, chain's or puzzle ring's pose, a lid, a picked plant, a cut web, a reference
  enabled, disabled, moved or animated, a global variable. One use is one change; who joins or comes later finds it so.
- **R6. The world answers a guest as it answers the host.** A trap, a puzzle, a word wall or a trigger works for
  whichever player is at it, each time, also with the host's player far away or looking elsewhere. A trap, a statue
  or a hazard hurts the player in it, whoever set it off.
- **R7. What the story grants, the party gets.** A quest's skill experience, skill levels, perk points, perks and
  lasting raises go to every player, once each; what the story makes of the player (a spouse, a standing with an
  NPC) it makes of every player. What a player earns by its own doing (a persuasion's Speech) stays its own.
- **R8. What the story shows, every game shows.** A quest's notification, message box, fade or shake appears on
  every game; a box with choices is the host's player's to answer and closes for all with that answer. What one
  player's own action brings up shows on that player's game only.

Checked by: R1 `GameTests "[world][quests]"`, `"[world][write-events]"`, `"[world][actor-alias]"`, `"[shared]"`,
`HostAuthorityTests "[WorldState]"`, `UnitTests "[Quests]"`, on the duo `quest-stage-reaches-guest`,
`quest-roles-match-host`, `quest-fill-loads-on-guest`, `late-join-gets-quests`, `faendal-letter`,
`map-marker-reaches-everyone`; R2 `GameTests "[story]"`, `"[objects]"`, `"[item-events]"`, `UnitTests "[tags]"`,
`"[arrivals]"`, `HostAuthorityTests "[Story]"`, `"[Scripts]"`, on the duo `plate-counts-client`,
`vilkas-counts-client-hits`, `guest-script-stage-reaches-host`, `guest-location-change-starts-story`,
`guest-craft-raises-story`, `guest-items-reach-quest-count`, `guest-trips-platform-guard`; R3 `GameTests
"[questions]"`, `"[traps][effects]"`, `"[items-part]"`, `UnitTests "[party][route]"`, on the duo
`sword-box-asks-client`, `statue-fires-at-client`, `relief-takes-client-relics`, `ring-turns-for-client`; R4
`GameTests "[objects]"`, `"[summon]"`, `UnitTests "[own]"`, on the duo `death-stage-runs-once`,
`guest-spawns-no-critters`, `host-beast-form-stays-host`; R5 `GameTests "[world]"`, `"[objects]"`,
`"[traps][motion]"`, `HostAuthorityTests "[WorldState]"`, `"[objects]"`, `UnitTests "[world_state]"`, on the duo
`guest-pulls-lever-furniture`, `late-join-gets-ring-pose`, `guest-lockpick-menu-builds-lock`,
`guest-chest-lid-after-disable`, `world-changes-reach-guest`; R6 `GameTests "[traps]"`, `"[questions][sight]"`,
`UnitTests "[sight]"`, on the duo `spike-wall-hurts-both`, `scythes-hurt-both`, `darts-hurt-puller`,
`warehouse-traps-hurt-both`, `guest-reads-word-wall`; R7 `GameTests "[rewards]"`, `UnitTests "[rewards]"`,
`"[party][dragonborn]"`, `HostAuthorityTests "[Scripts][rewards]"`, on the duo `marriage-is-the-partys` alone; R8
`GameTests "[messages]"`, `"[cutscene][screen]"`, `"[questions][screen]"`, on the duo `story-box-host-answers`,
`player-stage-cutscene-reaches-party`, `player-moment-stays-theirs`. Nothing checks a quest completing or failing
on a guest or its markers (R1); a guest's kill or a book read moving a quest on (R2); a mod's menu script (R4); a
pull chain, an ore vein, or a plant or a cell that Skyrim resets (R5); a quest's experience or perk in the real
games (R7: the fast tests only).

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how.

- **E1. An activation's screen half is for this game's player only, and the rest runs for any actor.**
  `TESObjectREFR::ActivateRef` 19796 sends the activate event, then the base form's `Activate`: a door (17922), a
  container (17887), a book (17840) open their menu only for this game's player. For any other actor a load door
  moves it to the door's destination, a locked container is unlocked with no key, a book is picked up, and a plant
  (`TESProduceForm::Harvest` 14864) gives its produce and is marked harvested. *Read (IDA, 1.7.104, 2026-11-20,
  `activation.md`).*
- **E2. A lever furniture moves only for this game's player.** `TESFurniture::Activate` 17420 returns at once for
  any other activator; for the player it sends the pull to the lever's own graph, with no script's animation call.
  *Read (IDA, 2026-11-23, `activation.md`). Measured the same day (`guest-pulls-lever-furniture`, Bleak Falls
  Barrow's pillar lever).*
- **E3. A lock changes without a player, and not always on the door seen.** Every change ends in `AddLockChange`
  19512 on the reference that holds the lock: a load door with none of its own uses the door it leads to (20223),
  in another cell. NPCs lock and unlock the doors they own (39105, 39106), and scripts and cell jobs set locks as a
  cell loads. *The first two read (IDA, 1.7.104, 2026-11-20, `activation.md`); the cell-load callers stated in
  `guest-world-events.md`, not said how. Measured 2026-10-21 (the same note): one game's cell loads made 25 lock
  changes no player made.*
- **E4. Setting a stage does everything in the game that sets it; loading one does nothing.** `TESQuest::SetStage`
  25004 judges the stage's conditions against that game's player, completes or fails the quest with its notice,
  writes the journal and sends the stage event whose sink runs the stage's script (53987). A save's load
  (`TESQuest::LoadGame` 25030) only writes fields: no event, journal entry or notice. *Read (IDA, 1.6.1170,
  2026-10-20, `quest-apply.md`).*
- **E5. Every game starts quests by itself.** Story events (68 raise sites: an arrival, a kill, a craft, a script's)
  are queued by 32359; each frame `BGSStoryTeller::Update` 32483 walks the story tree (32372), its conditions
  judged with this game's player (32429, 32430), fills the picked quests' aliases (25048) and resets and starts
  them. *Read (IDA, 1.6.1170, 2026-10-20 and 2026-10-27, `story-manager.md`). Measured (the scenario now named
  `guest-location-change-starts-story`, date not recorded): two games arriving each started quests.*
- **E6. A quest's role can change with nothing recorded.** A script's fill or clear of an alias (25052, 25051)
  records no change; only a start's fill (25048) and a stop's clearing (25049) do, and `TESQuest::Reset` 25014 can
  clear stages and objectives with none. *Read (IDA, 1.6.1170, 2026-10-20 and 2026-10-23, `quest-apply.md`,
  `change-events.md`).*
- **E7. A script's "player" is this game's, and only it can look at a thing.** `Actor.HasLOS` 54698 and the sight
  registrations (53830) end in 53829: for this game's player its own camera's view and rays (40520), for any other
  actor only another actor as target, else false. *Read (IDA, 2026-11-27, `papyrus-guest-scripts.md`). Measured the
  same day on the duo: with a guest first at a word wall, nobody learned its word.* Scripts compare objects by
  handle (105220) and `Game.GetPlayer` is 55469: *stated in the same note, not said how.*
- **E8. One call at a time is inside a script object.** A call into an object another stack holds is suspended and
  tried again each update (104257, 104853, 104858); `Utility.Wait(0)` resumes at once without letting go (53934).
  *Measured 2026-11-27 (a word wall's loop: a second `OnUpdate` waited for as long as it was watched; the first
  player in kept the other's look from counting); the functions stated in `papyrus-guest-scripts.md`, not said
  how.*
- **E9. A trap is its script, and its script waits on what a game draws.** The engine deals no trap damage: a
  character's own step reports its trap contacts (80510, 26053), the trap's script hears them and calls
  `ProcessTrapHit` 56212. `PlayAnimationAndWait` 56206 waits for the graph's event, and an object's graph is stepped
  (19204) only while this game's camera has faded it in (19384). *Read (IDA, 1.7.104, 2026-11-23, `traps.md`).
  Measured the same day: with the host's player away, a spike wall swung once for eight steps on its plate.*

Not listed: the lockpicking menu's build on the main thread (51950), an open door's pose after a load (19757,
14297: an asset gap Skyrim shows alone too), how a destructible keeps its health (19526, 14158), where an enable, a
disable or a global's write ends (19800, 19801, 55923), a stale alias freed while it is walked (12728) and the map
marker's own functions (40535, 40536). Those are a menu's, the base, a crash's cause, or how a change is noticed,
not a limit on what a player sees.

## For other features

- `items.md`: an item a quest's alias holds is the party's: whoever takes it, every player carries it and the quest
  moves on; a quest's gold is the party's; an item a quest counts counts in any player's hands.
- `items.md`: a chest holds the same things on every game, one a script places too; an item a script takes from
  "the player" leaves the player it means.
- `crime.md`: a house the party buys is every player's home; a shop its keeper has opened is open to every player.
- `followers.md`: a horse the party buys is every player's; each player is named on the others' maps.
- `dialogue.md`: a cutscene takes every player's controls and gives them back, a joiner's too, and two at once each
  keep their own; a scene or a story's move that casts "the player" casts each game's own character; a quest
  started in play offers its lines on every game.
- `travel.md`: a load door takes through the player who used it and never another player's character; a script
  that moves a guest's player leads the party there; any player's sleep is the party's rest to the story.
- `mounts.md`: a trap that touches a ridden horse hurts it once.
- `tools.md`: a guest's console command on the world changes the host's world for everyone; one on its own player
  (a skill, a word) changes that player.

## Open questions

- **Places discovered.** Does one player's discovery put the place on every player's map, to fast travel to? No
  source or test says; the same for a dungeon marked cleared.
- **A book or a stone anyone can use.** The story's book (the Oghma Infinium) raises every player. Does a plain
  skill book one player reads raise the reader alone, and is it then spent for the others?
- **Two players at one thing at once** (a lever, a lock being picked, a puzzle): both, or one at a time? The
  sources only say one use is one change.
- **A reward that Skyrim scales by the player's level:** by the host's level, or each player's own? The tests give
  every player what the host's game granted.
- **Mods that listen to quests.** Skyrim's own journal is right on a guest; a mod counting quest starts and stops
  there can miss one (an open bug). Must a guest's game raise every quest event the host's does?
