# Tools

What the mod itself puts in front of a player, beyond Skyrim's own screens: the chat and what it announces, the
party's list, each player's marker on the others' maps, the chat's commands, the settings the party shares, and what
the console does with several players.
Also the faults of Skyrim's own that the mod fixes in every game.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **Who is in the party, and each player's name, level and health** ([session](session.md)'s and
  [actors](actors.md)' lists): the same on every game, a character's as its own game has it. The party's list (R3)
  only shows them.
- **A joiner has them as they are now** ([arriving later](../general/arriving-later.md) R1): the party's list, the
  difficulty and every setting the party shares (R5).
- **Nothing is said again for a joiner, and its arrival says nothing but itself**
  ([arriving later](../general/arriving-later.md) R3, R4): a joiner's chat holds no line from before it came and
  names nobody who was already there as joining.
- **Every game says when a player joins or leaves** ([session](session.md)'s list) **and who killed a player**
  ([between players](../party/between-players.md) R3, [each player's own](../party/each-players-own.md) R5). R2
  here says where.
- **A refusal whose cause the player cannot see says why, to that player alone**
  ([own game first](../general/own-game-first.md) R2): a conversation that cannot start, a line that is another
  player's to say, a guest's own save or load ([session](session.md) R3).
- **Skyrim's own notices stay Skyrim's:** one about a player's own action is on that player's screen alone
  ([each player's own](../party/each-players-own.md) R8), the story's is on every screen
  ([the party's](../party/the-partys.md) R10). The chat neither repeats nor replaces them.
- **What the console changes in the world reaches every game**
  ([the same on every game](../general/same-on-every-game.md) R2), and where the host's console puts an object
  stands over a player's push ([own game first](../general/own-game-first.md) R3).
- **The console's move of a player's character is a travel** ([travel](travel.md) R1): the party goes along. The
  console pauses nothing in a session ([travel](travel.md) R5), and a guest's console save or load is refused like
  any other ([session](session.md) R3).
- **The host's player is a player like any other** ([own game first](../general/own-game-first.md) R6): no chat
  command and no console line is the host's player's alone.
- **Players can always hurt each other** ([between players](../party/between-players.md) R1): no setting turns it
  off.

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. Any player can type a line to the party.** Every player reads it, the typer too, under the typer's
  character's name and as typed. While a player types, its keys do nothing else: its character neither moves nor
  acts, and a line given up is sent to nobody. Nothing a player types can read as a line of the mod's own.
- **R2. What the mod has to tell players, it says in the chat.** Every player reads: that a player joined, left or
  died (a death stands out, in red), and who killed it when another player did; who said which line of a
  conversation, under the speaker's name; what a player spent, never what it gained; what the party found or was
  given (a quest's item, a key, the story's gift); and which command a player typed (R4). One player alone reads why
  it was refused, and how a mistyped command is used. A player is named as its character is named then.
- **R3. The party's list shows every other player:** its name, its level and its health as they are now, and which
  of them is the host's.
- **R4. A chat command is any player's, and it acts for the whole party.** A line that starts with `/` is a command
  and is said to nobody. What each does:
  - *`/tpa`* brings every other player onto the typer's spot at once, from anywhere, within the cell too, a dead
    player as well ([spectating](spectating.md) R3); the typer stays where it is.
  - *`/settime`* sets the hour of the one clock, for every game.
  - *A dev command about the world* (`/spawn`, `/weather`, `/killall`, `/leash`) is done in the one world: a spawn
    appears beside the typer's character, a spawned horse is the party's to ride, `/killall` kills the enemies
    around and never a player's character, and `/leash off` lets guests stray with no countdown
    ([travel](travel.md) R2) until `/leash on`.
  - *A dev command about players* (`/heal`, `/god`, `/speed`, `/gravity`, `/shouts`, `/gear`, `/lootbox`) acts on
    every player's own character, whoever typed it.
  - *`/reset`* puts back what the dev commands changed, for everyone.
- **R5. A setting the party shares is one for every game.** The difficulty is the host's: a guest plays at it from
  the moment it joins, follows the host's change at once, cannot set its own while in the session, and has its own
  back when it leaves. The kill move odds are any player's to set (`/killmove`): at N, a swing at a victim its
  attacker may kill is a kill move N times in a hundred, the killing blow or not, other enemies near or not;
  `/killmove default` gives back Skyrim's own rule.
- **R6. The console works for every player as in Skyrim.** A line about the typer's own character (its items, its
  values, its level and skills, its words, god mode, a quest that is its own, its screen, where it stands) acts on
  that character and no other player's. A line about the world (placing or spawning, any other reference or actor
  changed, a quest's stage, a global, the weather, the factions a crime is held in, a kill) is done in the one
  world, the host's, and every game has the result, a guest's line as the host's. A question (`GetPos`,
  `GetLocked`) is answered by the typer's own game.
- **R7. Two faults of Skyrim's own are fixed in every game, in a session or not.** Resting objects stay at rest at
  any frame rate: above 60 frames a second Skyrim's clutter wakes and creeps across a room, in single player too.
  And a jump out of an interior in the middle of a frame (the console's `coc`) does not crash the game. A game that
  also runs a community fix for the first (HIGGS, HavokFix, SSE Display Tweaks) plays the same.
- **R8. Each player finds the others on its map and compass.** Every other player has a marker on a player's world
  map and local map, outdoors and in an interior, with that player's name readable without pointing at it, and an
  icon on its compass. The marker moves with its player, also while the map is open. It goes from every game when
  its player leaves and is back, once, when that player returns. It is apart from the party's one map marker
  ([the party's](../party/the-partys.md) R9), which it never moves or removes.

Out of scope for now: a player list with kick and a settings screen; reporting a bug and reading the game's
performance (`/bug`, `/export`, `/perf`: for developers); the join's screens ([session](session.md) R1, R6); a switch
for players hurting each other, which is decided against.

Checked by: who is in the party, with name and level `HostAuthorityTests "[Session]"` (the player list cases),
`"[Player]"`, `"[Chat]"` (a renamed player), `GameTests "[names][shared]"`; a joiner `HostAuthorityTests "[Session]"`
(a newcomer learns everyone, and joins at the host's difficulty), `"[Player]"`, `GameTests "[death][session]"` (its
chat names nobody joining); a refusal to one player `HostAuthorityTests "[Dialogue]"`, `GameTests "[dialogue]"`,
`"[save]"`, `"[load]"`, `UnitTests "[dialogue]"`, on the duo `dialogue-refused-start`,
`dialogue-question-answered-by-who-can`, `guest-cannot-save`, `guest-cannot-load`; the console's changes
`GameTests "[physics][placed]"`, on the duo `world-changes-reach-guest`. R1 `HostAuthorityTests "[Chat]"`, on the duo
`chat-reaches-everyone`. R2 a join, a leave and a death `GameTests "[death][session]"`, `"[steam]"`,
`HostAuthorityTests "[Session]"`, on the duo `loaded-save-hosts-then-joins-friend` (the join alone); the killer
`GameTests "[death][friendly-fire]"`, `HostAuthorityTests "[Session]"`, on the duo `friendly-fire-kill`,
`kill-move-kills-guest`; who said what `GameTests "[dialogue]"`, `HostAuthorityTests "[Dialogue]"`, on the duo
`dialogue-options-are-the-hosts`; spending `GameTests "[purse]"`, `HostAuthorityTests "[Purse]"`, on the duo
`income-shared-spend-own`; what the party got `HostAuthorityTests "[PartyItems]"`, on the duo
`party-reward-reaches-everyone`, `party-item-moves-host` and `-guest`; a command and its typer
`HostAuthorityTests "[DevTools]"`, its usage `UnitTests "[dev-commands]"`. R3 on the duo `party-panel`,
`party-shows-levels`, `guest-joins-by-invite`. R4 `/tpa` `GameTests "[travel]"`, `"[death][travel]"`,
`HostAuthorityTests "[Characters]"`; `/settime` `HostAuthorityTests "[Time]"`; `/leash`
`HostAuthorityTests "[Leash]"`; the dev commands `UnitTests "[dev-commands]"`, `GameTests "[dev-commands]"`,
`HostAuthorityTests "[DevTools]"`. R5 the difficulty `GameTests "[session][settings]"`,
`HostAuthorityTests "[Session]"`; the odds `UnitTests "[dev-commands][kill-move]"`,
`GameTests "[dev-commands][kill-move]"`, on the duo `killmove-odds-every-swing`. R6 `GameTests "[world][console]"`,
`"[world][console][system-quests]"`, `UnitTests "[console-commands]"`, `"[reach][console]"`,
`HostAuthorityTests "[Console]"`, on the duo `guest_console_spawns_and_world_sync`, `guest-console-teaches-own-word`,
`client-beast-form-stays-client`, `party-shows-levels` (a guest's `advlevel` is its own). R7
`UnitTests "[physics][havok-step]"` for the resting objects; the crash only by hand, with the repro recipe
`qasmoke-exit`. R8 `GameTests "[party-markers][shared]"`, `"[party-markers][session]"`, `UnitTests "[party-markers]"`
(the compass's bearing), on the duo `party-compass-markers`, `party-world-map-markers`.

Nothing checks: a dead player's marker, or the compass's icon in a fast test (R8); the party's list in the fast tests
(only that each game is told who is there, with name and level), health in it beyond being shown, or a third player on
the duo, where `party-panel` passes alone and fails after other scenarios (`docs/progress.md`); that typing moves
nothing, but on the duo; a leave's or a death's line on the duo, or its red; a typed command's line on any screen (the
fast tests have every game told the line and its typer); a joiner having the kill move odds, the leash's state or what
`/speed` and `/gravity` set; any setting after the host's load; an NPC's swing under the odds; `/settime` and `/leash`
in whole games or on the duo; `/weather`, `/speed`, `/gravity`, `/shouts`, `/gear` and `/lootbox` anywhere but as the
console lines they are made of; a console line aimed at another player's character, the console's `killall`, or a
question's answer; that the resting objects stay at rest in Skyrim (the duo's flow was dropped: it passed with the fix
left out, `docs/bugs.md`, "S4 has no Skyrim check"), or beside a community fix; the crash's fix beside SCN-Crash-fix
(`docs/progress.md`: not run). Open in `docs/bugs.md`: a guest's `player.unequipall` does nothing ("A guest's console
line on its own player"), and other console functions of that kind are not yet sorted.

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how.

- **E1. A console line is queued, then run later in the same frame.** `Console::ExecuteCommand` 442672 only
  queues it; `Console::RunQueuedCommands` 442673, from `Main::Update`, compiles and runs each
  (`Script::CompileAndRun_Impl` 441582, `ScriptCompiler::Compile` 21954, `Script::Invoke` 21886,
  `Script::ExecuteOperation` 23329). A function is looked up in one of two tables (`Script::LookupFunction` 21963:
  console and debug commands, and gameplay and world functions). *Stated as verified in IDA (2026-10-21,
  `console.md`); the signatures read (IDA, 1.7.104 and 1.6.1170, date not recorded).*
- **E2. The command table does not say whom a function acts on.** Each entry has a flag for taking a reference
  (`+0x20`). `UnequipAll` (22352) has it clear and unequips the line's reference; `TeachWord` 22294 and
  `UnlockWord` 22295 have it clear and act only on the game's own player (14639, 40629, 40630); the commands
  Skyrim names `PC` (`ModPCMiscStat` 22207, `AdvancePCLevel` 22327 and seven more) take no reference and act on
  the game's own player; `SetStage` 22151 sets a stage of that game's own quest (25004). *Read 2026-12-04 and
  2026-12-05 (IDA, 1.7.104, `console.md`). Measured the same days: a guest's `modpcmiscstat` run in the host's
  game raised the host's count by 3 and left its own at 0, and its `player.unequipall` changed nothing on its
  character.*
- **E3. The console's `killall` kills every actor near, and `tgm` is one byte on a game's own player.**
  `ConsoleFunc::KillAllActors` 441586 queues a kill for every actor in high process, other players' characters
  and followers too. `tgm` 22814 is `PlayerCharacter::SetGodMode` 40500 of the opposite of `IsInGodMode` 40501.
  *Read 2026-11-16 (IDA, 1.7.104, `dev-commands.md`).*
- **E4. Skyrim's kill moves have no chance in them.** The root idles ask for the global `KillMove` at 1,
  `ShouldAttackKill`, `IsLastHostileActor`, an angle, an attack state and a weapon, with no random percent.
  `ShouldAttackKill` 21744 is `Actor::WouldAttackKill` 38559: the target alive and the attacker's to kill (37229),
  and a probe hit that would be fatal. `IsLastHostileActor` 21743 is true with no hostile actor near, or the
  subject the only one. The global `KillMoveRandom` is read by no condition and no code, and nothing calls the
  kill cam's odds roll (26452). *Read 2026-11-16 and 2026-11-22 (IDA, 1.7.104, and the four masters' records,
  `dev-commands.md`). Measured 2026-11-22: with the fatal test kept, three swings at a wolf of 1000 health were
  plain swings.*
- **E5. Each game applies its own difficulty where damage is done.** `Actor::DoDamage` 37335 applies its game's
  difficulty multiplier (26503) unless its caller's flag is set and the multiplier is 1 or more; of all its
  callers only a landing's fall damage sets the flag. *Read 2026-12-07 (IDA, 1.7.104, `combat-damage.md`;
  [combat](combat.md)'s E1).*
- **E6. Havok steps by 1/60 s whatever the frame rate** (77850, `fMaxTime:HAVOK` 389102), so above 60 frames a
  second a step is longer than its frame. *Stated in `physics.md`, "Havok's step" (2026-11-01), not said how
  ([close enough](../general/close-enough.md)'s E3). Measured there: at 60 frames a second with the step at
  0.04 s, 26 more objects of an inn stayed awake and one moved 114 units in a minute. That the playtest saw it in
  single player at 144 Hz is stated, not measured here.*
- **E7. A cell unloaded in the middle of a frame leaves that frame's draw reading freed portals.** The camera's
  portal entry is filled from the current cell once a frame (13408); an unload later in the same `Main::Update`
  frees the cell's portals (19056); the frame's draw (36559, its culling job 36643) then walks a room's portal
  list. *Measured 2026-10-11 (`docs/re/crashes/2026-10-11-qasmoke-exit-portal-graph.md`): the crash came 2 of 2
  in a game without the mod; the three calls in one frame by probes, the freed portal by heap history and a guard
  page.*

Not listed: where Skyrim draws its menus and its cursor (`ui-rendering.md`), which constrains how the mod's screens
are drawn, not what they show; how a message box is queued (`message-boxes.md`: the story's box is
[who the player is](../party/who-the-player-is.md)'s); the clock a set hour runs on
([the same on every game](../general/same-on-every-game.md)'s E2) and a move of a player inside its cell
([travel](travel.md)'s E1); the settings `/gravity` and `/speed` write, each game's own (`dev-commands.md`); what
the console prints, and that it takes `ID.command` only for an id that starts with a letter (`console.md`).
`docs/design/engine-split.md` names three more places as engine bug fixes (`BSThread`, `BSTaskletManager`,
`SkillsMenu`); no note says what each fixes.

## Open questions

- **Which commands a player's game has.** Today every player can type every one, the cheats too (`/god`, `/gear`,
  `/spawn`, `/killall`), and one player's `/god` or `/heal` acts on all. Are the dev commands part of the game,
  the host's alone to type, or left out of what players get?
- **`/leash off`.** It lets a guest walk to where the host's game has nothing loaded, against the party being kept
  together ([actors](actors.md) R1). A developer's switch only, or the party's to choose?
- **Whose a setting is, and how long it lasts.** The difficulty is the host's alone; the kill move odds, the hour
  and the leash are any player's. Meant? And do the odds hold for a joiner, after the host's load and in the next
  session, or end with the session as a guest's difficulty does?
- **The console and another player.** A line aimed at another player's character (`additem`, `setav`, `kill`), and
  the console's `killall`, which takes players with it (E3): do they act on that player, or only on NPCs?
- **What is worth a line to everyone.** A spend is told and a gain is not; a player killed by an NPC or a fall
  names no cause; a level-up, a quest's turn and a travel say nothing. Is today's list the one wanted?
- **Skyrim's own faults.** Two are fixed because play met them. Is fixing Skyrim's faults the mod's to do in
  general, as the community's fix mods do, or only where playing together runs into one?
- **A dead player's marker, and the follower's.** Does a dead player keep its marker, on its body, and should the
  party's follower have one?
