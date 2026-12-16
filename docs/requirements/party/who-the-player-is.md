# Who "the player" is

Part of the party model: who owns what when several players are the one Dragonborn. Skyrim's quests, scripts,
conditions and NPCs all speak of one player; this file says which player is meant when there are several.

## Requirements

Each kind of asker gets its own answer. What is then given, taken or shown is [the party's](the-partys.md) or
[each player's own](each-players-own.md); a script on one player's own body or screen means only that player (each
player's own, R9).

- **R1. Any player's deed is the player's.** What the world waits for its player to do counts whichever player does
  it, with the host's player far away or unable to do it: a step into a trigger or onto a plate, a lever or a
  puzzle's ring worked, a hit, a kill, an item taken that a quest watches for, a place reached, a thing crafted, a
  skill or a level gained, a sleep, a line picked, a stage set by a script of the player's own (an item it uses). It
  counts in the party's one story; players who arrive together arrive once. When one player sleeps, the party
  sleeps: every player is rested, and gets what Skyrim gives its player for a sleep (the rested bonus; **new**).
- **R2. A script a player's deed set off means that player.** However the script names the player (`Game.GetPlayer`, a
  reference it kept, a quest alias that holds the player, a comparison with it), it is the player whose deed ran it,
  through all the deed leads to: the calls it makes, the timers it sets, a spell it casts later, a stage it sets, a
  scene it starts and what that scene's end runs (the scene: **new**). What it counts, asks, takes, casts at, hurts or
  opens on a screen is that player's and no other's: the sword is taken from the player who offered it, the statue
  fires at the player who walked in, a persuasion reads its picker's Speech, a death's script names the killer. Once
  the deed moves the story on, what the story grants, shows and stages is the party's ([the party's](the-partys.md) R2
  to R5 and R10; R6 here), and gold it takes the party pays ([a party payment](party-payment.md) R4). The deed's
  player is kept while the game runs on. After the host loads a save, what a deed had left waiting no longer has its
  player and asks the party (R3; **new**).
- **R3. A script nobody's deed set off asks the party.** A quest's own timer, or a stage no player's deed led to, has
  no one player to mean. Whether the player is near, in a place, in sight or looking at a thing is yes if it is so for
  any player, so the player is gone only when every player is (sight lost only once every player has lost it:
  **new**); how far the player is, is the nearest player's distance. Each question is answered by itself: one player's
  look and another's distance can satisfy one script. The same holds for a thing that goes on watching for the player
  after one set it going (a word wall waiting to be looked at): any player satisfies it, whoever came first. Where
  such a script acts on one player (casts at "the player", hurts it; gold it takes is a [party
  payment](party-payment.md)), [which player](which-player.md) picks: the nearest to what the script belongs to, else
  the host's (**new**). It picks once, when it acts, and what follows from that act stays with that player; a question
  the script asked before does not pick it. A condition no player's deed is behind (an NPC's package, a scene's start,
  a quest that starts by itself) asks the party the same way, so a guest alone can set it off (**new**). A game that
  has not answered yet counts for neither side: "nobody sees it" is so only once every player's game has said no
  (**new**).
- **R4. A condition about the player is judged for the player it concerns.** A dialogue line's, for the player it
  is offered to ([dialogue](../features/dialogue.md) R3); a spell's or its effect's, for the player who cast it; a
  quest's start conditions on something a player did, for that player. Judged are that character's race, sex,
  class, factions, items, perks, Speech and whether it is detected. What is the party's reads the same whoever is
  judged: the quests' stages, an NPC's friendship, the bounty.
- **R5. To an NPC, every player is the player.** Whatever an NPC does to Skyrim's player it does to any player: it
  detects, warns, arrests, attacks, follows, answers and looks at the player concerned, never the host's player for
  being the host's. Any player can kill an NPC Skyrim protects from all but its player. An NPC the story sends after
  the player (hired thugs, an escort) seeks or waits for the player [which player](which-player.md) picks, as a
  follower follows one, and turns to the next when that one dies or leaves (the whole of it **new**). Where it has
  to pick one of several, [which player](which-player.md) picks, and the feature names only its claim (a fight:
  [combat](../features/combat.md) R1; a conversation: [dialogue](../features/dialogue.md) R7; a follower:
  [followers](../features/followers.md) R2). A crime is judged for the player who did it
  ([crime](../features/crime.md) R1), and its senses for each player on its own ([stealth](../features/stealth.md)
  R1).
- **R6. Where the story stages the player, every player's character plays the part.** When the story moves its
  player to a place, plays an animation on it or walks it through a scene, each player's own character is moved,
  posed or walked, as Skyrim would its one player. If it is one player's own moment (a lever that moves its
  puller), only that player's character is.
