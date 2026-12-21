# A player's own game first

One of the general rules: every feature leans on it, and it is written once, here. A player's own actions answer
on its own game as in single player, and what it saw happen there is what happened.
[The same on every game](same-on-every-game.md) R4 says whose game is right about what; this rule says what
follows for the player who acts.

## Requirements

A player's own action is what it does with its own character, its hands and its screen. Every rule holds for the
host's player as for a guest's (R5).

- **R1. A player's own action answers at once.** Moving, fighting, casting, grabbing and carrying, a door or a plain
  lever, a lock, a drop, getting on a free horse, its own menus: each starts on the frame it would in single player,
  whatever the connection. The player is never held still, slowed or left without its controls waiting for another
  game. The exceptions are the party's own moments: a travel, a wait or a sleep, and time slowed for all
  ([travel](../features/travel.md) R1, [time](../features/time.md) R1, R3).
- **R2. Only what the shared world has to give may wait for the host's game.** Taking an item out of the world or
  putting one in, a conversation and its lines, what a script does at a press, a seat on another player's horse, a
  kill move (the swing itself starts at once; it becomes the kill move if the host's game answers in time, and is a
  plain swing if not), a wait or a sleep. Each feature file says which of its actions wait. While it waits the player
  plays on, and nothing is shown as done that is not (the item still listed, the line unsaid). The answer either does
  it or leaves everything as it was, and a refusal the player cannot see the cause of says why, to that player alone.
- **R3. What a player saw happen is what happened, and it stays done.** In doubt the player is trusted. Whose game
  judges a blow is the first of these that applies: players on one horse do not hit each other at all
  ([between players](../party/between-players.md) R2); a player's blow, at an NPC or at another player, is judged by
  the attacker's game; an NPC's blow at a player, and the world's (a trap, a hazard, a blast no player made, a
  falling body), by the struck player's game. So:
  - *its own blow* hit whom it hit on its own game, and nobody it missed there;
  - *an NPC's blow at it, or the world's,* lands only if it reached its character on its own game (its block
    counts);
  - *between two players,* the blow is as the attacker's game has it: whether it reached, whether it was blocked
    and what it costs (armour, a resistance). A side-step or a block the attacker's game did not show is lost, as
    in most online games. Both games then show the same one outcome;
  - *what it pushed, threw or dragged* goes where it went on its own game, as far and as fast as in single
    player, and rests where it came to rest there;
  - *a chance in its own attempt* (a pocket picked) is its own game's roll.

  Nothing it did is taken back in front of it: a hit it saw land is not unmade, an object is not put back or snapped,
  and its character is never moved or turned by another game, except by the party's travel. Only R4, and what the
  host's game then does to the world for its own reasons (a script, the console), can undo it; an object still in a
  player's hands stays there, but for an item another player picks up out of them
  ([physics](../features/physics.md) R2; **new**).
- **R4. Of two players at one thing, one has it, and the other is as it was before.** One holds an object, takes an
  item, picks a line at a step of a conversation, drives a horse, kills in a kill move. The first that can happen,
  in the order the host's game takes them, has it, and every game agrees; only that one changes anything the
  players share. The other's deed does not happen ([once](once.md) R1): no item, no line, no price, and the player
  is left standing, in control, its menu usable: never crouched, frozen or stuck in a pose. What it had begun on
  its own game (R1) ends as Skyrim ends a deed that cannot happen: a kill move lost to another player's is one
  plain swing, and the kill move's own blow is never dealt. The same holds for a chair, a bed, a door, a lever, a
  lock or a puzzle, and a merchant's last item (**new**): one player at a time.
- **R5. The host's player is a player like any other.** It is held to R1 to R4 as a guest's is, and in anything two
  players contest its action counts no more: an NPC weighs its blows as it weighs a guest's, and it cannot grab what a
  guest is carrying. What outranks a player is the host's game, never the host's player. The exceptions, each owned by
  the file named: the story's choice box is the host's player's to answer
  ([who the player is](../party/who-the-player-is.md) R7); the ladder that picks one player may end on the host's
  player, and a guest who strays is brought to it ([which player](../party/which-player.md) R1, R5); the host's rolls
  are made at the host's player's level ([the same on every game](same-on-every-game.md) R5); the difficulty is the
  host's ([tools](../features/tools.md) R4); and in a close race its press, which has no way to travel, reaches the
  host's game first (R4).

