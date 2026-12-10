# A player's own game first

One of the general rules: every feature leans on it, and it is written once, here. It says what a player's own
actions are to the player who does them: they answer on that player's game as in single player, and what the player
saw happen there is what happened. [The same on every game](same-on-every-game.md) R4 says whose game is right about
what; this rule says what follows for the player who acts.

## Requirements

A player's own action is what it does with its own character, its hands and its screen. Every requirement holds for
the host's player as for a guest's (R6).

- **R1. A player's own action answers at once on that player's game.** Moving, jumping, looking and turning; drawing
  and sheathing; a swing, a block, a bash, a shot, a cast, a shout; pushing, grabbing, carrying, dragging and
  letting go of an object; a door, a plain lever, a lock being picked; a drop; a kill move; getting on a free
  horse; its own menus and what it does in them with what it carries (wearing, drinking, buying, selling). Each
  starts on the frame it would with nobody else playing, whatever the connection. No other game is waited for, and
  the player is never held still, slowed or left without its controls for one. The party's own moments are the
  exception: a travel, a wait or a sleep, and time slowed for all ([travel](../features/travel.md) R1, R4, R6).
- **R2. Only what the shared world has to give may wait for the host's game.** A thing taken out of the world or put
  into it (from a chest, a body or a pocket, off the ground), a conversation and each line said in it, what a script
  does at a pull or a press, a place beside another player (a seat behind a rider), a wait or a sleep. While it
  waits the player plays on, and its game shows nothing as done that is not: the item is still listed, the line
  unsaid. The answer either does it or leaves everything as it was. A refusal whose cause the player cannot see
  says why, to that player alone.
