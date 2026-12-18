# Session

One player's game is everyone's: friends join it by a Steam invite, play their own characters in its world, leave and
come back, and follow its saves and loads.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **Who is in the party:** the same on every game. Where it is shown, and how a join or a leave is said, is
  [tools](tools.md) R2 and R3.

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. A Steam invite is all it takes.** A player in their own game can invite friends at any moment; a friend who
  accepts is brought in, from the main menu or out of a game of their own, with no address or setup. A host playing
  alone who accepts an invite leaves its own session to join; one with guests in its game is told to end it first,
  and a guest who accepts an invite to another session is told to leave the one it is in first. While the host's
  game cannot save, a join waits and says why; one that has waited some minutes is refused and says so (R6).
- **R2. A guest plays its own character, and keeps it.** Made with Skyrim's character creation or brought along: on
  joining it picks a character the host's save keeps for it, one of its own, or a new one, and backing out leaves its
  own game as it was, in the menu or the game it accepted from. All three are offered wherever it accepts the invite
  (**new**: a new one from inside a game of its own); out of a game of its own it can also bring the character it is
  playing. The pick shows each character as it will enter: the name and level listed are the ones it then plays with
  (**new** where the host's save and the guest's own record of it differ). A new character plays no intro: it starts
  in the prisoner's clothes, with the spells Skyrim gives a new character of its race. A character that has played
  elsewhere since comes as it is now: the newer record wins. Its timed effects and cooldowns run on only while it
  plays. Coming back, it is as it was when it left, and it arrives at the party like any joiner ([travel](travel.md)
  R3; **new**). However the session ended for it (its own crash, a lost connection, the host quitting without saving),
  it loses at most the last moments of play. When the host loads a save, it is as that save has it; a save from before
  it joined does not have it, and then it keeps the character it plays, counted as having had all that save's story
  has handed out ([the party's](../party/the-partys.md) R2).
- **R3. Saving and loading are the host's.** A guest's own save or load does nothing and says why (its autosaves say
  so once), and its Load menu lists no saves. The host may load any of its saves. A load that is refused leaves the
  party playing and says why. A load that runs brings every player into the save the host chose: the host's save
  keeps the whole party, and every guest goes along without joining again. A guest whose game cannot get that world
  tries again or leaves (R4); the others play on in it.
- **R4. A player leaving leaves nothing stuck.** However it leaves (a quit, a crash, a lost connection, which is a
  leave once the link is known lost, 30 to 60 s after its last answer): its character is gone from every game,
  whatever it was doing with others ends, what it held is free, and the others carry on. The leaver's own game is as
  it was before the session, its own saves, difficulty and settings untouched ([tools](tools.md) R4), and says why;
  coming back is a join like any other (R1, R2).
- **R5. The host leaving ends the session,** and every guest is told why.
- **R6. A join that cannot happen says why,** in words the joiner can act on (another version, other mods, a party as
  large as Steam's lobby allows, a host that cannot be reached). The host is told too, of a join that reached its
  game. A game that was refused affects nothing in the host's game. A join that cannot finish (the host's world never
  arrives) ends and says why; it does not wait for ever.

Accepted: the host's game may hitch while someone joins, and a guest's while the host saves.

A link is known lost once it has heard nothing for 30 s (`Net::kSilenceMs`, every transport: enet's peers and the
Steam connection under them); enet notices at its next resend, so between 30 and 60 s after the last answer (43.5 s
measured, `UnitTests "[silence]"`). A game services no network during a load screen, and enet's own limit (5 to
30 s, 7.5 s on loopback) dropped a guest during the host's 15.6 s load into the fine's release
(`guest-guard-arrest-fine`, 2026-12-18): a load shorter than 30 s now keeps everyone. **Open:** (1) a game could
announce a load before its load screen, so that only an announced load gets a long limit and a crash is still known
in seconds; (2) a game could service its network during a load screen (a thread that keeps acknowledging while the
main thread loads), which removes the reason for the limit.

Out of scope for now: keeping someone out other than by not inviting them (a kick, a limit the host sets, a password);
a grace time in which a guest whose connection dropped plays on where it stood.

Checked by: the same on every game on the duo `party-panel`; arriving later `GameTests "[join][save-sync]"`,
`"[join-placement]"`, on the duo `guest-brings-character-into-hosts-world`, `late-join-gets-quests`,
`guest-arrival-leaves-host-in-place`; R1 `GameTests "[steam]"`, on the duo `guest-joins-by-invite`,
`loaded-save-hosts-then-joins-friend`; R2 `GameTests "[records][rewards][join]"`, `"[records][knowledge]"`,
`"[records][potions]"`, `"[join][pick]"`, `"[join][creation]"`, `"[join][saves]"` (a join after the host loaded a
save that lacks the joiner's character, then one that has it), on the duo `guest-makes-character-then-joins`,
`guest-picks-character-at-join`, `guest_keeps_own_state_on_reload`; R3 `GameTests "[load]"`, `"[save]"`, on the duo
`guest-cannot-save`, `guest-cannot-load`, `guest_keeps_own_state_on_reload`, `host-menu-loads-party`; R4 `GameTests
"[session-exit]"`, on the duo `guest-quits-to-main-menu`, `mounted-guest-leaves`, `dialogue-guest-leaves-mid-line`;
R5 `GameTests "[session]"`, no duo scenario, a silent host (load screen or gone) `UnitTests "[silence]"`; R6
`GameTests "[join]"`, `"[session][network]"`, on the duo `join-panel-shows-refusal`, `join-refused-plugins-differ`.
Nothing checks R4 for a game that crashed or was closed, the host loading, with a guest playing, a save from before
that guest joined (R2: `"[join][saves]"` has the guest leave first), the pick showing the character that enters (R2),
a guest that cannot get the loaded world (R3), or a guest accepting an invite to another session (R1).
Holding today's opposite: a returning player stands where it left (`GameTests "[join][join-placement]"`), not at
the party (R2); the pick offers no new character from inside a game (`UnitTests "[join]"`, the picker's list; R2);
in a game the host's Journal lists and loads only the loaded playthrough's saves (`GameTests "[load][saves]"`,
`UnitTests "[save]"`; R3); a guest whose host dropped and came back is in the session again by itself (`GameTests
"[session]"`, the first flow; R4).

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date) or **measured** (seen in the games).
From `docs/re/systems/save-game.md` unless another file is named.

- **E1. Every save is one function.** `BGSSaveLoadManager::Save_Impl` 35727 is called by the console, the Journal,
  the autosaves and the quicksave key, and none of them reads its result. *Read (IDA, 1.6.1170, 2026-10-23).*
  Device-2 saves (console and Journal) serialize synchronously on the calling thread and freeze the Papyrus VM
  (`FreezeAndWait` 54015 -> 53958 -> `IsCompletelyFrozen` 104770), while `Console::RunQueuedCommands` 442673 runs in
  `Main::Update` 36564 after the actor and VM job stages have started. Running a device-2 save while a VM worker is
  active in 104767 deadlocks on `SkyrimVM::frozenLock` and `frozenStacksLock` (via 53922 and 104770). *Read (IDA,
  1.6.1170, 2026-10-29, `docs/re/crashes/2026-10-29-synchronous-save-phase.md`, "Native lock cycle"); measured
  2026-10-29 (startup `save` hung the main loop for 10 s, confirmed by watchdog stacks).*
- **E2. Skyrim refuses a save at some moments.** `CanSaveGame` 35734 is false while the player is dying or dead, in
  VATS, getting on or off a mount, in a synchronized animation or in an animated, transition or furniture camera;
  35727 also asks `UI::IsSavingAllowed` 82077, which wants every open menu to allow saving. *Read (IDA, 2026-12-04 and
  2026-11-24). Measured: no save with the Dialogue Menu open.*
- **E3. A load in a running game is a revert and then the save's changes,** on the main thread
  (`Thread::LoadGame_HookTarget` 35600): every form the save lists is put back to its plugin state, forms the game
  changed that the save does not list too (35566), then each takes the save's data. Quickload (52251 through 35769)
  and the main menu's Continue (52117) reach it without passing `Load_Impl` 35728, and Continue takes the newest
  save file of any character. *Read (IDA, 1.7.104, 2026-11-23 and 2026-11-27).* The one failure return found in
  35600 branches off before 35779 prepares the load, so before the revert; none was found after it. *Read in IDA
  by a reviewer 2026-12-11 (1.7.104), not re-read.*
- **E4. A save's character is in its file name, not in the file.** The name carries the id and a modded flag
  (parsed by 109348); a load sets the game's current character from the loaded file's name (442580), and a name
  without the engine's fields gives character 0. The Journal's Save and Load list the current character's saves
  (52924). *Read (IDA, 1.7.104, 2026-11-08 and 2026-11-27); the flag as half of the id also measured 2026-11-27.*
- **E5. A save writes its player in with the world.** The player's change form (`Actor::SaveGame` 37649, then
  `PlayerCharacter::SaveGame`: inventory with favourites, active effects, cooldowns, trainings, camera) and the
  save's global data (misc stats 36834, magic favourites 52012, player controls) lie beside the quest log and the
  world's forms in the one file. *Read (IDA, 1.7.104, 2026-11-23, `player-save-state.md`); the quest log beside it
  stated in `save-game.md` (2026-10-24), not said how.* The loaders of that global data (misc stats 36835, magic
  favourites 52013, player controls 42363) check no bounds: the count reader 36004 takes 1, 2 or 4 bytes by its low
  2 bits (3 reads nothing), and the string reader 36002 copies a u16 length into a 1024-byte stack buffer, so a
  longer name overflows the stack. *Read (IDA, 1.7.104, 2026-11-23, `player-save-state.md`).*
- **E6. Quitting to the main menu happens frames later.** `Game.QuitToMainMenu` 55490 queues a fade whose callback
  (55646) only sets `Main::resetGame`; the main loop's reset then opens the menu. *Read (IDA, 1.7.104, 2026-11-18).
  That the callback runs at the fade's end is inferred; measured: the menu came about 2 s after the leave.*
- **E7. SKSE's loader starts the game without Steam's launch arguments.** An invite accepted with the game closed
  gives Steam's `+connect_lobby`; the loader's `CreateProcess` passes a null command line, so the game never has it.
  *Measured (the two-accounts closed-game test, `character-start.md`; date not recorded).*
- **E8. The Journal starts its loading fade before calling `BGSSaveLoadManager::Load_Impl` 35728, and nothing before
  the load takes the fade or the Journal away.** `JournalMenu::ProcessMessage` 53315 answers its load with a fade to
  black that stays (52848) and does not close the Journal; the fade's end (`FaderMenu::FadeDone` 51526) queues no
  hide for the `Fader Menu` and runs the callback (53344) that leads to `Load_Impl` 35728. `Load_Impl` answers 1 on
  every path and its callers ignore the answer. *Read (IDA, 1.7.104, 2026-12-11, `save-game.md`, "The Journal's load:
  a fade, then the load"); what closes the two menus in a load that runs was not read.*
- **E9. Closing the window destroys it before the game quits, and a frame can still run on it.** `WindowProc` 36649
  has no `WM_CLOSE` case: the X button and Alt+F4 go to `DefWindowProcA`, which destroys the window, and only its
  `WM_DESTROY` case sets `Main::quitGame`. `WinMain`'s loop (36544) pumps the messages, runs the frame if the window
  is active or `bAlwaysActive` (380768) is set, and only then tests `quitGame`. That frame's `Renderer::Begin` calls
  `WindowSizeChanged` 77238, which checks no result: on the gone window it resizes the swap chain, and
  `CreateSwapChainRenderTarget` reads through a back buffer it was not given. *Read (IDA, 1.7.104, 2026-11-27,
  `game-window.md`). Measured: a guest's crash dump of 2026-11-26 (Windows, native DXGI); under Wine the frame ran
  on the destroyed window without crashing.*
- **E10. A new game is the main menu's own callback, and a start by cell from the main menu skips it.**
  `NewGame_Enter` 52118 (bound to the menu's `StartNewGame`) starts the INI's intro quest and gives the game its
  character id (`BGSSaveLoadManager::GenerateCharacterID` 35757, a random id not yet in the character map).
  `PlayerCharacter::CenterOnCell_Impl` 40437 from the main menu enters a fresh world with neither: no intro, and
  the character id stays 0. *52118 and 40437 read (IDA, 1.6.1170, `character-start.md`, "Native bindings checked in
  IDA", date not recorded); 35757 read and the id 0 measured (1.7.104, 2026-11-28, `save-game.md`, "A game without a
  character").* Such a start's player carries development equipment, and a race's learned spells (vanilla: a
  Breton's Conjure Familiar, a Dunmer's Sparks, an Altmer's Fury) are given by the intro quest's script after naming
  (`MQ101QuestScript.AddRaceSpells`, quest `3372B`); the race's own spell list holds its abilities and powers.
  *Stated in `character-start.md` (the script from the vanilla source in `Data/Scripts.zip`), not said how.*

Not listed: how the Load menu builds its rows (52892, 35743) and the save file's compression (109333, 109334). They
constrain how a save is listed or carried, not what a player sees.
