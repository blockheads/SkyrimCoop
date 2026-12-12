# Followers

An NPC that follows the player, when there are several players: who can recruit it, give it orders, trade with it
and dismiss it, which player it follows and where it goes. Skyrim as shipped allows one follower and one animal.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **The follower is the same on every game:** which NPC it is, whether it follows or waits, what it carries and
  what it wears. A joiner finds it so, and after the host's load it is as the save has it
  ([arriving later](../general/arriving-later.md) R1).
- **It is an NPC of the host's world** ([the same on every game](../general/same-on-every-game.md) R3, R4): a
  follower the host had before the session is the party's, and a guest brings none in from its own game and takes
  none home. How many there can be is whatever the host's game allows (E3).
- **Its hire fee is a party payment** ([a party payment](../party/party-payment.md) R4, **new**).
- **Any player can recruit** ([who the player is](../party/who-the-player-is.md) R1, R2): the recruiting line, or
  activating a stray dog, works for whichever player does it, one time ([once](../general/once.md) R1).
- **It treats the player it follows as Skyrim's follower treats its player**
  ([who the player is](../party/who-the-player-is.md) R5): it keeps up with that player, waits for it and sneaks
  when it sneaks. Which player that is, is R2 here.
- **It fights the party's enemies** ([the party's](../party/the-partys.md) R7), and stays out of a fight between
  two players ([between players](../party/between-players.md) R3).
- **Every player is offered its dialogue lines,** in the party's one conversation ([dialogue](dialogue.md) R1 to
  R5).
- **Its trade menu opens for the player who picked the line** ([each player's own](../party/each-players-own.md)
  R8), and may wait for the host's game ([own game first](../general/own-game-first.md) R2).
- **Its inventory works like a chest** ([items](items.md) R1): several players can have it open at once, what a
  player takes is that player's alone, and what one player gave it another can take.
- **When it arrives it is there at once and pushes nobody** ([movement](movement.md) R1,
  [between players](../party/between-players.md) R5): if it lands on the players' spot, they pass through each
  other until it has stepped off.

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/). Each holds for
every follower and animal the party has, however many that is (beyond Skyrim's one of each: **new**). A follower
is any NPC a player has recruited that follows or waits at a player's word, whether or not it fills one of the two
places of Skyrim's own follower quest (E3, E4).

- **R1. Any player commands it.** The follower is the party's ([the party's](../party/the-partys.md) R9): any
  player can talk to it, tell it to wait or to follow, trade with it or dismiss it, and no player needs another's
  permission. Dismissed by one player, it is dismissed for all.
- **R2. Which player it follows is picked from one priority list** ([which player](../party/which-player.md) R1 to
  R4), the first that applies:
  1. the player who last told it to follow (recruiting it counts);
  2. another living player: the nearest or the host's, in either order.
- **R3. Following someone else for a while changes nothing else.** It is not dismissed, and nobody has to recruit
  or pay it again.
- **R4. It travels with the party.** Whichever player led the travel and whichever it follows, it comes along the
  way Skyrim brings its player's follower, and afterwards follows the same player as before, with no second
  recruiting. One told to wait stays behind, as in Skyrim.

Not a follower, and said in other files:

- An NPC that walks with the player without being its follower (a quest's escort or helper). It is still owed its
  player: no player has a claim on it, so [which player](../party/which-player.md) R2 picks whom it goes with
  ([who the player is](../party/who-the-player-is.md) R5).
- A summon or a raised body ([magic](magic.md) R2).

Checked by: who the follower is `GameTests "[followers][actors]"` (the host's own follower kept at hosting, a
guest's saved one not made a second), `"[followers][items]"`; any player's asking `GameTests
"[dialogue][followers]"`, `"[followers][actors]"` (the dog's press reaches the host's game once),
`HostAuthorityTests "[followers]"`, on the duo `follower-guest-recruits`, `follower-dog`, `follower-hireling` (where
today the hirer pays the whole fee); whom it follows while its player is dead or away (R2) `UnitTests
"[followers]"`, `HostAuthorityTests "[followers]"`, `GameTests "[followers][death][join]"`, on the duo
`follower-anchor-dies`, all of which have one of the two orders R2 allows: the host's player while it stands, the
nearest living player only when the host's is down; the trade's menu and the pack `GameTests "[followers][items]"`
(the picker's menu alone, the item taken once); landing on a spot `UnitTests "[arrival-stack]"`, `GameTests
"[travel]"` (the follower's flow), on the duo `follower-lands-on-guest`. R1 `GameTests "[followers][items]"` (a
player it does not follow trades with it), `HostAuthorityTests "[followers]"`, on the duo `follower-switches-anchor`
(the host tells a guest's follower to wait). R2 `UnitTests "[followers]"`, `HostAuthorityTests "[followers]"` (a
trade changes nothing, waiting, the animal's own player), `GameTests "[followers][items]"`, on the duo
`follower-switches-anchor`. The return and an order meanwhile (R2), and the save (R3) `UnitTests "[followers]"`,
`HostAuthorityTests "[followers]"`, `GameTests "[followers][death][join]"`, on the duo `follower-anchor-dies`,
`follower-anchor-saved`, `follower-placed-anchor-saved`, `save-load-gate`. R4 on the duo only:
`follower-travels-with-anchor`, `follower-lands-on-guest`.

Nothing checks: a player asking when the party already has a follower, more than one follower at once (a mod that
allows more; today only the two places of Skyrim's own quest, E3, and its own follow package, E1, are served), a
spouse or a housecarl, or the fee split among the players; the nearest player before the host's;
anything with a third player on the duo; a dismissal by a player it does not follow, or an errand ("I need you to do
something") from anyone (R1); a follower sneaking with a guest, or whom it fights for; a fast travel, a carriage, a
script's move or a follower told to wait when the party travels, and no fast test has a follower travel (R4); whom
an escort or a quest's helper goes with ([who the player is](../party/who-the-player-is.md) R5's; today the host's
player). Open in `docs/bugs.md`: after a load door the follower was once not following its player within 15 s (1 of
5 runs of `follower-travels-with-anchor`).

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how.

- **E1. Skyrim's follower package names its game's player, and a follow keeps the target it started with.**
  `PlayerFollowerPackage` (5C84B) stores a reference to the player. The follow procedure resolves it as it starts
  (27770 through `PackageTarget::resolve` 29846, in 0x14046EAD0) and stores it; its update (28640) copies the stored
  target every time, with no new resolve. *Read (IDA, 1.7.104, 2026-11-04, `followers.md`).*
- **E2. A follow that lost its target is not started again by itself.** The update ends the procedure when its target
  is dead or dying, deleted, disabled or in another interior (28644, 28645). A package pick that picks the running
  package starts nothing again (39213). A load brings the target back by form id (28642), and none for one the save
  does not hold. *Read (IDA, 1.7.104, 2026-11-07, `followers.md`). Measured (the same note, date not recorded): after
  a guest left, `Actor::EvaluatePackage` 37401 without its reset left the old target, and with the reset changed it.*
  37401 declines while the actor does a favour. *Stated in the same note, not said how.*
- **E3. Skyrim's follower quest has two places.** `DialogueFollower` (750BA) holds one follower in alias 0 and one
  animal in alias 1. *Stated in `followers.md` (2026-10-27), not said how.* The recruiting line (B0EE6, info B0EE9)
  is a goodbye whose end script fills the place. *Read from Skyrim.esm (2026-11-29, `dialogue.md`).* The recruit
  is made a teammate (E4) before its place is filled (`DialogueFollowerScript`'s `SetFollower`, `SetAnimal`).
  *Read from the game's script source (2026-12-11, `followers.md`, "The recruit's order").* The wandering
  dog (109487) is recruited by its script's `OnActivate`, with no menu. *Stated in `followers.md`, not said how.*
- **E4. Being a follower is a flag and a value on the actor.** `Actor::SetPlayerTeammate` 37717 sets the teammate
  bit (bit 26 at +0xE8) and whether it does favours; told to wait is actor value 95, which Follow clears (38465).
  *Checked against CommonLibSSE-NG and the 1.6.1170 disassembly (2026-10-27, `followers.md`).*
- **E5. What Skyrim does for a teammate it does about its game's own player.** It sneaks while that player sneaks and
  is followed (40492, from `Actor::Update` 37348); an errand ends when that player is too far from its spot (39344,
  37715). *Read (the audits in `actor-ai-and-copies.md`, 2026-10-12).* Its theft is charged as that player's
  (`Actor::StealAlarm` 37422). *Read (IDA, 1.7.104, 2026-11-04, `crime.md`).* When its 3D loads it puts on the best
  armour it carries (`TESNPC::ResetWornToOutfit` 418622), and an item the player stores in it is marked the
  player's (16059). *Read (IDA, 1.7.104, `inventory-changes.md`: 16059 on 2026-11-19, the worn items' date not
  recorded).*
- **E6. The trade line opens the inventory only of a teammate.** `Actor.OpenInventory` 54728 calls
  `ContainerMenu::OpenMenu` 51140 in its follower mode (3) if the actor has the teammate bit or the call forces it.
  *Read (IDA, 1.7.104, 2026-12-08, `dialogue.md`, "A line's menu for its picker").* An inventory opened while the
  dialogue menu was still up showed, and its input went to the dialogue. *Measured (`followers.md`, date not
  recorded).*

Not listed, said in other files: where Skyrim itself places followers around a load
([movement](movement.md)'s E8); an actor on a player's spot pushing it off
([between players](../party/between-players.md)'s E5); a teammate left out of the stealth eye and not loud to walk
into ([stealth](stealth.md)'s E2, [between players](../party/between-players.md)'s E4); an item menu not told of
changes made outside it ([items](items.md)'s E8). Left out as not read: how Skyrim refuses its player a second
follower, and whom a teammate fights for.
