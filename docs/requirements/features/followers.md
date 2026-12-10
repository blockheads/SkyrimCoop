# Followers

An NPC that follows the player, with several players: who may recruit, order, trade with and dismiss the party's one
follower and its one animal, whom each follows and where it goes. Parked here too: how the players find each other on
the map and the compass.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **Who the follower is, and how it is:** which NPC is the party's follower or its animal, whether it follows or was
  told to wait, what it carries and what it wears. A joiner finds it so, and after the host's load it is as the save
  has it ([arriving later](../general/arriving-later.md) R1).
- **It is an NPC of the host's world** ([the same on every game](../general/same-on-every-game.md) R3, R4): a follower
  the host had before the session is the party's, a guest brings none from its own game, and none goes home with a
  guest.
- **One follower and one animal for the party** ([the party's](../party/the-partys.md) R9): whoever Skyrim counts as
  its player's follower (a hireling, a housecarl or a spouse once asked along). While the place is taken, a second
  player who asks is answered as Skyrim answers its player who already has one.
- **Its hire fee is a party payment** ([a party payment](../party/party-payment.md) R4).
- **Any player's asking is the player's** ([who the player is](../party/who-the-player-is.md) R1, R2, R5): the
  recruiting line, or the press that takes a stray dog along, counts whichever player does it, one time
  ([once](../general/once.md) R1).
- **Whom it follows** ([which player](../party/which-player.md) R1 to R4): the claim is its recruiter's, or whoever's
  R2 here makes it. With that player dead or gone it follows the nearest living player, else the host's, at once and
  never nobody.
- **It serves the player it follows as Skyrim's follower serves its player**
  ([who the player is](../party/who-the-player-is.md) R5): it keeps up with that player, waits for it and sneaks when
  it sneaks, not the host's player for being the host's.
- **The party's fight is its fight** ([the party's](../party/the-partys.md) R7): an NPC that fights any player is an
  enemy to it, whichever player it follows.
- **Talking to it is the party's one conversation** ([dialogue](dialogue.md) R1 to R5): once it is the party's, every
  player is offered a follower's lines.
