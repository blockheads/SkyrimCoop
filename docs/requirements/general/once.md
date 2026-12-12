# Once

One of the general rules: every feature leans on it, and it is written once, here. Every game runs a whole Skyrim
that would strike, kill, hand out and run scripts by itself; this rule says that, however many games play,
whatever happens in the world still happens one time. [The same on every game](same-on-every-game.md) says how
things are; this rule is about what happens.

## Requirements

An event is anything that happens at a moment: a blow, a death, an item changing hands, a line said, a stage set, a
reward given, a price paid. "Once" is each time it happens: every swing, every bolt of a storm, every step onto a
plate is its own event. Each feature file says what this means for its own events, in its list.

- **R1. Every event takes effect exactly once.** Never twice because two games played it or a player pressed twice
  where Skyrim takes one press, and never zero times because something was loading, busy or changing hands. What
  could not happen did not happen at all, and every game ends up showing so.
- **R2. Every game shows it once.** What a player can see or hear of it (the swing and the flinch, the flash, the
  line and its subtitle, the sound) plays one time on each game: not twice, and not on one game only. Someone who
  arrives after it is not shown it ([arriving later](arriving-later.md) R3).
- **R3. In order.** Cause before effect, on every game: a death comes after the blows before it, what a deed sets
  off comes after the deed, and what is over stays over (a blow from before a death does not kill the actor raised
  since). Of two events at the same moment, whichever the host's game takes first comes first: of two killing
  blows, the first is the kill and the second an ordinary hit, which still earns its experience (but for a blow
  at another player, which earns none: [between players](../party/between-players.md) R3).
- **R4. All or nothing.** When a player leaves, a connection drops or the host loads while something is happening,
  it either happened for every game or for none: no item gone from one place and in no other, no reward half given,
  nothing left waiting for a player who is gone. After the host's load only what the save holds has happened. This
  holds within one world. A guest cut off in the middle of a trade, with the host out of reach, may play its
  character elsewhere at once from its own last save, and what was changing hands may then be in both games or in
  neither: that is accepted, and nothing holds the character back for it.

Not once for all: what each game has as its own ([the same on every game](same-on-every-game.md), "Not the same,
on purpose") may happen on each game separately, and what a guest's game would do by itself (its NPCs' own blows,
quests it would start, loot it would roll) is not an event at all.

