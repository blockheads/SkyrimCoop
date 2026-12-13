# Installing SkyrimCoop (playtest)

You need Skyrim Special Edition (or Anniversary Edition) on Steam, game version **1.7.104** or **1.6.1170**, on Windows
or on Linux through Proton. Every player runs the host's exact setup: the same game version, SkyrimCoop, SKSE, Address
Library and any other mods the host plays with, or the join is refused.

Each game version has its own SkyrimCoop zip and SKSE:

- **1.7.104:** `SkyrimCoop-<version>-skyrim-1.7.104.zip`, SKSE **2.3.1**, Address Library for 1.7.104
- **1.6.1170:** `SkyrimCoop-<version>-skyrim-1.6.1170.zip`, SKSE **2.2.6** (2.3.1's loader refuses 1.6.1170),
  Address Library for 1.6.1170. No release has this zip yet: build it from source with
  `COOP_SKYRIM_VERSION=1.6.1170 scripts/package.sh` (into `build/package`)

## Install (everyone)

1. Install SKSE for your game version: its loader and DLL go next to `SkyrimSE.exe`.
2. Install Address Library for your game version, and the SkyrimCoop zip from this repo's
   [releases](https://github.com/blockheads/SkyrimCoop/releases). The zip is an ordinary mod archive: install it with
   Mod Organizer 2 (or another mod manager), or unpack it into the game's `Data` folder.
3. Install the same other mods as the host, and enable the same plugins.
4. Start the game through SKSE (`skse64_loader.exe`, or your mod manager's SKSE entry), not Steam's Play button:
   without SKSE the mod doesn't load.

## The host

Load a dedicated co-op save or start a new game. Press Enter to open chat. Use either command below
to start a private Steam lobby. Until you do, the Steam overlay has no SkyrimCoop lobby to invite friends to.

- `/steam` opens the invite overlay so you can pick friends.
- `/invite <Steam name>` sends an invite directly. Use your friend's full Steam name.

Only the host saves and loads the shared world.

## A friend

Accept the Steam invite from the main menu or while playing your own game. Choose a character saved locally
or kept for you by the host, or create a new one. If you join from your own game, you can also bring the
character you're playing. Close any inventory window to make this choice available.
While the host prepares the save or the world is transferring, press Esc at the prompt to cancel.
This works from both the main menu and a loaded game.
Once Skyrim starts loading, wait for it to finish before using `/leave`.

## Playing

- Bugs and crashes: see `playtest.md` (in the mod's `SKSE/Plugins/SkyrimCoop` folder): `/bug`, `/export` in the chat.
- Coming from a version installed by hand before 2026-11-25: delete `Data/SKSE/Plugins/SkyrimTogetherClient.dll` from the game
  folder. The plugin is now `SkyrimCoop.dll`, and the game would load the old one beside it.