- **Its trade opens for the player who picked the line** ([each player's own](../party/each-players-own.md) R8), and
  may wait for the host's game ([own game first](../general/own-game-first.md) R2).
- **Its pack is a container like any other** ([items](items.md) R1, [each player's own](../party/each-players-own.md)
  R3): what a player takes from it is that player's alone and leaves the follower once; what one player gave it,
  another can take.
- **Arriving, it is there at once and pushes nobody** ([movement](movement.md) R1,
  [between players](../party/between-players.md) R5): a follower that lands on the players' spot is passed through
  until it has stepped off.

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. The follower is every player's to command.** Any player may talk to it, tell it to wait or to follow, trade
  with it and send it home, whoever recruited it and whomever it follows. Nobody needs another player's leave.
- **R2. It follows the player who last told it to.** Recruiting it or telling it to follow makes it that player's.
  Nothing else does: not a trade, an errand or another player's order to wait. Told to wait, it follows nobody until
  a player tells it to follow. The follower and the animal each have their own player.
- **R3. It is its player's again when that player is back.** While its player is dead or away it only follows
  someone else: it is not dismissed, asked again or paid again. When that player stands up or joins again it follows
  that player unasked, unless another player told it to follow meanwhile. A save keeps whose it is, for a player
  who was away when the save was made too.
- **R4. It goes where the party goes.** Whichever player led the travel and whichever it follows, it comes along as
  Skyrim brings its player's follower, and is afterwards the same follower of the same player, with no second
  recruiting. Told to wait, it stays behind, as in Skyrim.
- **R5. Each player finds the others on its map and compass.** Every other player has a marker on a player's world
  map and local map, outdoors and in an interior, with that player's name readable without pointing at it, and an
  icon on its compass. The marker moves with its player, also while the map is open. It goes from every game when
  its player leaves and is back, once, when that player returns. It is apart from the party's one map marker
  ([the party's](../party/the-partys.md) R9), which it never moves or removes.

Out of scope for now: a companion Skyrim does not keep in its follower's place (a quest's escort or helper, a mod's
extra followers). It is not the party's one follower and nobody has a claim on it: whom it goes with is
[which player](../party/which-player.md) R2's, and today it is the host's player. Also a follower when two players
fight each other ([between players](../party/between-players.md)), and a summon or a raised body ([magic](magic.md)
R2).

Checked by: who the follower is `GameTests "[followers][actors]"` (the host's own follower kept at hosting, a guest's
saved one not made a second), `"[followers][items]"`; any player's asking `GameTests "[dialogue][followers]"`,
`"[followers][actors]"` (the dog's press reaches the host's game once), `HostAuthorityTests "[followers]"`, on the duo
`follower-guest-recruits`, `follower-dog`, `follower-hireling` (where today the hirer pays the whole fee); whom it
follows meanwhile `UnitTests "[followers]"`, `HostAuthorityTests "[followers]"`, `GameTests
"[followers][death][join]"`, on the duo `follower-anchor-dies`, all of which have today's order, not the ladder's: the
host's player while it stands, the nearest living player only when the host's is down; the trade's menu and the pack
`GameTests "[followers][items]"` (the picker's menu alone, the item taken once); landing on a spot `UnitTests
"[arrival-stack]"`, `GameTests "[travel]"` (the follower's flow), on the duo `follower-lands-on-guest`. R1 `GameTests
"[followers][items]"` (a player it does not follow trades with it), `HostAuthorityTests "[followers]"`, on the duo
`follower-switches-anchor` (the host tells a guest's follower to wait). R2 `UnitTests "[followers]"`,
`HostAuthorityTests "[followers]"` (a trade changes nothing, waiting, the animal's own player), `GameTests
"[followers][items]"`, on the duo `follower-switches-anchor`. R3 `UnitTests "[followers]"` (the return, an order
meanwhile, the save), `HostAuthorityTests "[followers]"`, `GameTests "[followers][death][join]"`, on the duo
`follower-anchor-dies`, `follower-anchor-saved`, `follower-placed-anchor-saved`, `save-load-gate`. R4 on the duo only:
`follower-travels-with-anchor`, `follower-lands-on-guest`. R5 `GameTests "[party-markers][shared]"`,
`"[party-markers][session]"`, `UnitTests "[party-markers]"` (the compass's bearing), on the duo
`party-compass-markers`, `party-world-map-markers`.

Nothing checks: a second player asking while the place is taken, a spouse or a housecarl, or the fee split among the
players; the nearest player before the host's; anything with a third player on the duo; a dismissal by a player it
does not follow, or an errand ("I need you to do something") from anyone (R1); a follower sneaking with a guest, or
whom it fights for; a fast travel, a carriage, a script's move or a follower told to wait when the party travels, and
no fast test has a follower travel (R4); a dead player's marker, or the compass's icon in a fast test (R5). The fast
test has two players in the follower's pack at once, where [own game first](../general/own-game-first.md) has the
second refused (Open questions). Open in `docs/bugs.md`: after a load door the follower was once not following its
player within 15 s (1 of 5 runs of `follower-travels-with-anchor`).

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how.

- **E1. Skyrim's follower package names its game's player, and a follow keeps the target it started with.**
  `PlayerFollowerPackage` (5C84B) stores a reference to the player
  ([who the player is](../party/who-the-player-is.md)'s E7). The follow procedure resolves it as it starts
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
  is a goodbye whose end script fills the place. *Read from Skyrim.esm (2026-11-29, `dialogue.md`).* The wandering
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
changes made outside it ([items](items.md)'s E8); the party's one map marker
([the party's](../party/the-partys.md)'s E7). Left out as not read: how Skyrim refuses its player a second follower,
whom a teammate fights for, and how the map and the compass draw a marker (`MapMenu::RefreshMarkers` 53111 and
`Compass::Update` 51668 are only named in `docs/re/ENGINE_REFERENCE.md`).

## Open questions

- **One at a time in its pack?** The fast test has two players in the follower's inventory at once, as at a chest
  ([items](items.md) R1); [own game first](../general/own-game-first.md) has the second refused with a word in the
  chat. Which is wanted?
- **Sending it home.** May any player dismiss the party's follower, as R1 has it from the lines every player is
  offered, or only the player it follows? Only that player's dismissal is checked.
- **A dead player's marker, and the follower's.** Does a dead player keep its marker, on its body, and should the
  party's follower have one?
