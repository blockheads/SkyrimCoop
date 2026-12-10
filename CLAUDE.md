# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project

**SkyrimCoop**

A peer-to-peer cooperative multiplayer mod for Skyrim Special Edition, forked from Tilted Online (Skyrim Together Reborn). Converts the original MMO-style client-server architecture to a host-based co-op model (up to a Steam lobby's 250 players: `Code/encoding/PartySize.h`; drop-in via Steam invite). The entire toolchain builds and debugs natively on Linux, cross-compiling the Windows client DLL with clang-cl (MSVC ABI) and xwin's Windows SDK.

**Core Value:** Two friends can drop into Skyrim together on Linux with zero server setup — host clicks "host," friend joins via Steam invite, and it just works.

**Direct authority:** the host's game is the only authority. It owns every NPC and the world; each guest owns only its own player. There is no server: the host's rules (the `Host*` files in `Code/sync/`, wired by `HostAuthority`) run inside the host's game and listen for the guests' games (`HostNetwork`). Where things stand: `docs/progress.md`; the words (host, guest, owner, copy, player): `docs/design/glossary.md`.

**License:** GNU GPLv3

### Constraints

- **Runtime**: Steam 1.7.104 (the default build) and 1.6.1170 (`--skyrim_version=1.6.1170`, a separate DLL under
  `build/skyrim-1.6.1170`). Every runtime difference is one constant in `Code/engine/RuntimeVersion.h`
  (`docs/re/systems/runtime-versions.md`); a new patch offset or struct field read in one runtime's IDA gets the other's too.

- **Build system**: Cross-compile the Windows DLL from Linux with clang-cl + lld-link (MSVC ABI; MinGW/GCC breaks engine vtables). Setup `scripts/toolchain/setup_msvc_toolchain.sh`, build `scripts/xmake-msvc.sh build -j8 SkyrimCoopPlugin`. Details: `docs/re/systems/compiler-abi.md`
- **Testing**: four tiers, `docs/design/testing.md` (unit and in-process games gate every change: `scripts/check.sh`, also the pre-push hook; the duo for what's affected). `scripts/coop_test.py duo` (two Skyrim instances), `scenario` (two-game sync scenarios), `reload` (swap a rebuild into the running games); games run off-screen, see the testing guide
- **Test harness**: the command socket, control files, status and harness engine calls live in `Code/harness/TestHarness/`, the DLL swap in `Code/harness/HotReload/` and `Code/hotreload/Loader.cpp`. Both build only with the xmake option `test_harness` (`COOP_TEST_HARNESS`), which `scripts/xmake-msvc.sh f` turns on; a player build (`--test_harness=n`, the default elsewhere) contains neither. Production code reaches the harness only through `TestHarness::Configure/Poll/Shutdown`, each behind `#if COOP_TEST_HARNESS`
- **Profiling**: `scripts/coop_test.py profile [--load wolves=N] [--stacks]` reports fps, CPU, memory, messages, hook call rates, our zones and call stacks per game (`docs/design/testing.md`, Profiling). Tracy builds in with the xmake option `profiler` (`COOP_PROFILER`, on in `scripts/xmake-msvc.sh f`, off in player packages); code uses it only through `sync/core/Profile.h`
- **SKSE dependency**: Client DLL loads into Skyrim via SKSE — cannot modify SKSE itself
- **Wine/Proton**: Client always runs under Wine/Proton on Linux, debug tooling must work with this
- **License**: GPLv3 — all modifications must remain open source
- **Mod compatibility**: Host's mod list is authoritative; clients must match to connect
- **Platform**: Linux-first development, Windows compatibility maintained for end users

### The bug-fix flow (the most important rule here)

Every bug, in this order:

0. **Step 0, the most important: understand it.** Shared understanding of the engine is the point; a fix proven only by
   switching it on and off, with the mechanism unexplained, is not done.
   - Search GitHub/Nexus for an SKSE mod or write-up that already does it; add good ones to `scripts/re/fetch_references.sh`.
   - Reverse the code path in IDA (`ida-multi-mcp`): the functions, what they read and write, the call order, the
     conditions. Read the code; don't infer the mechanism from traces.
   - Record every finding in the IDA database as you read (renames, types, struct fields, comments) through the MCP's
     `rename` / `set_comments` / `set_type` / `declare_type`: hooks journal each into `docs/re/journal/` (`docs/re/README.md`,
     The journal). Then write the short version in `docs/re/systems/<system>.md`. `scripts/re/id.py` maps IDs to addresses.
   - Only then reproduce: the scenario tests a stated hypothesis from the RE. A fix that works but can't be explained
     means more RE, not done. A bug whose engine path is not yet understood is not ready for a fix.
1. **A coop scenario** (`scripts/coop_test.py`, the duo) that recreates it, as a player would. By default, write it
   through the `skyrim-coop` MCP: play the bug, then `record_export` makes the scenario
   ([the play flow](docs/design/repro-mcp.md)). By hand is fine when the bug is already understood (say so: a
   `# hand-written: <why>` comment, `scripts/check_scenarios.py`). If the MCP lacks something or is awkward, extend it
   (a verb or tool, then `mcp_reload`), never script around it.
2. **A smoke test that fails on it:** a `GameTests` flow (whole games in-process on the fake engine). If the fake
   cannot show it, first teach the fake the engine fact Skyrim showed.
   **Then free the duo** (`scripts/coop_test.py stop` or the MCP's `duo_stop`; the lock frees itself, nobody edits
   `build/coop-test/DUO.md` or asks the user): steps 2-4 need no Skyrim. If the smoke test cannot show the bug yet,
   queue for the duo again only to learn the engine fact the fake lacks.
3. **Unit tests** for the logic (`UnitTests`, `HostAuthorityTests`), then the fix.
4. **The smoke test passes**, with `scripts/check.sh`.

Iterate in tiers 1-2, not in Skyrim: the duo is shared and slow (one pair of games, minutes a run). So the duo is queued
(automatically, by every command that uses it; `scripts/duo.py status` shows the queue) only to recreate a bug, write
a scenario or build a feature; step 1's scenarios are rerun together in combined runs (before a push or merge, or at a
cadence; another agent can do it). Every bug fixed this way leaves a fast test that
keeps catching it, so the fast suite grows into the one that matters.

### Engineering rules

- **Test code never widens production interfaces.** No harness methods on the bridges, services or engine structs; the harness reads engine state through its own `harness/TestHarness/EngineCalls`, and production code calls the harness only through the gated entry points.
- **Engine access goes through typed structs** in `Code/engine/` with `static_assert`ed offsets, checked against CommonLibSSE-NG and IDA. No raw byte offsets in services, bridges or the harness.
- **Each engine function is typed once,** `ENGINE_SIGNATURE` in `Code/engine/Functions/`. It is called through
  `ENGINE_FUNCTION` and hooked through a hook struct (`Hooks/Sides.h`, `Hooks::Install`), and the compiler checks both against
  that signature (`docs/re/systems/engine-functions.md`; `scripts/check_re.py` checks the table).
- **Before reversing anything, search GitHub/Nexus** for an SKSE mod that already does it, and add good ones to `scripts/re/fetch_references.sh`.
- **When adding or touching a hook,** check its signature against the community name and the disassembly (three inherited upstream hooks were silently wrong).
- **Every bug follows the bug-fix flow** (above), step 0 first (understand the engine code, documented): a scenario shows it, a GameTests flow fails on it, unit tests and the
  fix, the flow passes. The fake engine learns what Skyrim taught (`docs/design/testing.md`).
- **Scenarios drive the game as a player would** (input through the engine's dispatch) and wait for game state, never sleeps or retries. A failure names the step that went wrong.
- **Keep code comments short.** One or two lines saying what the code is for and the engine ID or name it relies on. The reasoning and evidence go in `docs/re/systems/`, not in the source.
- **Host, guest, every game.** In a feature's folder (`Code/sync/<feature>/`), code only the host runs is in `Host*` files (wired by `game/HostAuthority`) and code only a guest runs in `Guest*` files (made by `GuestService` on joining); their engine reads are `hooks/Bridges/HostEngine` and `GuestEngine`. No `IsHosting()` checks inside them. Actors split by owner and copy instead.
- **Use the glossary's words** (`docs/design/glossary.md`): host and guest for the games, owner, local and copy for actors, player for a person in the party. New code and docs never say client, peer or remote player for a guest or a copy.

## Build

XMake 2.8.5+, C++23 (the Linux build needs `libstdc++-13-dev`, from the `ubuntu-toolchain-r/test` PPA on 22.04). Two configurations, each with its own config directory, one target per build, `-j8`
(`-j16` has crashed clang-cl and the linker with the duo running).

```bash
# The SKSE plugin: clang-cl targeting Windows (first time: scripts/xmake-msvc.sh f -m dev). Also runs natively on
# Windows from Git Bash: LLVM unpacked in build/toolchains/LLVM, Visual Studio's SDK (docs/design/testing.md, On Windows)
scripts/xmake-msvc.sh build -j8 SkyrimCoopPlugin
scripts/xmake-msvc.sh build -j8 SkyrimCoopLoader          # hot reload's resident loader

# Native Linux: clang 18 (first time: scripts/xmake-linux.sh f)
scripts/xmake-linux.sh build -j8 HostAuthorityTests && build/linux/x86_64/debug/HostAuthorityTests
scripts/xmake-linux.sh build -j8 TPTests && build/linux/x86_64/debug/TPTests
scripts/xmake-linux.sh build -j8 UnitTests && build/linux/x86_64/debug/UnitTests
scripts/xmake-linux.sh build -j8 GameTests && build/linux/x86_64/debug/GameTests
scripts/xmake-linux.sh build -j8 coop_peer

# The gate before every push: the native tests (sanitized), the plugin's build, dead code and lint on the changed
# files (also the pre-push hook; docs/design/lint.md)
scripts/check.sh
scripts/lint.py --all                                     # every file (cached: only those changed since clean)
scripts/lint.py FILE...                                   # clang-tidy and the AST rules on some files

# Tier 2 over a bad line (delay, jitter, loss; minutes): before a push that touches messages or their order
scripts/net_check.sh

# clangd's compile database (both builds): build/compile_commands.json
scripts/compile_commands.sh
```

Targets:

- `SkyrimCoopPlugin` - the SKSE plugin (`SkyrimCoop.dll`), every game's code, the host's rules included
- `SkyrimCoopEngine` - the engine layer (`Code/engine`): Skyrim's structs and functions, built with nothing of ours
  on its include path (its own PCH, `EnginePch.h`)
- `SkyrimCoopSync` - the sync layer (`Code/sync`): every game's decisions with no Skyrim or Windows header,
  built for the plugin and for `GameTests`. A new `.cpp` goes in its feature's folder
  (`scripts/check_layout.py`, part of the gate, checks what it includes; the layers: `docs/architecture.md`)
- `SkyrimCoopLoader` - hot reload's loader (`Code/hotreload`), test builds only
- `SkyrimCoopVanillaHarness` - a stand-in plugin running the harness commands without ours (`coop_test.py repro --vanilla`)
- `HostAuthorityTests` - the host's rules (`HostAuthority`, the `Host*` files in `Code/sync/`) with in-process games and no Skyrim (Catch2)
- `TPTests` - message encoding, quantization, differentials (Catch2)
- `UnitTests` - every game's pure logic split out of hooks (`PartyRules`), no engine (Catch2). A unit test sits beside
  what it tests as `<name>_tests.cpp` (`Code/sync/combat/hit_rules_tests.cpp`); the plugin's build leaves those out
- `GameTests` - whole games in-process: the real `World`, services and host's rules on a fake engine (`IEngine`, Catch2)
- `coop_peer` - a game stand-in on the network for scenarios (a host refusing joins, a game asking to join)

## Layout

```
Code/
├── plugin/              # Starts everything: SKSE entry, crash handler, the in-game UI (Ui/), bug reports
├── hooks/               # What we do to Skyrim: our hooks, the bridges, event sinks, the *Calls (our functions on
│   │                    # engine objects); for now in the engine's folders (Combat/, Misc/, ...), a Name.cpp's hooks
│   │                    # in NameHooks.cpp
│   ├── Bridges/         # The ports' real side: SkyrimBridge, HostEngine (the host's reads), GuestEngine
│   ├── Copy/            # What a copy does in Skyrim and what Skyrim is refused: its hooks, and its rows (what it takes
│   │                    # from its owner: Follows<Kind>(who, when, &Read, &Apply), one line in its topic's file)
│   ├── Hooks/           # MinHook wrapper (Hooks::Initializer, Sides), patch helpers, D3D11/input hooks
│   ├── Papyrus/         # Our script natives and the guest's script rules
│   └── ActorHooks/, ReferenceHooks/  # Actor's and TESObjectREFR's hooks, one file per feature
├── engine/              # Skyrim as reversed: typed structs with static_asserted offsets, Functions/ (each engine
│                        # function typed once), thin wrappers; nothing of ours, in Skyrim's own groups (Forms/, AI/, ...)
├── sync/                # Every decision the mod makes, no Skyrim header: one folder per feature (docs/architecture.md)
│   ├── copy/            # What decides about a copy (no Skyrim header, fast tests); hooks/Copy does it
│   ├── core/            # What every feature uses: World, transport, session, ids, records (the rows' pipe), HostRouter
│   ├── game/            # The wiring: HostAuthority, HostService, GuestService
│   ├── <feature>/       # Its service, its Host* (host only) and Guest* (guest only) files, events, components, port
│   └── ports/           # The ports every feature shares (IActorBridge, IHostEngine, IGuestEngine)
├── harness/             # TestHarness/ (what scripts/coop_harness drives) and HotReload/; test builds only
├── encoding/            # Messages/ (each feature's messages: <Feature>Messages.h), Values/ (what their fields are
│                        # made of, the ports' words), Wire/ (buffer, archive, the message base and factories), Opcodes.h
├── network/             # The enet transport (Net::Server under HostNetwork, Net::Client under TransportService)
├── common/, base/       # Build version, NO_COPY_MOVE; rpmalloc as global new/delete, thread names
├── hotreload/           # Hot reload's loader
├── vanilla_harness/     # The harness without our plugin
└── tests/               # TPTests (encoding.cpp, encoding_fields.cpp), host_authority/ (HostAuthorityTests), client/ (UnitTests that span layers), games/ (GameTests),
                         # peer/ (coop_peer)
```

Includes name the folder under the layer: `<characters/CharacterService.h>`, `<core/World.h>`, `<Forms/TESForm.h>`
(engine), `<ItemCalls.h>` (hooks), `<TestHarness/Commands.h>`. A layer may only use the layers below it
(`plugin → hooks → engine`, hooks also `→ sync → encoding`), and `scripts/check_layout.py` (part of the gate) fails on
an engine file that includes or names anything of ours (hooks, sync, plugin, harness), a hooks file that includes the
plugin or the harness, a `sync` file that includes the engine or hooks, an include string two layers answer, and
encoding's shape: an encoding file that includes a layer above it, a `Values/` header no messages file names, a
messages file whose `Payloads` block is not followed only by its message lines.

Copies live in two folders with three rules (`docs/design/ownership.md`, "Two copy folders"): `sync/copy/` decides,
`hooks/Copy/` (what we do to Skyrim for a copy, hence hooks, not engine) does. (1) Features never mention copies: `scripts/check_copy_flag.py` counts every mention of a side
outside the copy places, a limit that only goes down. (2) The same file name in both folders for a topic:
`check_layout.py` fails on a `sync/copy/` topic with no `hooks/Copy/` file (an engine-only topic, perks, is fine).
(3) `hooks/Copy/` decides nothing: a complexity cap there (`Copy/.clang-tidy`, `scripts/lint.py`'s `COPY_DECIDES`
lists today's offenders, which may only leave).

### How a message flows

```
guest's game: a service sends a request (TransportService::Send)
  → enet → the host's HostNetwork → HostAuthority::Handle → its rule (a Host* file in its feature's folder)
  → notifications to the other games (HostPlayers::SendToOthers)
  → each game's service handles the notification
the host's own game: the same, over an in-process route instead of enet
```

### Adding a message

1. In its feature's `Code/encoding/Messages/<Feature>Messages.h`: a plain struct in the file's one `namespace Payloads`
   block (its data, its fields listed once in wire order in `Fields` (`Wire/Archive.h`), `operator==` defaulted; no
   logic, no .cpp), then one line a message after the block: `struct NotifyX final : MessageOf<Payloads::X, kNotifyX> {};`
   (a request and its notification can share the struct). A type its fields are made of goes in `Values/`. A value the fields cannot say (a variant, a difference) gets
   `WriteValue`/`ReadValue` in `Wire/<Name>Codec.cpp`; quantized floats use `Wire/Quantize.h`. A new feature's header goes in `Wire/RequestMessageFactory.h` /
   `Wire/NotifyMessageFactory.h`
2. Its name at the end of its list in `Code/encoding/Opcodes.h`: that makes its opcode and its factory entry
3. The host's rule: in its feature's `Host*` part (`Code/sync/<feature>/`), registered with `HostRouter::On` (or a `Relay`) in that part's
   constructor, with a `HostAuthorityTests` case. A new part is built in `HostAuthority`, which holds no rules itself
4. Each game's handler: a client service's `m_messageHandlers` entry or dispatcher sink
5. Its recorded bytes: `COOP_GOLDEN_OUT=<file> build/linux/x86_64/debug/TPTests "[encoding.fields]"`, its new line into
   `Code/tests/encoding_golden.h` (every opcode round trips there); a test in `encoding.cpp` only for behaviour beyond that

## Reverse Engineering Reference

- Start at `docs/re/README.md`: generated `docs/re/ENGINE_REFERENCE.md` lists every engine address (Address Library ID) the client uses with its CommonLibSSE/SKSE/meh321 name and hook/call usage; `docs/re/systems/` and `docs/re/crashes/` hold hand-written findings
- Regenerate after adding/changing an ID (`ENGINE_SIGNATURE`, `POINTER_SKYRIMSE`): `python3 scripts/re/build_re_data.py` (references fetched by `scripts/re/fetch_references.sh` into git-ignored `reference/`)
- IDA databases (not committed): `build/re/SkyrimSE_1.7.104.i64` and the retained `SkyrimSE_1.6.1170.i64`, built by
  `scripts/re/make_ida_db.sh` with the matching `COOP_SKYRIM_VERSION`; annotations live in `build/re/<version>/`.
  Sync with `scripts/re/ida_apply.py` / `ida_export.py`; the importer verifies the executable SHA-256. Every checkout
  shares the main checkout's database; MCP writes reach the repo through the journal (`ida_replay.py` rebuilds from it).

## Animation Synchronization

- A copy's graph follows its owner's graph input stream (`sync/animation/GraphStream`, `hooks/Havok/GraphStreamHooks`)
- Beside the stream, `AnimationSystem` starts a pair whose partner is this game's own actor (`StartPair` 32803) and applies non-graph bookkeeping (death, knock-down/stand-up, kill-move flags, actor-state flags)

## Conventions

C++ formatting: `clang-format` (`Code/.clang-format`; it re-sorts includes, so format edits by hand and only run it on new
files). See also `CODE_GUIDELINES.md`.

Naming:

- Variables camelCase: `someVariableName`; arguments prefixed `a` (`aFunctionArgument`), consts `c` (`cSomeInt`),
  pointers `p` (`pSomePointer`), combined (`acpSomeArgument`)
- Statics `s_`, globals `g_`, members `m_` (`m_pSomeMemberPointer`)
- Types and functions PascalCase: `struct TransportService`, `bool IsOnline()`
- Dispatcher handlers prefixed `Handle` or `On`; services suffixed `Service`, components `Component`, events `Event`,
  messages `Request` / `Response` / `Notify...`

Code:

- No exceptions: return `bool` or result values, `noexcept` where possible, `[[nodiscard]]` on results that matter
- Pass complex objects by const reference (`const AuthenticationResponse& acMessage`)
- `struct` for most types; `NO_COPY_MOVE` in services; `#pragma once` in every header
- Include what a file uses. `Code/hooks/ClientPch.h` is forced into every hooks and plugin file
  (`Code/engine/EnginePch.h` into every engine file) and holds only third-party, standard and rarely edited headers of
  ours (editing one rebuilds the whole plugin); never add a service,
  component or engine struct there
- Log with spdlog (`spdlog::info/warn/error/debug`), which formats with `std::format` (format strings checked at compile
  time); `std::format` for strings, never `fmt::`