Checked by: R1 for a blow `GameTests "[friendly-fire]"` (a sword, an explosion and a reflection, each landing once),
`"[friendly-fire][melee-stagger]"`, `"[traps]"`, `"[traps][mounts]"`, `HostAuthorityTests "[Values]"`,
`"[Combat]"`, on the duo `friendly-fire-guest-lands-once`, `friendly-fire-host-lands-once`,
`melee-bash-staggers-hosts-victim`, `guest-horse-in-trap` (fails today, an open bug), `warehouse_traps_hurt_both`;
for a death and a script's work `GameTests "[objects]"`, `"[followers][actors]"`, `"[story]"`, `UnitTests
"[arrivals]"`, on the duo `death-stage-runs-once`, `quest-stage-reaches-guest`, `guest-spawns-no-critters`,
`sword-box-asks-client`, `guest-location-change-starts-story`; for an item `GameTests "[container-transfer]"`,
`"[items][loose][drops]"`, `"[crime][pickpocket][container-transfer]"`, `"[items][loose]"` (a drop where the host's
game has nothing loaded waits and comes back), on the duo `guest-drop-reaches-host`, `guest-pickpockets-lucan`; for a
crime and a price `GameTests "[crime]"`, `HostAuthorityTests "[crime]"`, on the duo `guest-lockpick-party-alarm`,
`dialogue-picker-trains`, `follower-hireling`; for a press made twice `HostAuthorityTests "[Dialogue]"`, on the duo
`dialogue-double-click-says-once`; for time `GameTests "[travel][world]"`. R2 `GameTests "[dialogue][dialogue-race]"`
(a line heard once), `"[magic][join]"`, `"[magic][instant-visuals]"`, `"[traps]"` (a dart flies once on every game),
`"[messages]"`, `HostAuthorityTests "[crime]"` (each bounty said once), on the duo `copy-ends-voice-line`,
`dialogue-lucan-claw-under-stress`, `copy-flashes-one-shot-effects`, `storm-call-bolts-reach-guest`,
`guest-theft-bounty-message`. R3 `GameTests "[death][values]"` (a death waits for the dying before it, and a death
from before a resurrection does not kill), `"[animation][replay-start]"`, `"[actor-state][weapon-draw]"`,
`"[crime]"` (a theft judged after its witnesses looked), `"[traps]"` (a trap's animations in order),
`HostAuthorityTests "[WorldState]"`. R4 for a late event `GameTests "[dialogue][dialogue-race]"`, `HostAuthorityTests
"[Dialogue]"`, and the whole of `GameTests` over a delayed, lossy line when run by hand (`scripts/net_check.sh`); for
a leave `HostAuthorityTests "[Scripts]"` (a script left waiting for a player's answer), on the duo
`dialogue-guest-leaves-mid-line`; for a load `GameTests "[traps][motion][load]"`. Each feature's own checks of "once"
are named in its file.

Nothing checks doubling for: a death's own doings other than a stage (its story event, a kill a quest counts, the
loot a killer's perk adds); a cast's cost; a potion drunk, an arrow or a charge used up; an item bought, forged or
enchanted; an assault charged; a quest's completion notice on a guest's screen; any sound. Nothing checks loss as
such: no check drops, delays or reorders one event on purpose and looks for it afterwards, but for dialogue's
delayed flows and the drop that waits. Nothing checks two killing blows at once (R3), or an event in flight when a
player leaves, a connection drops or the host loads (R4) beyond a script's question and a conversation. Open in
`docs/bugs.md`: a line said twice on the host's game (1 of 5 runs of `dialogue-lucan-claw-under-stress`), an arrow
that hit a player added to that player's items on the shooter's game alone (1 of 3 runs of
`friendly-fire-guest-lands-once`), a trap's hit on a horse whose rider just got off landing on no game (read, not
measured), and what a player did last before leaving not kept.

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how. Only what bears on the rule as a whole and no feature file holds.

- **E1. A death is whole in each game where the actor dies.** `Actor::KillImpl` 37896 is the whole kill in the game
  that runs it: the dead flag, the death event its scripts hear as `OnDying` and `OnDeath`, the kill's story event
  and the drop of what the hands held (37320). The leveled items a killer's perk adds to the body (perk entry 9)
  are added only where the killer is that game's own player. *Read (2026-12-08, `kill-moves.md`, "A victim's death
  and its killer", which names neither the tool nor the runtime; the drop read in IDA, 1.7.104, 2026-11-05,
  `death-drops.md`).*
- **E2. A script hears an event in the game that raises it.** `VirtualMachine::SendEvent` 104800 calls every script
  bound to the object in that game's own script machine, before it returns. *Read (IDA, 1.7.104, 2026-12-02,
  `inventory-changes.md`). Measured (`papyrus-guest-scripts.md`, found writing `sword-box-asks-client`, date not
  recorded): with two games each running a sword stone's script, the player who put its sword in and took it back
  ended with two.*
- **E3. Each game that plays a blow reckons it by itself, and not alike.** The hit is made where the swing's clip
  or the arrow plays (combat's E2), with that game's own figures. *Measured 2026-12-08 (`combat-damage.md`, "As
  built"): one arrow of a guest's at the host's player came to 4.5 on the guest's game and passed the host's game's
  `ProcessHit` 38586 twice, at 15.6 each.*

Not listed, said in the feature files, each a thing every game does by itself that would make an event happen per
game: it runs a swing's hit where the clip plays and makes the damage, the reaction, the script event and the
experience together, so a hit stopped early raises no hit event ([combat](../features/combat.md)'s E1 to E3); does
all of a stage's work where the stage is set, and none on a load ([world](../features/world.md)'s E4); raises
story events and starts quests by itself, a kill's and an assault's in every game that plays them
([world](../features/world.md)'s E5, [who the player is](../party/who-the-player-is.md)'s E5); does a line's work
where the line is said ([dialogue](../features/dialogue.md)'s E3); charges a cast to the actor it runs it on and
launches a script's bolt where the script runs ([magic](../features/magic.md)'s E5, E3); makes a new reference of
each drop ([items](../features/items.md)'s E7); reports a trap's contacts from its own actors' steps
([world](../features/world.md)'s E9); works out experience with its own player's perks, so a gain passed on is
multiplied again ([the party's](../party/the-partys.md)'s E3); counts its own time
([the same on every game](same-on-every-game.md)'s E2). Skyrim itself does some effects later than their cause: a
kill is queued ([death](../features/death.md)'s E2, [kill moves](../features/kill-moves.md)'s E6), and a script's
cast runs after its call ([who the player is](../party/who-the-player-is.md)'s E2). Left out as not read: where a
hitting arrow is added to its target (stated in `docs/bugs.md`, its function not found), which events play a
sound and in which game, and whether a stage set a second time does its work again.