- **R7. One answer for the party.** Where the story asks its player to choose, the party gives one answer and every
  player sees it given. A story's box with buttons shows on every screen and is the host's to answer, dead or alive. A
  conversation an NPC forces on the party is settled by one player's choice, and any conversation has one course
  ([dialogue](../features/dialogue.md) R8, R5). A box one player's own deed brought up is that player's alone to see
  and to answer.

Checked by: R1 `GameTests "[story]"`, `"[objects]"`, `"[party-items][item-events]"`, `UnitTests "[story]"`,
`"[arrivals]"` (arriving together), `HostAuthorityTests "[Story]"`, `"[Scripts]"` (a player's own script's stage),
`"[wait][party-rest]"`, on the duo `plate-counts-client`, `ring-turns-for-client`, `guest-pulls-lever-furniture`,
`vilkas-counts-client-hits`, `guest-items-reach-quest-count`, `guest-location-change-starts-story`,
`guest-craft-raises-story`, `guest-script-stage-reaches-host`, `guest-sleep-fires-host-script`; R2 `UnitTests
"[tags]"`, `"[tags][dragonborn]"` (the killer), `"[party][route]"`, `HostAuthorityTests "[Scripts]"`, `GameTests
"[traps][effects]"`, `"[messages]"` (a deed's box), `"[dialogue][rewards]"`, `"[questions]"` (a deed's own
distance), on the duo `sword-box-asks-client`, `statue-fires-at-client`, `relief-takes-client-relics`,
`shrine-blesses-client`, `dialogue-options-are-the-hosts`, `dialogue-picker-gets-speech-experience`,
`dialogue-picker-trains`, `dragon-soul-reaches-party`, `guest-trips-platform-guard`; R3 `GameTests "[questions]"`,
`"[questions][sight]"`, `UnitTests "[party][route]"`, `"[party][route][sight]"`, `"[sight]"`, on the duo
`guest-reads-word-wall`; R4 `UnitTests "[conditions]"`, `"[conditions][magic]"`, `GameTests "[dialogue]"` (each
player's own options), on the duo `dialogue-line-judged-for-guest`, `shout-disintegrates-lying-host`,
`guest-location-change-starts-story` (the arrival judged for the player who arrived), `marriage-is-the-partys`
(a friendship read the same); R5 `GameTests "[party-aggro][combat]"`, `"[crime][witness]"`,
`"[dialogue][ai][headtrack]"`, `"[followers][items]"`, `UnitTests "[party-aggro]"`, on the duo
`guest-theft-aggro`, `guest-guard-arrest-resist`, `npc-looks-at-guest-talker`, `follower-guest-recruits`; R6
`GameTests "[cutscene][body]"`, `UnitTests "[party][route][cutscenes]"` (one player's own moment too), on the duo
`elder-scroll-vision-reaches-party`, `story-animation-event-reaches-guest`, `greybeards-scene-casts-party` (fails
at its first step, an open bug); R7 `GameTests "[messages]"`, `UnitTests "[party][messages]"`, `GameTests
"[crime][dialogue]"`, on the duo `story-box-host-answers`, `relief-takes-client-relics` (a deed's box),
`guest-guard-arrest-fine`, `guest-guard-arrest-jail`.

Nothing checks: a kill a quest waits for or counts, a book read, or a quest that hears every item its player takes
and names none, or every player rested by one player's sleep (today the sleep's scripts mean the host's player)
(R1); on the duo, a stage's script taking from the player whose deed set it, or a stage set when a scene the deed
began ends (today the host's player) (R2); on the duo, a quest's timer asking where the player is (only the word
wall is there), and anywhere the player gone only when every player is, or sight lost by all (today each game's
own), or a script nobody's deed set off acting on one player, or a condition no deed is behind (today the host's
player for both) (R3); a perk's condition, or a quest's start conditions beyond an arrival's (R4); a courier,
hired thugs, an escort (today each seeks the host's player), whom a forced greeting walks up to, or a protected
NPC killed by a guest (R5); a scene that passes, and what the other players' characters do in a part for one (R6);
on the duo, a courier's forced dialogue (R7).

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how. Only what bears on there being one player.

- **E1. A game has one player object, and a script names it three ways.** The object is `g_thePlayer` 403521
  (`gPlayerCharacter3` 401069). `Game.GetPlayer` 55469 returns it; a script can keep it (a `PlayerRef` property, a
  variable set at `OnInit` or `OnLoad`, an alias filled with it); and a script compares any actor with it, objects
  comparing by handle (105220). *Stated in `papyrus-guest-scripts.md` (2026-10-19 to 2026-10-22), not said how.
  Measured 2026-10-20, with another player's character acting in the host's game and nothing put in the player's
  place: Kolbjorn Barrow's plate stayed up, Rebel's Cairn's door stayed shut, Soljund's trigger never polled.*
- **E2. A deed's script event names who did it; a timer's names nobody.** `TESObjectREFR::ActivateRef` 19796 sends
  the activate event with its activator, and `OnActivate`, `OnTriggerEnter` and `OnHit` are queued with the acting
  actor among their arguments. `SkyrimVM::RegisterForUpdate` 53937 keeps one registration per script handle, and
  `ProcessRegisteredUpdates` 53926 sends `OnUpdate` to that handle with no arguments. `Spell.Cast` 55747 only
  queues its cast, which runs later (55744), maybe after its script ended. *19796 read (IDA, 1.7.104, 2026-11-20,
  `activation.md`); 53937 and 53926 read (IDA, 2026-11-27, `papyrus-guest-scripts.md`); the events' arguments and
  the cast stated in `papyrus-guest-scripts.md` and `guest-world-events.md`, not said how. Measured 2026-10-20: a
  claw door's keyhole got its `OnActivate` with the activating character as the argument.*
- **E3. Vanilla asks about the player from timers no deed set.** Of its 14,301 scripts, 109 set an update timer
  whose `OnUpdate` names the player: about 75 from a quest's own function, a stage or a load (distance, cell,
  location; sight in four), 14 from an effect on the player or a player alias, 6 from a hit, a death or a combat
  event, and 11 and the four word wall scripts from a trigger or an activation. The player's sight is asked in 26
  scripts and registered for in 14. *Counted from the scripts' sources (2026-11-27, `papyrus-guest-scripts.md`).*
- **E4. A condition names the player in four ways.** As its subject or target; by running on a fixed reference or
  a quest alias that is the player; by a parameter that is the player; and by functions that read this game's
  player themselves: `GetPCIsClass`, `GetPCIsRace`, `GetPCIsSex`, `GetPCInFaction` (129 to 132), and the
  intimidation and bribe checks (dialogue's E2). `GetIsID` 21487 compares base forms. Each item is judged alone by
  `TESConditionItem::IsTrue` 29924. *The four ways stated in `conditions.md` (2026-10-28), not said how; 29924's
  layout checked against CommonLibSSE-NG and IDA (2026-10-14); 21487 read (IDA, 1.7.104, 2026-11-23).* On
  PlayerRef run 1,301 of vanilla's 15,449 menu lines, and 120 condition items of magic effects and 228 of spells'
  effect entries. *Stated in `dialogue.md` and `conditions.md`, counted from the plugins' records.*
- **E5. A story event is raised in the game where the deed happens, about that game's player.** An arrival's is
  queued by `PlayerCharacter::SetParentCell`; a kill's is built in `Actor::KillImpl` (the note's 32282) with the
  victim, then the killer; each is queued by `BGSStoryEventManager::AddEvent_Impl` 32359. *Read (IDA, 1.6.1170,
  2026-10-27 and 2026-10-28, `story-manager.md`).* A kill and an assault are raised in every game that plays
  them. *Stated in the same note, from a spike whose write-up is gone.* How the story then judges an event:
  world's E5.
- **E6. A script's box holds its script until this game's player answers.** `Message.Show` 55255, for a message
  flagged as a box (`BGSMessage` flags bit 0), queues a `MessageBoxMenu` (52271) and suspends the calling script;
  unflagged, it shows a HUD line and returns at once. `Debug.MessageBox` 55376 always opens the menu (52269).
  *Read (IDA, 1.7.104, 2026-12-01, `papyrus-guest-scripts.md`).*

Not listed, said in other files: a script's call with no target reaching this game's player and screen
([the party's](the-partys.md) E1); an activation's screen half and a lever furniture working only for this game's
player, a stage's and the story's conditions judged against this game's player, a script's sight being this game's
camera, and one call at a time inside a script object ([world](../features/world.md) E1, E2, E4, E5, E7, E8); a
conversation being with this game's player and a speaker facing it ([dialogue](../features/dialogue.md) E1 to E5);
item events reaching only what holds the reference ([items](../features/items.md) E5); crime kept for this game's
player ([crime](../features/crime.md) E1); an NPC's senses of it ([stealth](../features/stealth.md) E3); who may
kill a protected NPC ([death](../features/death.md) E2); a follower's package holding this game's player
([followers](../features/followers.md) E1). No note reads how a scene casts its actors, or how a
forced greeting or a courier finds the player.
