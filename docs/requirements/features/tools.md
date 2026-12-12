# Tools

What the mod itself puts in front of a player, beyond Skyrim's own screens: the chat and what it announces, the
party's list, each player's marker on the others' maps and the shared difficulty. Also the developer tools (chat
commands and the console), which only have to work well enough to debug with.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **Who is in the party, and each player's name, level and health** ([session](session.md)'s and
  [actors](actors.md)' lists): the same on every game, a character's as its own game has it. The party's list (R3)
  only shows them.
- **A joiner has them as they are now** ([arriving later](../general/arriving-later.md) R1): the party's list and
  the difficulty (R4).
- **Nothing is said again for a joiner, and its arrival says nothing but itself**
  ([arriving later](../general/arriving-later.md) R3, R4): a joiner's chat holds no line from before it came and
  names nobody who was already there as joining.
- **Every game is told who killed a player** ([between players](../party/between-players.md) R3,
  [each player's own](../party/each-players-own.md) R5). R2 here says where.
- **A refusal whose cause the player cannot see says why, to that player alone**
  ([own game first](../general/own-game-first.md) R2): a conversation that cannot start, a line that is another
  player's to say, a guest's own save or load ([session](session.md) R3).
- **Skyrim's own notices stay Skyrim's:** one about a player's own action is on that player's screen alone
  ([each player's own](../party/each-players-own.md) R8), the story's is on every screen
  ([the party's](../party/the-partys.md) R10). The chat neither repeats nor replaces them.
- **Players can always hurt each other** ([between players](../party/between-players.md) R1): no setting turns it
  off.

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. Any player can type a line to the party.** Every player reads it, the typer too, under the typer's
  character's name and as typed. While a player types, its keys do nothing else: its character neither moves nor
  acts, and a line given up is sent to nobody. Nothing a player types can read as a line of the mod's own.
- **R2. What the mod has to tell players, it says in the chat.** Every player reads: that a player joined, left or
  died (a death stands out, in red), and who killed it when another player did; which line a player picked in a
  conversation, under the picker's name ([dialogue](dialogue.md) R6); what a player spent, never what it gained;
  what the party found or was given (a quest's item, a key, the story's gift); and which command a player typed
  (R6). One player alone reads why it was refused, and how a mistyped command is used. A player is named as its
  character is named then.
- **R3. The party's list shows every other player:** its name, its level and its health as they are now, and which of
  them is the host's.
- **R4. The difficulty is the host's.** A guest plays at it from the moment it joins, follows the host's change at
  once, cannot set its own while in the session, and has its own back when it leaves.
- **R5. Each player finds the others on its map and compass.** Every other player has a marker on a player's world
  map and local map, outdoors and in an interior, with that player's name readable without pointing at it, and an
  icon on its compass. The marker moves with its player, also while the map is open. A dead player's marker stays
  on its body, or where the body lay while it does not show (one turned to ash:
  [between players](../party/between-players.md) R2). It goes from every game when its player leaves and is back,
  once, when that player returns. It is apart from the party's one map marker
  ([the party's](../party/the-partys.md) R9), which it never moves or removes.
  Followers get no marker of ours: only what Skyrim itself shows.
- **R6. Developer tools work well enough to debug with.** The chat's commands (a line starting with `/`, not sent as a
  line of chat, only named as R2 says: `/tpa`, `/settime`, `/spawn`, `/weather`, `/killall`, `/leash`, `/heal`,
  `/god`, `/killmove` and the rest) and Skyrim's console are for testing and debugging, any player's to use. Each
  should roughly do what its name says in the one world; how it treats several players, a joiner or a load need not be
  exact, and the simplest behaviour that works is fine. Nothing else in these requirements depends on them.

Out of scope:

- Fixing Skyrim's own faults (clutter creeping above 60 frames a second, the crash on a mid-frame `coc`). Useful,
  but not this mod's: they belong in a separate package at some point. The fixes the mod carries today are listed
  in `docs/progress.md`.
- A player list with kick and a settings screen; reporting a bug and reading performance (`/bug`, `/export`,
  `/perf`); the join's screens ([session](session.md) R1, R6); a switch for players hurting each other, which is
  decided against.

Checked by: who is in the party, with name and level `HostAuthorityTests "[Session]"` (the player list cases),
`"[Player]"`, `"[Chat]"` (a renamed player), `GameTests "[names][shared]"`; a joiner `HostAuthorityTests
"[Session]"` (a newcomer learns everyone, and joins at the host's difficulty), `"[Player]"`, `GameTests
"[death][session]"` (its chat names nobody joining); a refusal to one player `HostAuthorityTests "[Dialogue]"`,
`GameTests "[dialogue]"`, `"[save]"`, `"[load]"`, `UnitTests "[dialogue]"`, on the duo `dialogue-refused-start`,
`dialogue-question-answered-by-who-can`, `guest-cannot-save`, `guest-cannot-load`. R1 `HostAuthorityTests
"[Chat]"`, on the duo `chat-reaches-everyone`. R2 a join, a leave and a death `GameTests "[death][session]"`,
`"[steam]"`, `HostAuthorityTests "[Session]"`, on the duo `loaded-save-hosts-then-joins-friend` (the join alone);
the killer `GameTests "[death][friendly-fire]"`, `HostAuthorityTests "[Session]"`, on the duo `friendly-fire-kill`,
`kill-move-kills-guest`; who said what `GameTests "[dialogue]"`, `HostAuthorityTests "[Dialogue]"`, on the duo
`dialogue-options-are-the-hosts`; spending `GameTests "[purse]"`, `HostAuthorityTests "[Purse]"`, on the duo
`income-shared-spend-own`; what the party got `HostAuthorityTests "[PartyItems]"`, on the duo
`party-reward-reaches-everyone`, `party-item-moves-host` and `-guest`. R3 on the duo `party-panel`,
`party-shows-levels`, `guest-joins-by-invite`. R4 `GameTests "[session][settings]"`, `HostAuthorityTests
"[Session]"`. R5 `GameTests "[party-markers][shared]"`, `"[party-markers][session]"`, `UnitTests
"[party-markers]"` (the compass's bearing), on the duo `party-compass-markers`, `party-world-map-markers`. R6
`UnitTests "[dev-commands]"`, `"[console-commands]"`, `GameTests "[dev-commands]"`, `"[world][console]"`,
`HostAuthorityTests "[DevTools]"`, `"[Console]"`, on the duo `guest_console_spawns_and_world_sync`,
`killmove-odds-every-swing`, `world-changes-reach-guest`.

Nothing checks: a dead player's marker, or the compass's icon in a fast test (R5); the party's list in the fast
tests (only that each game is told who is there, with name and level), health in it beyond being shown, or a third
player on the duo, where `party-panel` passes alone and fails after other scenarios (`docs/progress.md`); that
typing moves nothing, but on the duo; a leave's or a death's line on the duo, or its red; the difficulty after the
host's load.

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
- **E6. A cell unloaded in the middle of a frame leaves that frame's draw reading freed portals.** The camera's
  portal entry is filled from the current cell once a frame (13408); an unload later in the same `Main::Update`
  frees the cell's portals (19056); the frame's draw (36559, its culling job 36643) then walks a room's portal
  list. *Measured 2026-10-11 (`docs/re/crashes/2026-10-11-qasmoke-exit-portal-graph.md`): the crash came 2 of 2
  in a game without the mod; the three calls in one frame by probes, the freed portal by heap history and a guard
  page.*
- **E7. A single non-finite sound emitter position latches XAudio2 silent until the game restarts.** Every source voice
  routes to both the mastering voice and `g_reverbSubmixVoice` 410140 (`BSXAudio2Audio::CreateSourceVoice` 67955), and
  `BSAudioManager::UpdateMovingSounds` 67707 passes each followed `NiAVObject`'s live `world.translate` to
  `BSXAudio2GameSound::SetEmitterPositionImpl` 68007 and `BSXAudio2GameSound::UpdateEmitterPosition` 68005. In 68005,
  the `dist < maxDist` comparison (`comiss` / `jb`) admits a NaN distance into `X3DAudioCalculate` and writes NaN
  coefficients unchecked to `SetOutputMatrix` on the mastering voice and reverb submix; the reverb XAPO's feedback
  delay lines keep the NaN indefinitely, silencing the master mix until restart. *Read (IDA, 1.7.104, 2026-12-03 and
  2026-12-04, `audio.md`, "The full mute"). Measured 2026-12-03 and 2026-12-04 on the duo (a NaN head node with a
  voice line latched the mastering bus to NaN until restart).*

Not listed, said in another file: Havok stepping by 1/60 s whatever the frame rate, so that above 60 frames a second a
step is longer than its frame ([close enough](../general/close-enough.md)'s E3). Not listed: where Skyrim draws its
menus and its cursor (`ui-rendering.md`), which constrains how the mod's screens are drawn, not what they show; how a
message box is queued (`message-boxes.md`: the story's box is [who the player is](../party/who-the-player-is.md)'s);
the clock a set hour runs on ([the same on every game](../general/same-on-every-game.md)'s E2) and a move of a player
inside its cell ([travel](travel.md)'s E1); the settings `/gravity` and `/speed` write, each game's own
(`dev-commands.md`); what the console prints, and that it takes `ID.command` only for an id that starts with a letter
(`console.md`). `docs/design/engine-split.md` names three more places as engine bug fixes: `BSThread` and
`BSTaskletManager` only name threads for the developer's tools, and `SkillsMenu` is one of the menus [time](time.md)'s
E5 lists. Left out as not read: how the map and the compass draw a marker (`MapMenu::RefreshMarkers` 53111 and
`Compass::Update` 51668 are only named in `docs/re/ENGINE_REFERENCE.md`); the party's own marker is [the
party's](../party/the-partys.md)'s E7.