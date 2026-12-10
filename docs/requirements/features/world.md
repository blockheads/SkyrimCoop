# World

The one shared world and its story: quests and the journal, what scripts do and whom they mean by "the player", and
the things players use in it (doors, locks, levers, traps, plants).

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **The story:** which quests run, their stages, objectives and markers, who fills each role, done or failed
  ([the party's](../party/the-partys.md) R1).
- **What the story puts on the screen:** a notification, a message box, a fade ([the party's](../party/the-partys.md)
  R10).
- **The world's objects:** a door, a lock, a lever's pose, a picked plant, a cut web, a reference enabled, disabled,
  moved or scaled.
- **Global variables.**
- **A script's work** is done once, however many games play ([once](../general/once.md)).
- **The world answers whichever player is at it** ([who the player is](../party/who-the-player-is.md) R1 to R3): a trap,
  a puzzle, a word wall or a trigger works for the player there, each time, also with the host's player far away
  or looking elsewhere.

## Requirements

None of its own: everything the world owes is the [general rules](../general/) and [the party](../party/) applied
to its things, as listed above.

Checked by: the same on every game `GameTests "[world]"`, `"[world][quests]"`, `"[objects]"`, `"[messages]"`,
`HostAuthorityTests "[WorldState]"`, on the duo `quest-stage-reaches-guest`, `quest-roles-match-host`,
`guest-pulls-lever-furniture`, `world-changes-reach-guest`; arriving later on the duo `late-join-gets-quests`,
`late-join-gets-ring-pose`; once `GameTests "[objects]"`, on the duo `death-stage-runs-once`,
`guest-spawns-no-critters`; whichever player is at it `GameTests "[traps]"`, `"[questions][sight]"`, on the duo
`spike_wall_hurts_both`, `scythes_hurt_both`, `guest-reads-word-wall`. Nothing checks a quest completing or failing on
a guest, a pull chain, an ore vein, or a plant Skyrim resets.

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

## Open questions

- **Two players at one thing at once** (a lever, a lock being picked, a puzzle): both, or one at a time?
