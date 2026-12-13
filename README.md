# SkyrimCoop

SkyrimCoop is a mod forked off of [Tilted Online](https://github.com/tiltedphoques/TiltedEvolution) (Skyrim Together
Reborn), with the goal to make Skyrim (SE/AE) a coop game. This project differs from Skyrim Together as it is host
authoritative, and designed where the party mode is the only mode of gameplay. There's no main server running all of
Skyrim and handling the change of ownership, it's all done by the host (there's still some spaghetti ownership
transfers but whatever).

Anyways, the main design philosophy is just that, make Skyrim coop, design towards fun things that break immersion
which promote coop gameplay. And try and make as much functionality that is in Skyrim be networked. Eventually I would
love mod support. The goal here is to network and sync everything as Todd Howard (read as god) intended, this means
all that lovely Skyrim physics jank we are not fixing, we simply sync.

Oh and if it isn't incredibly clear this is 100% AI slop, obviously I tried my best, but all the code is AI generated
and is reviewed by someone who literally has no idea how Skyrim works (and I think Bethesda didn't either?).

This project is a WIP at the moment, and desperately needs more testers and people who actually know how Skyrim works /
what they are doing. 

## Features

- Joining/leaving, character selection and creation
- Kill moves, synced for everyone watching
- Movement, animations, attacks all should sync
- Dialogue, and a shared dialogue system (only one conversation at a time) where multiple players can talk to the
  same NPC, each player seeing the options their own character has
- Locks / crime and weather
- Physics!
- A `[Q]` next to an item means the party shares that exact quest item. When a player returns the Golden Claw,
  it leaves everyone's inventory. Ordinary keys and story rewards go into individual inventories.
- Shared bounties. Each character keeps their own gold. The party splits story charges, while each player
  pays for their own shopping and training and keeps the proceeds of their sales.
- Death! If you die you spectate until the party is out of combat for 10 seconds. If the whole party dies, the host
  loads a save
- Saving / loading saves, loading into worlds and quicksaves: only the host saves, and the host's loads take the whole
  party along
- Friendly fire (always on), shared wait and sleep, followers, mounts, vampirism per player, and cutscenes for the
  whole party

## Requirements

- Be able to run Skyrim.
- Skyrim SE or AE on Steam, version 1.7.104. The optional 1.6.1170 build is unverified on this branch.
- Windows, or Linux through Proton.
- The matching SKSE for your game version:
  - 1.7.104: SKSE 2.3.1
  - 1.6.1170: SKSE 2.2.6 (2.3.1's loader refuses 1.6.1170)
- Address Library for your version.
- Everyone runs the same mods as the host, or the join is refused.

## How do I play this

Download from the latest [GitHub release](https://github.com/blockheads/SkyrimCoop/releases) and install it like any
other mod. Releases so far are for 1.7.104 only; on 1.6.1170 build it from source for now (see
[For 1.6.1170](#for-161170)). 

Start the game through SKSE (`skse64_loader.exe`, or MO2's SKSE entry), not Steam's Play button: without SKSE the mod
doesn't load.

Load a dedicated co-op save or start a new game. Press Enter to open chat. Start hosting with `/steam` to open
the invite overlay or `/invite <Steam name>` to invite a friend by their full Steam name. Only the host saves
and loads the shared world.

To join, accept the Steam invite at the main menu or in your own game. Choose an available character or create one.
See the [playtest guide](docs/install.md) for details.

## In game commands

Press Enter to open chat. Use `/leave` to leave as a guest or end the session as the host.

| Command | What it does |
|---|---|
| `/tpa` or `/teleportall` | Brings the party to you. |
| `/leash on` or `/leash off` | Controls whether distant guests return to the host. |
| `/difficulty` | Shows the party difficulty. The host can change it with a name such as `/difficulty Expert`. |
| `/settime H M` | Sets the game clock. For example, `/settime 18 30` sets it to 6:30 p.m. |
| `/weather rain` | Sets the weather. Other choices are `clear`, `snow`, `storm`, `blizzard` and `fog`. |
| `/perf` | Shows frame times, memory use and network traffic. |
| `/bug <text>` | Requests a bug report from each player's game. |
| `/export` | Packs the session's reports into a zip file. |
| `/dev` | Lists developer commands and cheats. |

## Reporting bugs

When something breaks, type `/bug what happened` in the chat. At the end of the session type `/export` and send the
zip (each player sends their own). After a crash, start the game again and send the newest `SkyrimCoop-*.zip` from
`Documents/My Games/Skyrim Special Edition/SkyrimCoop/`. More in [docs/playtest.md](docs/playtest.md).

## Building from source

Development targets Steam 1.7.104. Run `scripts/check.sh` before a pull request.
The [offline gate](docs/design/testing.md#handler-rewrite) configures missing Xmake builds.
To follow a pickup from Skyrim to the host and back, start with the
[architecture guide](docs/architecture.md#follow-a-pickup). See [rewrite status](docs/progress.md)
for what has run in the game.

### Linux

- Install Xmake 2.8.5+, clang and lld 18, libstdc++ 13 and Python 3.10+.
- In a virtual environment, run `python3 -m pip install "mcp<2" lz4 Pillow ruff`.
- The full gate runs the [Windows suites under Proton](docs/design/testing.md#windows-test-gate).
  Set `SKYRIM_PROTON_DIR` to the Proton folder containing `files/bin/wine64` if needed.
- To build the plugin alone, run `scripts/xmake-msvc.sh f -m dev` once to download LLVM and the Windows SDK,
  then `scripts/xmake-msvc.sh build -j8 SkyrimCoopPlugin`.
- Use `scripts/xmake-linux.sh f` to configure a separate native debug build.

### Windows

- Git Bash, Xmake 2.8.5+, Visual Studio 2022 Build Tools ("Desktop development with C++"), Python 3.12, 7-Zip.
- Run scripts with `python` in Git Bash, as in `python scripts/coop_test.py ...`. The `python3` alias can open the Microsoft Store.
- `python -m pip install "mcp<2" lz4 Pillow psutil ruff`.
- Unpack LLVM into `build/toolchains/LLVM`. The wrapper uses the Windows SDK and CRT installed with Visual Studio.

```bash
mkdir -p build/toolchains && cd build/toolchains
curl -fL -o llvm.tar.xz https://github.com/llvm/llvm-project/releases/download/llvmorg-23.1.3/clang+llvm-23.1.3-x86_64-pc-windows-msvc.tar.xz
tar xJf llvm.tar.xz && mv clang+llvm-23.1.3-x86_64-pc-windows-msvc LLVM && rm llvm.tar.xz && cd ../..

scripts/xmake-msvc.sh f -m dev -y
scripts/xmake-msvc.sh build -j8 SkyrimCoopPlugin
scripts/check.sh
```

### For 1.6.1170

- Add `--skyrim_version=1.6.1170` when configuring. It builds a separate DLL under `build/skyrim-1.6.1170`.
- Its installable zip: `COOP_SKYRIM_VERSION=1.6.1170 scripts/package.sh`.

### A release zip

- `scripts/package.sh` builds the installable zip into `build/package`, without the test harness.

### Game folder

- If Skyrim isn't in Steam's default folder, set `SKYRIM_STEAM_LIBRARY` in `~/.config/skyrimcoop/paths.env`.

## Running two games for development (the duo)

- `scripts/coop_test.py duo --keep-running`, then `scripts/coop_test.py scenario <name>`, then
  `scripts/coop_test.py stop`.
- On Linux the games run off-screen. On Windows they show side by side, one duo per machine.
- Running the duo needs 1.7.104, plus SKSE and Address Library in `build/runtime-vendor/1.7.104/`.

## How this was built / how to make sure shit doesn't break

The general flow which has the most value is:

0. Understand the bug first: find the Skyrim engine code behind it (IDA or another RE tool), and write down what you
   learn in `docs/re/systems/`.
1. Play the actual game and record results, nothing beats real actual results from real play.
2. Create a duo test via the MCP (this starts two Skyrims, a host and a guest, in the QASmoke test cell, and you can
   run tests through the MCP).
3. Create a smoke test (simulates the above in-process without actually having to run Skyrim, much faster, and it keeps catching the bug from then on).
4. Unit tests / the actual code logic. Make sure to read the AI slop please.

More in [CONTRIBUTING.md](CONTRIBUTING.md). (This is AI slop btw not this Readme, but the contributing.md and other md's file are all claude slop. I'll audit them at some point surely)

## License

GPLv3, see [LICENSE](LICENSE) and [NOTICE](NOTICE). Forked from Tilted Online by Tilted Phoques.