Checked by: R1 no test measures it. That a player's own game acts by itself before any answer shows only in passing:
`GameTests "[physics][mover]"` (a bump, a sword's knock, a carry and a drop move the guest's own object as its own
physics has it), `"[objects]"` (a lever furniture moves once on its puller's game, by that game's own engine),
`"[combat][kill-move][pair-hold]"` and `"[mounts][holds]"` (a kill move and a get-on that are refused had begun),
`"[items][loose]"` (a drop is on the dropper's game before the host's world has it), `"[dialogue][barter]"`, on the
duo `guest-bump-moves-host`, `guest-swing-moves-host`, `guest-throw-lands-where-thrown`, `client-melee-kill-credit`
(the first hit shows on the attacker's own game), `guest-lockpick-menu-builds-lock`, `load-door-not-replayed`,
`dialogue-guest-barter-return-accepts-choice`, `input-keyboard-draw`. R2 the waiting itself `GameTests
"[container-transfer]"`, `"[container-transfer][item-menu]"`, `"[items][loose]"`, `"[dialogue][dialogue-race]"`,
`"[objects]"` (the scripted lever), `"[mounts][passengers]"`, `"[followers][items]"`, `"[wait]"`,
`HostAuthorityTests "[Dialogue]"`, `"[Items]"`, `"[wait]"`, on the duo `dialogue-pick-reaches-host`,
`chest-take-all`; a refusal that says why, to
the asker alone `HostAuthorityTests "[Dialogue]"`, `GameTests "[save]"`, `"[load]"`, on the duo
`dialogue-refused-start`, `dialogue-question-answered-by-who-can`, `guest-cannot-save`, `guest-cannot-load`. R3 a
player's own blow `UnitTests "[HitRules]"`, `GameTests "[combat]"`, `"[combat][friendly-fire]"`, on the duo
`client-melee-kill-credit`, `flames-client-hits-host-npc`, `friendly-fire-guest-lands-once`,
`friendly-fire-host-lands-once`; a blow at a player `UnitTests "[HitRules]"`, `GameTests "[traps]"` (a trap's
touch), `"[traps][impact]"` (a falling body), on the duo `spike_wall_hurts_both`, `scythes_hurt_both`,
`guest-horse-in-trap`; what it moved `GameTests "[physics][mover]"`, `"[physics][mover][corpse-drag]"`, on the duo
`guest-throw-lands-where-thrown`, `guest-bump-moves-host`, `guest-swing-moves-host`, `guest-drags-host-corpse`,
`guest-bucket-trick`; its own attempt `GameTests "[crime][pickpocket]"`, `"[world]"` (a guest's picked lock is the
host's world's), on the duo `guest-pickpockets-lucan`, `guest-lockpick-menu-builds-lock`; a kill move `GameTests
"[combat][friendly-fire][kill-move]"` (it plays on a victim's game that has no room at the mark); where the trust
stops `GameTests "[physics][mover]"` (the host's game places an object a guest's push still moves: it stays where
the host's game put it), `"[physics][placed]"`. R4 `GameTests "[container-transfer]"` (the last-item flows),
`"[items][loose]"`, `"[dialogue][dialogue-race]"`, `"[mounts][one-rider]"`, `"[mounts][holds]"`,
`"[combat][kill-move][pair-hold]"` (two guests' kill moves on one NPC), `"[combat][friendly-fire][kill-move]"`
(crossed kill moves, both games pick the same winner), `HostAuthorityTests "[Items]"`, `"[Physics]"`,
`"[Dialogue]"`, `"[Characters][mounts]"`, `"[busy]"`, on the duo `host-cannot-take-guest-hold`,
`two-players-race-for-horse`, `kill-moves-cross`, `dialogue-competing-picks-recover`,
`dialogue-double-click-says-once`. R3, for what a player moved, on the duo only for the physics (the fast tests'
physics is a stand-in, not Havok), twelve trials that hold a player's push, carry and drop to a game with no
session: `guest-push-like-vanilla`, `host-push-like-vanilla`, `guest-push-mixed-like-vanilla`,
`host-push-mixed-like-vanilla`, `guest-tavern-like-vanilla`, `host-tavern-like-vanilla`,
`guest-carries-into-pile-like-vanilla`, `host-carries-into-pile-like-vanilla`, `guest_drops_on_pile_like_vanilla`,
`guest_drops_on_bottles_like_vanilla`, `guest_drops_wheel_on_wheels_like_vanilla` and `guest_pile_release_falls`;
beside them, against the host's player doing the same to its own NPC, `guest-bucket-trick` with `host-bucket-trick`
and `guest-holds-into-npc` with `host-holds-into-npc`. What the trials compare
(`scripts/coop_harness/collision_metrics.py`, `actions/collisions.py`, the baseline in `baselines/collisions.json`):
for each object or pile, how far it moved, the way it went, for how long, its highest speed over five frames, the
furthest one frame took it beyond what its speed allows (a jump) and the frames whose move turned back on the one
before (shaking). Motion ends at a measured pause of at least 0.3 seconds if every later position stays within half
a unit of where the pause began. The whole path still counts for speed, distance, jumps, turns and the final rest.
A carried object is staged again until it rests within 0.1 degrees of level on the walker's game (at most eight tries,
else the round is inconclusive). The baseline is the floor "with the plugin, no session, the second game running beside": 20 rounds a trial in one
game running our plugin with no session (its physics intercepts do nothing there; a game without the plugin cannot run
the trials) while the second game runs beside it, as on the duo (alone, no frame hitches and a let go cabbage rolls on
20 units further), each round's
paths, rotations and spins kept so a changed metric scores it again. A metric's range is its
lowest to highest there, widened each way by a quarter of the spread, at least a floor (5 units, 0.3 s, 15 units/s)
and a tenth of the bound, a quarter for how fast and how long (vanilla's own slowest and shortest rounds lie that far
under its middle round). A trial runs three rounds with two games: in each game the middle round is inside the
range for how far, how long and how fast, except a copy's speed, which is judged round by round against its owner's
game over ten frames, a quarter either way (skipped when the owner's object did not move), and a copy's time, which may
run 0.3 s past vanilla's longest (it plays 0.2 s behind its owner and eases into the rest); no round jumps further than a person sees (15 units, vanilla's own highest
is 4.8) or shows more visible reversals than the highest turn limit of any baseline trial. As for ragdolls,
each leg must exceed half a unit to count and more than six such reversals in any one second also fail.
Both games rest each object within 2 units of each
other; and the object let go is never put to sleep while it moves. Nothing put back: `GameTests "[physics][mover]"` (a rest the
host's game still had is not put back on the mover; a pushed object is never faster on the host's game than the push
made it, slides and is not thrown), `"[physics][kept-rest]"` (an object the guest's physics keeps waking is kept at
its rest, never snapped), `"[physics][woken-still]"`, `UnitTests "[havok-step]"`, on the duo
`guest-throw-lands-where-thrown` (no jump after the let go), `host-sets-down-item`; a player's own character moved
by nobody else `GameTests "[join][join-placement]"`, on the duo `guest-arrival-leaves-host-in-place`,
`dialogue-nobody-moves`, `party-shares-a-horse` (no rider jumps as the horse changes hands); a deed that could not
happen ending as Skyrim ends it `GameTests "[combat][kill-move][pair-hold]"` (a kill move on an NPC that cannot be
paired: its pair ends and the swing is a plain one), `"[mounts][holds]"` (on, then off, standing on both games),
`"[container-transfer][party-items][drops]"` (the drop is back with its player), on the duo `frozen-wolf-kill-move`,
`two-players-race-for-horse` (never crouched). R5 `UnitTests "[party-aggro]"` (no bonus for the host's player),
`GameTests "[party-aggro][combat]"` (each player can draw an NPC off the other), `"[container-transfer]"` (the host
and a guest at the last item), `"[wait]"` (the host's wait is held for a slow guest), `HostAuthorityTests
"[Dialogue]"` (the host's player too is refused a line that is not its own), on the duo `party-aggro-host-first`,
`host-cannot-take-guest-hold`, `dialogue-question-answered-by-who-can`, and the four `host-*-like-vanilla` trials,
which hold the host's own push to the same baseline.

Nothing checks: for R1, how soon anything answers. No test puts a slow connection under a player's own swing, cast,
jump or grab and looks at that player's game, and nothing compares a press's delay with a game with no session
(`press_to_motion` measures it by hand, E1); nothing checks that a door opens at once for the player who opened it
(the flows wait only for the host's). For R2, that the player keeps its controls while it waits; how long a wait
lasts or what shows during it (the ride and conversation flows delay the answer to see who is first, not what the
one waiting sees); a word to the player who reached second for an item, a horse or a kill move. For R3, a block or a
dodge, by anyone against anything; a miss (a blow that reached on one game and not on the other); an NPC's swing
that reached a player on the host's game alone, on the duo; a hit the host's game would refuse after the player saw
it land; and for what the world does to a player with no actor behind it the checks go both ways: a trap's touch and
a falling body are the struck player's own game's, while a hazard's, an explosion's or an object's dart's effect is
as the host's game judged it: there `GameTests "[traps]"` (the hazard's flow and the dart's) and `UnitTests
"[HitRules]"` (the world's hit on a player) hold today's opposite of R3. For R4, two players at one item on the
duo; two players at one door, lever, bed or chair, or buying a merchant's last item (today a guest's purchase does
not reach the host's merchant: [items](../features/items.md)). For R3
(nothing taken back), single player as the measure of anything but loose objects (a swing's timing, a cast, a jump,
a kill move); on any game with more than one guest; that what a player carries is never taken from it after it
showed there; and the trials themselves fail now and then (`docs/bugs.md`, "Physics against vanilla": an object put
back in one frame, a snap of 6 to 13 units in a pile, rests 2 to 15 units apart; "A passenger jumps 57 units as it
takes the reins"). For R5, that the host's player loses when it reaches second for an item or a line (the flows
check only that one of the two has it).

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

Not listed, said in other files: Havok not repeating itself in one game alone, and stepping by 1/60 s whatever
the frame rate, so that resting objects wake and creep above 60 frames a second in single player too
([close enough](close-enough.md)'s E4, E3), and awake not being moving ([physics](../features/physics.md)'s E2);
where an NPC's swing picks its target ([combat](../features/combat.md)'s E2, E4); a conversation being one
game's own, with its own player ([dialogue](../features/dialogue.md)'s E1, E3); Skyrim's limits on an actor in
a kill move ([kill moves](../features/kill-moves.md)'s E4); a blast's random push
([physics](../features/physics.md)'s E4). No note reads how Skyrim judges a block, or a critical hit.
