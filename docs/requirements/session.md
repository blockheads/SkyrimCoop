# Session

One player's game is everyone's: friends join it by a Steam invite, play their own characters in its world, leave and
come back, and follow its saves and loads.

## Requirements

Skyrim's own behaviour is the base (README, "The base"); these are only what playing together adds. What a joiner
sees of each thing in the world (an actor's pose, an object's place, a quest's stage) is that thing's own file; here
is only that a joiner gets all of it.

- **R1. A Steam invite is all it takes.** A player in their own game can invite friends at any moment; a friend who
  accepts is brought in, from the main menu or out of a game of their own, with no address or setup. Every game
  shows who is in the party.
- **R2. A guest plays in the host's world as it is now.** Everything a save would keep is the host's, and what is
  under way (a fight, a conversation, a ride) is under way for the joiner too, with nothing played again. It
  arrives beside the party, moving nobody.
- **R3. A guest plays its own character, and keeps it.** Made with Skyrim's character creation or brought along,
  whole: looks, level, skills, spells, its own items. Coming back, it is as it was when it left.
- **R4. Saving and loading are the host's.** A guest's own save or load does nothing and says why. The host's save
  keeps the whole party; when the host loads, every guest goes along without joining again.
- **R5. A player leaving leaves nothing stuck.** However it leaves (a quit, a crash, a lost connection): its
  character is gone from every game, whatever it was doing with others ends, what it held is free, and the others
  carry on. The leaver's own game is as it was before the session.
- **R6. The host leaving ends the session,** and every guest is told why. A connection that drops and comes back
  within moments is not a leave.
- **R7. A join that cannot happen says why,** in words the joiner can act on (another version, other mods, a full
  party, a host that cannot be reached). A game that was refused affects nothing in the host's game.

Checked by: R1 `GameTests "[steam]"`, on the duo `guest-joins-by-invite`, `loaded-save-hosts-then-joins-friend`,
`party-panel`; R2 `GameTests "[join][save-sync]"`, `"[join-placement]"`, on the duo
`guest-brings-character-into-hosts-world`, `late-join-gets-quests`, `guest-arrival-leaves-host-in-place`; R3
`GameTests "[records]"`, `"[join][pick]"`, `"[join][creation]"`, on the duo `guest-makes-character-then-joins`,
`guest-picks-character-at-join`, `guest_keeps_own_state_on_reload`; R4 `GameTests "[load]"`, `"[save]"`, on the duo
`guest-cannot-save`, `guest-cannot-load`, `host-quickloads-party`, `host-menu-loads-party`; R5
`GameTests "[session-exit]"`, on the duo `guest-quits-to-main-menu`, `mounted-guest-leaves`,
`dialogue-guest-leaves-mid-line`; R6 `GameTests "[session]"`, no duo scenario; R7 `GameTests "[join]"`,
`"[session][network]"`, on the duo `join-panel-shows-refusal`, `join-refused-plugins-differ`. Nothing checks R5 for
a game that crashed or was closed.

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date) or **measured** (seen in the games).
From `docs/re/systems/save-game.md` unless another file is named.

- **E1. Every save is one function.** `BGSSaveLoadManager::Save_Impl` 35727 is called by the console, the Journal,
  the autosaves and the quicksave key, and none of them reads its result. *Read (IDA, 1.6.1170, 2026-10-23).*
- **E2. Skyrim refuses a save at some moments.** `CanSaveGame` 35734 is false while the player is dying or dead, in
  VATS, getting on or off a mount, in a synchronized animation or in an animated, transition or furniture camera;
  35727 also asks `UI::IsSavingAllowed` 82077, which wants every open menu to allow saving. *Read (IDA, 2026-12-04 and
  2026-11-24). Measured: no save with the Dialogue Menu open.*
- **E3. A load in a running game is a revert and then the save's changes,** on the main thread
  (`Thread::LoadGame_HookTarget` 35600): every form the save lists is put back to its plugin state, forms the game
  changed that the save does not list too (35566), then each takes the save's data. Quickload (52251 through 35769)
  and the main menu's Continue (52117) reach it without passing `Load_Impl` 35728, and Continue takes the newest
  save file of any character. *Read (IDA, 1.7.104, 2026-11-23 and 2026-11-27).*
- **E4. A save's character is in its file name, not in the file.** The name carries the id and a modded flag
  (parsed by 109348); a load sets the game's current character from the loaded file's name (442580), and a name
  without the engine's fields gives character 0. The Journal's Save and Load list the current character's saves
  (52924). *Read (IDA, 1.7.104, 2026-11-08 and 2026-11-27); the flag as half of the id also measured 2026-11-27.*
- **E5. A save writes its player in with the world.** The player's change form (`Actor::SaveGame` 37649, then
  `PlayerCharacter::SaveGame`: inventory with favourites, active effects, cooldowns, trainings, camera) and the
  save's global data (misc stats 36834, magic favourites 52012, player controls) lie beside the quest log and the
  world's forms in the one file. *Read (IDA, 1.7.104, 2026-11-23, `player-save-state.md`); the quest log beside it
  stated in `save-game.md` (2026-10-24), not said how.*
- **E6. Quitting to the main menu happens frames later.** `Game.QuitToMainMenu` 55490 queues a fade whose callback
  (55646) only sets `Main::resetGame`; the main loop's reset then opens the menu. *Read (IDA, 1.7.104, 2026-11-18).
  That the callback runs at the fade's end is inferred; measured: the menu came about 2 s after the leave.*
- **E7. SKSE's loader starts the game without Steam's launch arguments.** An invite accepted with the game closed
  gives Steam's `+connect_lobby`; the loader's `CreateProcess` passes a null command line, so the game never has it.
  *Measured (the two-accounts closed-game test, `character-start.md`; date not recorded).*

Not listed: how the Load menu builds its rows (52892, 35743), the save file's compression (109333, 109334) and what
closing the window does to the renderer (`game-window.md`). The first two constrain how a save is listed or carried,
not what a player sees; the third is a crash's cause, not a limit on a choice.

## Open questions

- **A session that ends without a clean leave** (a guest's crash, the host quitting without saving): how much of a
  character's last minutes may be lost? R3 says "as it was when it left"; an open bug loses a leave's last change.
- **A host's load of a save from before a guest joined:** today that guest keeps the character it plays, noted as
  open in `progress.md`. Is that the wanted outcome, or a new character?
- **The host leaving:** every source ends the session. Should a guest be able to carry on from the host's world as
  it was, or is ending it the decision?
- **How long, how smooth:** no source limits how long a join may take (measured: a save crossed Steam in under 4 s)
  or says whether the host's game may hitch while someone joins or a guest's while the host saves.
- **Keeping someone out:** no party limit of ours, no kick, no password; "not in 1.0". Is an invite the only gate
  wanted?
