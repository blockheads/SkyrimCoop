# Arriving later

One of the general rules: every feature leans on it, and it is written once, here. It says what someone finds who was
not there when it happened. [The same on every game](same-on-every-game.md) says what is alike; this rule says it is
alike for whoever comes to it late, too.

## Requirements

Arriving later is: a player joining a session under way, or joining again; a guest whose connection dropped and came
back; the party travelling into an area; an actor or an object a game shows anew (its cell loaded, its 3D built
again, a dead player standing up); and every game at once, when the host loads a save. One rule for all of them.

- **R1. Whoever arrives finds everything as it is now.** What each feature lists under "The same on every game" is,
  for the arriver, as the others have it at that moment: not as the game's files have it, and not as the arriver's own
  game or save last had it, however long it was away. After the host's load, "now" is the loaded save on every game,
  and nothing from before the load is left on any. What is a player's own stays that player's
  ([each player's own](../party/each-players-own.md), [session](../features/session.md) R2 and R3).
- **R2. What is under way is under way for the arriver, at the point it has reached.** A fight, a conversation at its
  step, a spell being held, a ride, an NPC seated or in the middle of an animation, a summon or a raised body and
  whose it is, an effect that still runs, the story's hold on the controls, a slowed clock. The arriver is in the
  middle of it with everyone else, and it ends for the arriver when it ends for them.
- **R3. What is over is not played again for the arriver.** A line already spoken, a cast that has ended, a one-time
  effect, a death: the arriver finds what they left and is not shown them happening. The story is taken as it
  stands: nothing the party did before is announced, no stage's script runs, nothing is given a second time.
- **R4. An arrival changes nothing for those already there.** Nobody is moved, turned, pushed or stopped, and
  nothing is said, shown, given, run or started over on their games because someone arrived. All they notice is the
  arriver.
- **R5. Nothing that happens during an arrival is missed.** What changes while a game is still loading, or before
  the thing it concerns is there on that game, holds once it is, in the order it happened: an NPC that drew its
  weapon, was renamed or died meanwhile has done so when the arriver first sees it.
- **R6. A moment as the game's files have it is accepted,** until the host's game has said how a thing is. Then it
  is put right at once: not seen crossing to its place, sliding there, or playing through what it missed. The moment
  is for how a thing is; an actor the host's game does not have there is not shown at all
  ([actors](../features/actors.md) R1).

Checked by: R1 for a player joining or joining again `GameTests "[copies]"` (the joining flows),
`"[copies][session]"`, `"[equipment]"` (the two joining flows), `"[items]"` (a second guest), `"[world]"` (the join
and the away flows), `"[world][join]"`, `"[join][save-sync]"`, `"[shared][join]"`, `"[join][party-items]"`,
`"[join][dragonborn]"`,
`"[join][dragonborn][story-spells]"`, `"[items][potions]"`, `"[perks][values]"`,
`"[values][fortified-pools][fortified-record]"`, `"[physics][corpse-rest][ragdoll-part]"`, `"[traps][motion]"`,
`HostAuthorityTests "[Join]"`, `"[WorldState]"`, `"[Characters]"`, `"[Time]"`, `"[Weather]"`, `"[Player]"`,
`"[Recipes]"`, `"[records]"`, `"[crime]"` (the joiner's flow), on the duo `late-join-gets-quests`,
`late-join-gets-ring-pose`, `guest-joins-elsewhere`, `guest-brings-character-into-hosts-world`,
`guest-swaps-armor-after-join`, `names-in-every-case`; for the party arriving in an area `GameTests "[world]"` (a cell
a guest never loaded), `"[travel]"`, `"[wait][world]"`, `HostAuthorityTests "[Characters]"` (the Arriving cases),
`"[WorldState]"`, on the duo `seated-owner-copy-sits`, `copy_holds_furniture_prop`,
`copy-keeps-spell-after-party-travel`, `host-ahead-npcs-reach-guest`; for 3D built again `GameTests
"[copies][copy-looks]"`, `"[equipment][outfit-rebuild]"`, `"[equipment][hand-spell][travel]"`, `"[values]"`,
`"[death][values]"`, `"[ai][copies][furniture]"`, on the duo `ability-stays-on-copy`; for a player standing up again
`GameTests "[death]"`, `"[death][items]"`, `"[death][physics]"`, on the duo `revived-guest-gets-up`; for the host's
load `GameTests "[load][join]"`, `"[traps][motion][load]"`, `"[names]"`, `"[records][load][join]"`,
`"[records][load][join][magic]"`, `"[join][pick][load]"`, `"[death][join]"`, on the duo `host-quickloads-party`,
`host-menu-loads-party`, `host-loads-active-summon`, `guest_keeps_own_state_on_reload`, `death-wipe-host-loads`; for
a connection that came back `GameTests "[session]"` (each game has the other's player again), `"[crime]"` (the
reconnecting flow: the bounty). R2 a conversation `GameTests "[dialogue][join]"`, `HostAuthorityTests "[Join]"`,
`"[Dialogue]"`; a held spell `GameTests "[magic][join]"`; a ride `"[mounts][late-ride]"`,
`"[mounts][passengers][late-ride]"`, `HostAuthorityTests "[Characters][mounts]"`, `"[Characters][passengers]"`; an
animation `GameTests "[animation][replay-points]"`, `"[animation][replay-start]"` (mid-blend, mid-idle with its
props), `"[equipment][players][weapon-draw]"`, on the duo `seated-owner-copy-sits`, `copy_holds_furniture_prop`,
`npc-counter-copy-falls-back-in`; a summon, a raised body, a burning NPC `GameTests "[magic][summon]"`,
`"[death][reanimate][join]"`, on the duo `reanimated-npc-kept-on-rejoin`; the controls `GameTests "[cutscene][join]"`,
`HostAuthorityTests "[Join]"`; a slowed clock `HostAuthorityTests "[TimeScale]"`; a wiped party `GameTests
"[death][join]"`; a follower `"[followers][death][join]"`. R3 `GameTests "[magic][join]"` (the one-shot flow),
`"[copies][session]"` (a dead NPC is dead), `"[records][rewards][join]"`, `"[party-items]"` (the join flow),
`"[dialogue][dialogue-race]"` (a line heard once by a player who comes to the conversation), `HostAuthorityTests
"[Join]"` (a camera shake is not played for a joiner), `"[WorldState]"` (the quests, as a load), on the duo
`late-join-gets-quests` (no stage's script runs), `guest-joins-elsewhere`. R4 `GameTests "[join][join-placement]"`,
`"[load][join][arrival-stack]"`, `"[party-markers][session]"`, `"[party-items]"` (a key already carried), `UnitTests
"[arrival-stack]"`, `HostAuthorityTests "[Characters]"` (a joiner's arrival takes nobody along), on the duo
`guest-arrival-leaves-host-in-place`, `dialogue-guest-leaves-mid-line` (no line started over one still playing). R5
`GameTests "[copies][spawn-loading]"`, `"[names][copies]"`, `"[equipment][weapon-draw]"`, `"[objects]"` (the web
flows), `"[physics][placed]"`, `"[values]"`, `"[death][values]"`, `"[death][travel][death-after-travel]"`,
`HostAuthorityTests "[save][join]"` (a game still joining when the host loads), on the duo
`host-ahead-npcs-reach-guest`. R6 `GameTests "[copies][guest-own-npc]"`, on the duo `copies_keep_place_on_arrival`,
`actors-walk-after-arrival`, `guest_shows_only_hosts_npcs`. Each feature's own arriving-later checks are named in
its file's "Checked by".

Nothing checks, by kind of arrival: what a guest whose connection came back finds changed, or what becomes of what
it did while cut off (and no duo scenario drops a connection); after the host's load, the quests, containers and
doors on a guest, or anything that was under way at the save or at the load; an actor that comes back into view
after being out of sight or far off; on the duo, a second guest joining (it has two games). By what is under way:
a fight for a joiner (who fights whom, the compass, being in combat); a kill move (only the host's side,
`HostAuthorityTests "[busy]"`); a scene at its point; a shared wait or sleep; a fade, the camera or the music a
cutscene holds; how much time an effect has left; a line being spoken as a player joins the session; a door, a lever
or a trap mid-swing; a body mid-fall, an object in the air or in a player's hands, a shot in flight; a knockdown, a
get-up or a bleedout; a player dead or watching when another joins, short of a wipe; which NPCs have detected whom.
On the duo a held spell, a ride, a conversation and the controls are never joined into: those are in the fast tests
alone. For R3 nothing checks a sound, or how a body that died while the arriver was away comes to lie when its cell
loads (only a join beside it); for R4, that those already there see no notice, journal entry or item when someone
arrives, or that an arrival starts no quest; for R6, how long the moment is, or what is on screen during it.

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how. Only what makes arriving differ from having been there.

- **E1. A load in a running game is a revert, then the save's changes.** In `Thread::LoadGame_HookTarget` 35600
  every form the save lists is put back to its plugin state (`TESForm::Revert`), forms the running game changed that
  the save does not list too (`RevertFormsNotInSave` 35566), then each takes the save's data (`LoadGame`) and is
  finished (35567). *Read (IDA, 1.7.104, 2026-11-23, `save-game.md`, "Inside a load").*
- **E2. A quest's state taken from a save is fields, and nothing runs.** `TESQuest::LoadGame` 25030 writes each
  stage's done bit, the current stage, each objective's state, the quest's flags and its aliases: no event, journal
  entry or notice. Setting a stage (`TESQuest::SetStage` 25004) does all of those, in the game that sets it
  ([world](../features/world.md)'s E4). *Read (IDA, 1.6.1170, 2026-10-20, `quest-apply.md`).*
- **E3. A game sets a cell up by itself as it loads it.** It takes back the changes it stored when the cell
  unloaded (`StoreChangesOnUnload` 35570, `LoadStoredChanges` 35569), sends `TESCellFullyLoadedEvent` once per load
  (19146), on which the script machine walks the cell's references for `OnCellLoad` (53964), and its player's
  arrival in a new place queues a story event of its own (`PlayerCharacter::SetParentCell`, 32359). *35570 and
  35569 read (IDA, 1.6.1170, 2026-10-20, `form-state.md`); 19146 and 53964 read (the same note, date not
  recorded); the arrival read (IDA, 1.6.1170, 2026-10-27 and 2026-10-28, `story-manager.md`).* Scripts' `OnLoad`
  and the engine's cell jobs set locks as it loads. *Stated in `guest-world-events.md`, not said how; measured
  2026-10-21: one game's cell loads made 25 lock changes no player made.* What it rolls then is
  [actors](../features/actors.md)' E1 and [items](../features/items.md)' E1; the quests an arrival starts, world's
  E5.
- **E4. A build of 3D starts from what the reference records, with no motion.** `TESObjectREFR::Load3D` 19727 is
  what a cell's attach, an enable and a move all load through, and it gives a deleted or disabled reference none.
  An actor's makes a new head and fills its hands by the worn marks (actors' E4, E5). A door's or a lid's poses it
  at its open state at once, every time (`InitNonNPCAnimation` 19757 calling `SetOpenState` 14287 with snap): open
  or shut, never swinging. A loaded game shows an idle's props with no trigger replayed (`AnimationObjects::LoadGame`
  43580). *19727 read 2026-11-07 (IDA, 1.7.104, `copy-lifecycle.md`); 19757 and 14287 read 2026-12-06 (IDA, 1.7.104,
  `form-state.md`, "A snapped door"; measured there: a door a game loaded open stood 0.0114 rad short of where the
  game that opened it showed it; that a game with no session shows the same is stated, not said how); 43580 read
  2026-11-16 (IDA, 1.7.104, `animation-objects.md`).*
- **E5. Skyrim's own restore of an animation graph does not put it back mid-clip.** `SaveDataRestoreFunctor` 65149
  ends every running transition of a machine it has data for and starts the machine again; a machine without data
  goes to its start state. A machine starts in the state a graph variable names at the instant it activates
  (`ChooseStartStateId` 59405). *Read 2026-11-09 and 2026-11-07 (IDA, 1.7.104, `animation-replay-recovery.md`;
  [animation](../features/animation.md)'s E11 and E4).* A saved graph holds no clip times. *Stated in the same
  note, not said how.*
- **E6. A load replaces an actor's timed effects, and a look that does not persist is not shown again.**
  `LoadActiveEffectList` 34077 reverts and deletes every current effect before it reads the saved ones. An effect's
  look without the FX Persist flag plays once and ends by itself while the effect runs on (34769, 34913). *34077
  read 2026-11-23 (IDA, 1.7.104, `player-save-state.md`); the look read 2026-10-22 and 2026-12-03 (IDA,
  `change-events.md`, `reanimate.md`). Measured: Gift of Charity's shader ends while its hour runs
  ([magic](../features/magic.md)'s E8, E9).*
- **E7. A save does not hold all that a running game has.** A leveled actor's rolled base has empty save data
  (actors' E1); a script's fill or clear of a quest's alias records no change (25052, 25051: world's E6); a player's
  face tints are not in its NPC record (actors' E4). *The first measured 2026-10-30 and 2026-11-04
  (`leveled-placed-npc-is-hosts`); the second read (IDA, 1.6.1170, 2026-10-20 and 2026-10-23, `quest-apply.md`,
  `change-events.md`); the third read 2026-11-08 (IDA, 1.7.104, `copy-face-tints.md`).*

Not listed, said in the feature files: which references a game frees when it leaves a cell (actors' E6); where
Skyrim itself puts NPCs around a load ([movement](../features/movement.md)'s E8); what a save keeps of its player
(session's E5); a clip binding its file as it activates (animation's E6); how long a spoken line lasts
([dialogue](../features/dialogue.md)'s E7). No note reads what Skyrim's own load does with a fight, a scene or a
conversation that was under way at the save.

## Open questions

- **How long a moment is, and what it may show.** May the arriver's view open before the host's game has spoken for
  what is in sight, so that things settle while watched, or only once they are right? And does the moment cover
  only actors, or a door, a chest's contents and a loose object too?
- **Something caught in motion.** A door swinging, a body falling, an object in the air, a shot in flight, a kill
  move or a get-up half played: at the point it has reached, or at its end, as Skyrim poses a loaded door (E4)? And
  what can only be entered at its start (a spoken line, a sound, music): the rest of it, or nothing?
- **What was handed out once before the arriver came** (a key, a gift, a reward's levels, gold): asked in
  [the party's](../party/the-partys.md). The sources settle only that the arriver has what the party holds now: the
  quests, the items a quest holds, the words, the story's spells, the bounty, the marker.
- **A join as a deed.** Does a player arriving where the party already stands count as the player reaching that
  place ([who the player is](../party/who-the-player-is.md) R1), or does a join count for nothing in the story?
- **What a guest did while its connection was down** (an item taken, an NPC struck, a door opened on its own game):
  kept when it comes back, or undone?
- **Under way at the save.** After the host's load, must every game be back in the middle of what was under way
  when the save was made (a fight, a conversation, a ride), or only as far as Skyrim's own load puts the host back?