- **R3. What a player saw happen is what happened.** In doubt the player is trusted.
  - *Its own blow* (a swing, a shot, a spell, a shout) hit whom it hit on its own game, and nobody it missed there.
  - *A blow at it* (an NPC's swing or shot, a trap, a falling rock) lands only if it reached its character on its
    own game. Its block counts, and so does its step aside.
  - *Between two players* both are trusted: whether the blow reached is as the attacker saw it; what it then costs
    the struck player (a block held up, its armour, a resistance) is as the struck player's game has it.
  - *What it pushed, knocked, threw or dragged* goes where it went on its own game and lies where it came to rest
    there ([physics](../features/physics.md)).
  - *A chance in its own attempt* (a pocket picked, being caught at it) is its own game's roll, made once.
  - *A kill move* its own game found room for plays, on the victim's game too.

  The trust is in what the player saw of its own deed, not in the rest of the world: what the blow does to an NPC
  from there on is [combat](../features/combat.md)'s and [magic](../features/magic.md)'s, and where the host's game
  itself puts an object (a script, the console) stands over a player's push.
- **R4. Of two players at one thing, one has it, and the other is as it was before.** One player moves an object,
  from its push or grab until the object has come to rest. One takes an item. At a step of a conversation the first
  pick stands. A horse has one driver, an actor is in one kill move. Every game agrees which of the two it is. The
  other's deed happens not at all ([once](once.md) R5): no item, no line, no price paid. If it had already begun on
  its own game (R1), it ends the way Skyrim itself ends such a thing (the pair breaks and the swing goes on as a
  plain one; the rider gets on, then off) and leaves the player standing, in control and with its menu usable.
- **R5. As in single player: nothing is taken back in front of the player.** An object a player moves goes as far, as
  fast and for as long as with nobody else playing; nothing jumps in a frame, shakes or moves untouched, and what
  rests stays at rest. The measure is a game with no session, not the other player's game. What its own action did
  stays done: an object is not put back or pulled elsewhere, a thing let go does not jump in flight or after it lands,
  a hit it saw land is not unmade, what it carries is not taken out of its hands, and its character is never moved,
  turned or snapped to a place by another game, but for the party's travel ([travel](../features/travel.md) R1 to R3).
  Only two things undo what a player saw: a deed that had begun at once and could not happen (another player was
  first, or the host's game cannot do it: a victim that cannot be paired, a place where an item cannot lie), which
  ends as R4 says; and what the host's game then does to the world for its own reasons.
- **R6. The host's player is a player like any other.** It is held to R1 to R5 as a guest's is, and in anything two
  players contest its action counts no more and no sooner: an NPC weighs its blows as it weighs a guest's, it
  cannot take what a guest holds, and reaching second for an item, a horse or a line it loses. What outranks a
  player is the host's game, the world, never the host's player.

## What may wait for the host's game

What the sources show waiting today, each accepted as it plays; what is never accepted is at the end. The feature
file named owns each.

- **An item taken from or put into a chest, a body or a pocket** ([items](../features/items.md) R1): the menu
  stays open and usable and the item stays listed until the host's game has moved it; a press on something gone
  takes nothing. Opening the container itself does not wait, and neither does a trade with a merchant.
- **A loose item picked up** ([items](../features/items.md)): it lies there until it is the player's. Reached for
  second, it is gone and the player gets nothing, with no word.
- **Starting a conversation** ([dialogue](../features/dialogue.md) R1): the menu opens once the host's game has
  started it. Refused (the NPC is fighting, the party is in another conversation), no menu opens and the chat says
  why.
- **A line picked** ([dialogue](../features/dialogue.md) R5): it is said when the host's game says it, and the next
  list follows; the list stays meanwhile. Picked second, nothing is said and the list is usable again; a line that
  is another player's to say is refused with a word in the chat.
- **A lever, a button or a chain that a script works** ([world](../features/world.md)): it moves when the host's
  game's script moves it. A lever or a door that Skyrim moves without a script does not wait (R1).
- **A seat behind another rider** ([mounts](../features/mounts.md) R2): seated once the host's game agrees; refused,
  the player stays standing.
- **A follower's trade** ([followers](../features/followers.md)): its menu opens once the host's game has opened the
  trade for this player. Whether a second player may trade meanwhile is asked there.
- **A wait or a sleep** ([travel](../features/travel.md) R4): the party's together. The hours pass once every game is
  ready, the host's player waiting like the rest.
- **A guest's own save or load** does not wait: it is refused at once and says why
  ([session](../features/session.md) R3).

Not waiting, but begun at once and undone when the host's game refuses it (R4, R5), accepted today and asked under
Open questions:

- **A kill move** ([kill moves](../features/kill-moves.md) R1, R2): the pair starts at the swing. Refused, the
  player's half ends and the swing goes on as a plain one; when two players' kill moves on each other crossed, the
  loser's blow does not land at all.
- **Getting on a horse** ([mounts](../features/mounts.md)): it starts at the press. Lost to another rider, the player
  gets on, then off, and stands; one not yet in the saddle just stays standing.
- **Dropping an item of the party's** where the host's game cannot let it lie
  ([the party's](../party/the-partys.md) R4): it is back in the player's inventory.

Never accepted, whatever waits or is refused: a player left crouched, frozen, in a pose or without a usable menu;
an object put back or snapped before the player who moved it; a player's own character jumping.

Checked by: R1 no test measures it. That a player's own game acts by itself before any answer shows only in passing:
`GameTests "[physics][mover]"` (a bump, a sword's knock, a carry and a drop move the guest's own object as its own
physics has it), `"[objects]"` (a lever furniture moves once on its puller's game, by that game's own engine),
`"[combat][kill-move][pair-hold]"` and `"[mounts][holds]"` (a kill move and a get-on that are refused had begun),
`"[items][loose]"` (a drop is on the dropper's game before the host's world has it), `"[dialogue][barter]"`, on the
duo `guest-bump-moves-host`, `guest-swing-moves-host`, `guest-throw-lands-where-thrown`, `client-melee-kill-credit`
(the first hit shows on the attacker's own game), `guest-lockpick-menu-builds-lock`, `load-door-not-replayed`,
`dialogue-guest-barter-return-accepts-choice`, `input-keyboard-draw`. R2 the waiting itself `GameTests
"[container-transfer]"`, `"[container-transfer][item-menu]"`, `"[items][loose]"`, `"[dialogue][dialogue-race]"`,
`"[objects]"` (the scripted lever), `"[mounts][passengers]"`, `"[followers][items]"`, `"[wait]"`, `HostAuthorityTests
"[Dialogue]"`, `"[Items]"`, `"[wait]"`, on the duo `dialogue-pick-reaches-host`, `chest-take-all`,
`guest-chest-list-follows-changes`, `host-chest-list-follows-changes`; a refusal that says why, to the asker alone
`HostAuthorityTests "[Dialogue]"`, `GameTests "[save]"`, `"[load]"`, on the duo `dialogue-refused-start`,
`dialogue-question-answered-by-who-can`, `guest-cannot-save`, `guest-cannot-load`. R3 a player's own blow `UnitTests
"[HitRules]"`, `GameTests "[combat]"`, `"[combat][friendly-fire]"`, on the duo `client-melee-kill-credit`,
`flames-client-hits-host-npc`, `friendly-fire-guest-lands-once`, `friendly-fire-host-lands-once`; a blow at a player
`UnitTests "[HitRules]"`, `GameTests "[traps]"` (a trap's touch), `"[traps][impact]"` (a falling body), on the duo
`spike_wall_hurts_both`, `scythes_hurt_both`, `guest-horse-in-trap`; what it moved `GameTests "[physics][mover]"`,
`"[physics][mover][corpse-drag]"`, on the duo `guest-throw-lands-where-thrown`, `guest-bump-moves-host`,
`guest-swing-moves-host`, `guest-drags-host-corpse`, `guest-bucket-trick`; its own attempt `GameTests
"[crime][pickpocket]"`, `"[world]"` (a guest's picked lock is the host's world's), on the duo
`guest-pickpockets-lucan`, `guest-lockpick-menu-builds-lock`; a kill move `GameTests
"[combat][friendly-fire][kill-move]"` (it plays on a victim's game that has no room at the mark); where the trust
stops `GameTests "[physics][mover]"` (the host's game places an object a guest's push still moves: it stays where the
host's game put it), `"[physics][placed]"`. R4 `GameTests "[container-transfer]"` (the last-item flows),
`"[items][loose]"`, `"[dialogue][dialogue-race]"`, `"[mounts][one-rider]"`, `"[mounts][holds]"`,
`"[combat][kill-move][pair-hold]"` (two guests' kill moves on one NPC), `"[combat][friendly-fire][kill-move]"`
(crossed kill moves, both games pick the same winner), `HostAuthorityTests "[Items]"`, `"[Physics]"`, `"[Dialogue]"`,
`"[Characters][mounts]"`, `"[busy]"`, on the duo `host-cannot-take-guest-hold`, `two-players-race-for-horse`,
`kill-moves-cross`, `dialogue-competing-picks-recover`, `dialogue-double-click-says-once`. R5 on the duo only for the
physics (the fast tests' physics is a stand-in, not Havok), twelve trials that hold a player's push, carry and drop to
a game with no session: `guest-push-like-vanilla`, `host-push-like-vanilla`, `guest-push-mixed-like-vanilla`,
`host-push-mixed-like-vanilla`, `guest-tavern-like-vanilla`, `host-tavern-like-vanilla`,
`guest-carries-into-pile-like-vanilla`, `host-carries-into-pile-like-vanilla`, `guest_drops_on_pile_like_vanilla`,
`guest_drops_on_bottles_like_vanilla`, `guest_drops_wheel_on_wheels_like_vanilla` and `guest_pile_release_falls`;
beside them, against the host's player doing the same to its own NPC, `guest-bucket-trick` with `host-bucket-trick`
and `guest-holds-into-npc` with `host-holds-into-npc`. What the trials compare
(`scripts/coop_harness/collision_metrics.py`, `actions/collisions.py`, the baseline in `baselines/collisions.json`):
for each object or pile, how far it moved, the way it went, for how long, its highest speed over five frames, the
furthest one frame took it beyond what its speed allows (a jump) and the frames whose move turned back on the one
before (shaking). The baseline is 20 or 40 rounds a trial in one game with no session; a metric's range is its lowest
to highest there, widened each way by a quarter of the spread, at least a floor (5 units, 0.3 s, 15 units/s) and a
tenth of the bound. A trial runs three rounds with two games: in each game the middle round is inside the range for
how far, how long and how fast; no round jumps further than the highest jump of any baseline trial (4.8 units) or
shakes more than its own trial's highest; both games rest each object within 2 units of each other; and the object let
go is never put to sleep while it moves. Nothing put back: `GameTests "[physics][mover]"` (a rest the host's game
still had is not put back on the mover; a pushed object is never faster on the host's game than the push made it,
slides and is not thrown), `"[physics][kept-rest]"` (an object the guest's physics keeps waking is kept at its rest,
never snapped), `"[physics][woken-still]"`, `UnitTests "[havok-step]"`, on the duo `guest-throw-lands-where-thrown`
(no jump after the let go), `host-sets-down-item`; a player's own character moved by nobody else `GameTests
"[join][join-placement]"`, on the duo `guest-arrival-leaves-host-in-place`, `dialogue-nobody-moves`,
`party-shares-a-horse` (no rider jumps as the horse changes hands); a deed that could not happen ending as Skyrim ends
it `GameTests "[combat][kill-move][pair-hold]"` (a kill move on an NPC that cannot be paired: its pair ends and the
swing is a plain one), `"[mounts][holds]"` (on, then off, standing on both games),
`"[container-transfer][party-items][drops]"` (the drop is back with its player), on the duo `frozen-wolf-kill-move`,
`two-players-race-for-horse` (never crouched). R6 `UnitTests "[party-aggro]"` (no bonus for the host's player),
`GameTests "[party-aggro][combat]"` (each player can draw an NPC off the other), `"[container-transfer]"` (the host
and a guest at the last item), `"[wait]"` (the host's wait is held for a slow guest), `HostAuthorityTests
"[Dialogue]"` (the host's player too is refused a line that is not its own), on the duo `party-aggro-host-first`,
`host-cannot-take-guest-hold`, `dialogue-question-answered-by-who-can`, and the four `host-*-like-vanilla` trials,
which hold the host's own push to the same baseline.

Nothing checks: for R1, how soon anything answers. No test puts a slow connection under a player's own swing, cast,
jump or grab and looks at that player's game, and nothing compares a press's delay with a game with no session
(`press_to_motion` measures it by hand, E1); nothing checks that a door opens at once for the player who opened it
(the flows wait only for the host's). For R2, that the player keeps its controls while it waits; how long a wait lasts
or what shows during it (the ride and conversation flows delay the answer to see who is first, not what the one
waiting sees); a word to the player who reached second for an item, a horse or a kill move; and whether a follower's
trade is one player's at a time (a survey note says refused, a fast test has two trade at once). For R3, a block or a
dodge, by anyone against anything; a miss (a blow that reached on one game and not on the other); an NPC's swing that
reached a player on the host's game alone, on the duo; a hit the host's game would refuse after the player saw it
land; and for what the world does to a player with no actor behind it the checks go both ways: a trap's touch and a
falling body are the struck player's own game's, a hazard's, an explosion's or an object's dart's effect is as the
host's game judged it (`GameTests "[traps]"`). For R4, two players at one item on the duo; one mover for an object
that was pushed and still moves, where a fast test has the later push take it (`GameTests "[physics][mover]"`, "the
last toucher has it"); two players at one door, lever, bed or chair, or buying a merchant's last item; which of two
presses made at the same moment stands, beyond the one that reached the host's game first. For R5, single player as
the measure of anything but loose objects (a swing's timing, a cast, a jump, a kill move); on any game with more than
one guest; that what a player carries is never taken from it after it showed there; and the trials themselves fail now
and then (`docs/bugs.md`, "Physics against vanilla": an object put back in one frame, a snap of 6 to 13 units in a
pile, rests 2 to 15 units apart; "A passenger jumps 57 units as it takes the reins"). For R6, that the host's player
loses when it reaches second for an item or a line (the flows check only that one of the two has it), and the cases
where the sources favour the host's player (Open questions).

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen in the games),
or stated in a note that does not say how. Only what Skyrim does inside a player's own action that bears on when it
answers and who saw it.

- **E1. A press is acted on in its own game, in the frame that reads it.** `BSInputDeviceManager::PollInputDevices`
  68617 runs once a frame, maps the keys (68542) and sends them (68655) to `PlayerControls` (42338), whose handlers
  act in that call: attack and block 42421, ready weapon 42428, activate 42420. Nothing on the path asks anyone
  else. *Read (IDA, 1.6.1170, 2026-10-11, `input.md`); 42420 read 2026-11-13 (`physics.md`, "Grabbing").* A press
  during an animation is ignored, a player's too. *Measured 2026-10-11 (`input.md`).* From a press to the character
  moving took 2 frames in a game without the mod, 2 on a guest's and 2 to 3 on the host's. *Measured
  (`docs/design/repro-mcp.md`, "Phase 2, as built", date not recorded).*
- **E2. A player's push, grab and let go act on a body inside its own game's physics step.** Its character's proxy
  gives a body it walks into an impulse each step (79133); a held Activate sets springs on the body under the
  crosshair (`StartGrabObject` 40552, `CreateMouseSprings` 40555); the let go only removes them and wakes the body,
  its speed untouched (`DestroyMouseSprings` 40557). *79133 and 40552 checked 2026-10-24, 40555 read 2026-11-13,
  40557 read 2026-11-14 (IDA, `physics.md`).* A body something else moves by keyframe takes none of these, and a
  held Activate whose grab was refused picks the object up on release ([physics](../features/physics.md)'s E3). The
  character itself is placed by its own game's character step ([movement](../features/movement.md)'s E1).
- **E3. A swing's hit is found and dealt in one call, on the game playing the swing.** The clip's `HitFrame` event
  (42828) picks whom the swing reaches (47272) and runs `DealDamage` 38627, `ProcessHit` 38586 and `DoDamage` 37335
  there, with the reaction, the script's hit event and the attacker's experience made along the way
  ([combat](../features/combat.md)'s E1 to E3). *Read 2026-11-27 and 2026-12-07 (IDA, 1.7.104, `combat-damage.md`,
  `player-mount.md`). Measured 2026-12-08: a game where the hit was stopped at 38627 or 38586 raised no hit event.*
- **E4. A kill move starts at the press, and Skyrim can be asked first.** The attack input performs an action whose
  selection picks the kill move, and `PerformAction` 38949 starts the pair in the same call; in query mode 38949
  picks and performs nothing, and the same action passed again performs what was picked. A refused pair falls back
  to a plain swing in the player's controls (42350). *Read 2026-11-20, 2026-12-07 and 2026-12-10; the query mode is
  not measured ([kill moves](../features/kill-moves.md)'s E1 to E3).*
- **E5. An activation and a menu's action do their work in the call the press makes.**
  `TESObjectREFR::ActivateRef` 19796 runs the world's half and opens the player's menu together
  ([world](../features/world.md)'s E1); a picked lock is unlocked and its door activated by the menu itself
  (`LockpickingMenu::Unlock` 51968); a pickpocket's chance is rolled inside the menu's take
  (`PlayerCharacter::AttemptPickpocket` 40654, the chance from 26379), and a failed roll moves nothing and raises
  the alarm there; a merchant's sale and purchase move the item and the gold in the menu's call (50951, 13771). An
  open item menu is not told of a change made outside it ([items](../features/items.md)'s E8). *19796 read
  2026-11-20 (IDA, 1.7.104, `activation.md`); 51968 read (`lockpicking.md`, date not recorded); 40654 read
  2026-11-08 (`crime.md`); 50951 and 13771 read 2026-12-04 and 2026-12-05 (`inventory-changes.md`).*
- **E6. Skyrim's own get-off refuses during a get-on.** `Actor::Dismount` 37906 returns while the getting-on flag is
  set (37905 sets it on rider and horse, 42881 clears it), and the rider's own clip runs on after the flag clears.
  A forced stop in that time (`StopRidingQuick` 38705) ends the ride but not the clip. *Read and measured 2026-12-06
  (IDA, 1.7.104, `mounts.md`, "A ride the host refuses"): stopped while the clip ran, the player stayed crouched in
  3 of 3 runs.*
- **E7. Havok does not repeat itself, in one game alone.** The same push, carry or drop in a game with no session
  ends differently run to run: one round is outside another twenty rounds' ranges about one time in five, and two
  samples of twenty rounds had 3 to 13 rounds of one outside the other's. *Measured 2026-11-15 to 2026-11-22
  (`scripts/coop_harness/collision_metrics.py`, `baselines/collisions.json`).* Skyrim steps its physics by 1/60 s
  whatever the frame rate (77850), so above 60 frames a second resting objects wake and creep in single player too.
  *Stated in `physics.md` ("Havok's step", 2026-11-01), not said read; measured there: with the step 2.4 frames
  long, 26 more objects in one inn stayed awake and one moved 114 units in a minute.* Awake is not moving
  ([physics](../features/physics.md)'s E2).

Not listed, said in the feature files: where an NPC's swing picks its target ([combat](../features/combat.md)'s
E2, E4); a conversation being one game's own, with its own player ([dialogue](../features/dialogue.md)'s E1, E3);
Skyrim's limits on an actor in a kill move ([kill moves](../features/kill-moves.md)'s E4); a blast's random push
([physics](../features/physics.md)'s E4). No note reads how Skyrim judges a block, or a critical hit.

## Open questions

- **A dodge, and a block's moment.** Between two players the attacker's view of whether its blow reached stands
  today, so a struck player's step aside is lost ([between players](../party/between-players.md)). Is that the
  rule? And is the shield up as the struck player's game had it when the blow arrived there, or as the attacker saw
  it?
- **Begun and undone.** A kill move and a get-on start at the press and can be undone before the player's eyes when
  another player was first. Accepted as they play today, or should the player's game ask first where Skyrim allows
  it (E4), at the price of the press answering later? And is the player told why its deed ended?
- **How long a wait may be.** Nothing bounds it and nothing shows it: over a slow connection a take or a pick just
  answers late. Is there a delay past which it is a fault, and should the player be shown that its press was heard?
- **Who is first.** Today the first to reach the host's game, so the host's player, whose press has no way to
  travel, wins every close race (`two-players-race-for-horse`). Should a guest's press count from when it was made?
- **Where the host's player is favoured.** Decided, and exceptions to R6 that stay: the story's message box is the
  host's to answer (2026-10-27), a forced conversation goes to the host's player when no player is nearer
  ([which player](../party/which-player.md) R1), and Skyrim's rolls use the host's player's level
  ([actors](../features/actors.md) R2). Still open: today the host talking to another NPC ends the party's
  conversation, where dialogue's R2 has any player refused. A fault?
- **What nobody decides between two players today.** A chair or a bed, a door toggled by two, a merchant's last item
  bought twice, and what the world does to a player with no actor behind it (a hazard or a dart is the host's
  game's to judge, a trap's touch the struck player's). One rule for each, as R3 and R4 have it?
