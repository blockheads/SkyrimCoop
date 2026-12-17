# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project

**SkyrimCoop**

A peer-to-peer cooperative multiplayer mod for Skyrim Special Edition, forked from Tilted Online (Skyrim Together Reborn). Converts the original MMO-style client-server architecture to a host-based co-op model (up to a Steam lobby's 250 players: `Code/encoding/PartySize.h`; drop-in via Steam invite). The entire toolchain builds and debugs natively on Linux, cross-compiling the Windows client DLL with clang-cl (MSVC ABI) and xwin's Windows SDK.

**Core Value:** Two friends can drop into Skyrim together on Linux with zero server setup — host clicks "host," friend joins via Steam invite, and it just works.

**Authority.** The host orders shared actions for everyone, its player included. Each player's game runs its
character. The host runs NPCs and the world. Use the [glossary](docs/design/glossary.md).

## Handler rewrite

Follow the [Duo Scenario Authoring Guide](docs/design/duo-tests.md) for every scenario change.

Read the [architecture guide](docs/architecture.md) first. The [requirements](docs/requirements/README.md)
define behavior. The [design](docs/design/rewrite.md) explains ownership, implementation order and engine constraints.
Use `git show dc4d621a2:<path>` to consult the previous native mechanics and acceptance cases.

- Use named pure handlers in `Code/sync/<feature>/rules/` for **every gameplay decision**, including decisions
  about the next native step. Accept values and observations. Let the feature find records and apply the answer.
  Follow one player action through to its result. Keep choices that depend on the same facts together.
  For example, `AdvanceTransfer` decides how much to credit and whether to retry after each chest edit.
  If a native call can change the facts, read them again before the next decision. A failed save can only
  cancel the batch that submitted it. Drop wrappers that only repeat a rule's arguments and result.
  Test what each player receives, including what happens on the next frame or retry.
- Keep hooks limited to interception. Put handle resolution and native operations in `Code/adapters/` and
  Skyrim definitions in `Code/engine/`. Wire features in `Code/sync/game/`. Keep tests under `Code/tests/`.
- Gate each rewrite milestone on offline `GameTests`. Keep focused unit, host authority and Wire checks.
  Use [`scripts/check.sh`](docs/design/testing.md#handler-rewrite) for the unified offline gate.
  Compare linked cases and assertions with `dc4d621a2`. Preserve unported cases and report missing coverage.
  Keep one implementation and exercise its production path in the tests. List a feature's real hooks and
  adapters with its port before calling the feature integrated.
- Keep broad duo runs for final integration. Skip baselines and routine reruns between changes.
  The user approved a focused [placed pickup check](docs/design/testing.md#local-pickup-path).
  During the rewrite reproduce regressions in the fake first and record outstanding native checks.
  The ordinary bug-fix sequence below applies outside this rewrite.

## Project constraints

The project uses GNU GPLv3.

- **Runtime.** Steam 1.7.104 is the development target. The optional 1.6.1170 DLL uses `--skyrim_version=1.6.1170`
  under `build/skyrim-1.6.1170`. Keep differences in `Code/engine/RuntimeVersion.h`
  ([runtime notes](docs/re/systems/runtime-versions.md)). For a new patch offset or layout field, record
  the corresponding read for each runtime before claiming support for both. The current development scope
  defers 1.6.1170 reads, builds and validation until explicitly requested.

- **Build system.** Use clang-cl and lld-link for the Windows DLL. The MSVC ABI matters for Skyrim's
  vtables. Set up Linux with `scripts/toolchain/setup_msvc_toolchain.sh`. See [Build](#build) and
  [compiler ABI](docs/re/systems/compiler-abi.md).
- **Test harness.** Keep commands and observations in `Code/harness/TestHarness/` and DLL swaps in
  `Code/harness/HotReload/` and `Code/hotreload/Loader.cpp`. The Windows plugin wrapper enables
  `test_harness` and `profiler` on configure. Player packages turn both off. See
  [harness observers](docs/design/testing.md#harness-observers) for the production boundary.
- **Profiling.** Use `scripts/coop_test.py profile [--load wolves=N] [--stacks]` and
  [the profiling guide](docs/design/testing.md#profiling). Access Tracy through `sync/core/Profile.h`.
- **SKSE dependency**: Client DLL loads into Skyrim via SKSE — cannot modify SKSE itself
- **Wine/Proton**: Client always runs under Wine/Proton on Linux, debug tooling must work with this
- **License**: GPLv3 — all modifications must remain open source
- **Mod compatibility**: Host's mod list is authoritative; clients must match to connect
- **Platform**: Linux-first development, Windows compatibility maintained for end users

### The bug-fix flow (the most important rule here)

For ordinary fixes outside this rewrite, use the following sequence.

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

- **Test code never widens production interfaces.** No harness methods on the bridges, services or engine structs.
  The harness reads engine state through its own `harness/TestHarness/EngineCalls`, and production code calls
  the harness only through the gated entry points.
- **Engine access goes through typed structs** in `Code/engine/` with `static_assert`ed offsets, checked
  against CommonLibSSE-NG and IDA. No raw byte offsets in features, services, bridges, adapters or the harness.
- **Each engine function is typed once** with `ENGINE_SIGNATURE` in `Code/engine/Functions/`. Use
  `ENGINE_FUNCTION` for calls and a typed hook struct for detours
  ([`Hooks::Detour` and `Hooks::Install`](Code/hooks/Hooks/Detour.h)). The compiler checks the types.
  [`scripts/check_re.py`](docs/design/lint.md#engine-signatures) checks the selected runtime's table.
- **Before reversing anything, search GitHub/Nexus** for an SKSE mod that already does it, and add good ones to `scripts/re/fetch_references.sh`.
- **When adding or touching a hook,** check its signature against the community name and the disassembly (three inherited upstream hooks were silently wrong).
- **Outside the rewrite, every bug follows the bug-fix flow** (above), step 0 first (understand the engine code, documented): a scenario shows it, a GameTests flow fails on it, unit tests and the
  fix, the flow passes. The fake engine learns what Skyrim taught (`docs/design/testing.md`).
- **Scenarios drive the game as a player would** (input through the engine's dispatch) and wait for game state, never sleeps or retries. A failure names the step that went wrong.
- **Keep code comments short.** One or two lines saying what the code is for and the engine ID or name it relies on. The reasoning and evidence go in `docs/re/systems/`, not in the source.
- **Host, guest, every game.** Only the host constructs the shared writer. Every game runs local input and
  presentation. Receiving an outcome on the host must never repeat its effects. Keep ownership and copy
  presentation in their respective roles.

- **Use the glossary's words** (`docs/design/glossary.md`): host and guest for the games, owner, local and copy for actors, player for a person in the party. New code and docs never say client, peer or remote player for a guest or a copy.

## Build

Use Xmake 2.8.5+ and C++23. Linux needs `libstdc++-13-dev` (on 22.04, the `ubuntu-toolchain-r/test`
PPA). The wrappers keep separate configurations for the plugin, native tests and sanitized tests.
Build one target at a time with `-j8`. `-j16` has crashed clang-cl and the linker with the duo running.

```bash
# Before every push. See docs/design/testing.md for platform passes, logs and the docs-only shortcut.
scripts/check.sh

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

# Focused lint outside the gate (docs/design/lint.md)
scripts/lint.py --all                                     # both builds' compilation database, cached
scripts/lint.py FILE...                                   # clang-tidy and the AST rules on selected files

# clangd's compile database (both builds): build/compile_commands.json
scripts/compile_commands.sh
```

The [Windows plugin](Code/plugin/xmake.lua) links `SkyrimCoopObjects` (plugin, UI, hooks, adapters and
optional harness), `SkyrimCoopEngine` (Skyrim layouts and functions) and the same sync code used in tests.
[`SkyrimCoopRules`](Code/sync/xmake.lua) builds pure handlers without a PCH or game headers.
`SkyrimCoopSync` connects features to the session and Wire. `SkyrimSaveTransfer` handles save images.

The [test targets](Code/tests/xmake.lua) are `UnitTests`, `HostAuthorityTests`, `TPTests` (Wire) and
`GameTests`. The gate also builds `coop_peer`, `SaveTransferBench` and `UiWorkbench`.
`SkyrimCoopLoader` requires the harness. Build `SkyrimCoopVanillaHarness` separately for vanilla comparisons.
Reserve network stress work for the rare pre-push check of changes to messages or their order.
See [transport coverage](docs/design/testing.md#in-process-game-flows) before using `scripts/net_check.sh`.
Never run it routinely as an audit.

## Layout

[Architecture](docs/architecture.md) lists the dependencies. The main source folders are below.

```text
Code/
  plugin/                 SKSE entry, lifetime, UI and save callbacks
  engine/                 typed Skyrim structs, native functions and offsets
  hooks/                  intercepts and protected original calls
  adapters/               native observation, execution and lifetime
  sync/
    game/                 feature construction and connections
    core/                 session mechanics, identities, delivery and scheduling
    party/                shared player, ownership and payment rules
    copy/                 presentation of another game's actors
    <feature>/            records, message entry points, results and ports
      rules/              pure handlers
  encoding/               Values, Messages, Wire and opcodes
  network/                transport
  harness/                commands, observations and reload support
  tests/                  unit, host authority, whole games and fakes
```

Use `scripts/check_layout.py --strict` and `scripts/check_copy_flag.py`. Keep new tests out of production
folders. When porting a case, identify the native facts each decision needs and put the decision in the feature.

### How a message flows

```text
             host input       guest request
                    \          /
                  one host inbox
                         |
             validate sender and world
                         |
              feature calls pure rule
                         |
              store result, then notify
                         |
           each game applies local effects
```

### Adding a message

1. In its feature's `Code/encoding/Messages/<Feature>Messages.h`: a plain struct in the file's one `namespace Payloads`
   block (its data, its fields listed once in wire order in `Fields` (`Wire/Archive.h`), `operator==` defaulted; no
   logic, no .cpp), then one line a message after the block: `struct NotifyX final : MessageOf<Payloads::X, kNotifyX> {};`
   (a request and its notification can share the struct). A type its fields are made of goes in `Values/`. A value the fields cannot say (a variant, a difference) gets
   `WriteValue`/`ReadValue` in `Wire/<Name>Codec.cpp`; quantized floats use `Wire/Quantize.h`. A new feature's header goes in `Wire/RequestMessageFactory.h` /
   `Wire/NotifyMessageFactory.h`
2. Its name at the end of its list in `Code/encoding/Opcodes.h`: that makes its opcode and its factory entry
3. Deliver the authenticated request to the host entry point. Add a `HostAuthorityTests` case for the rule.
4. Handle accepted results on every game. Cover player-visible outcomes with `GameTests`.
5. Its recorded bytes: `COOP_GOLDEN_OUT=<file> build/linux/x86_64/debug/TPTests "[encoding.fields]"`, its new line into
   `Code/tests/encoding_golden.h` (every opcode round trips there); a test in `encoding.cpp` only for behaviour beyond that

## Reverse Engineering Reference

- Start at `docs/re/README.md`: generated `docs/re/ENGINE_REFERENCE.md` lists every engine address (Address Library ID) the client uses with its CommonLibSSE/SKSE/meh321 name and hook/call usage; `docs/re/systems/` and `docs/re/crashes/` hold hand-written findings
- Regenerate after adding/changing an ID (`ENGINE_SIGNATURE`, `POINTER_SKYRIMSE`): `python3 scripts/re/build_re_data.py` (references fetched by `scripts/re/fetch_references.sh` into git-ignored `reference/`)
- IDA databases (not committed): `build/re/SkyrimSE_1.7.104.i64` and the retained `SkyrimSE_1.6.1170.i64`, built by
  `scripts/re/make_ida_db.sh` with the matching `COOP_SKYRIM_VERSION`; annotations live in `build/re/<version>/`.
  Sync with `scripts/re/ida_apply.py` / `ida_export.py`; the importer verifies the executable SHA-256. Every checkout
  shares the main checkout's database; MCP writes reach the repo through the journal (`ida_replay.py` rebuilds from it).

## Animation synchronization

Preserve ordered graph inputs and recovery from a graph sync point. Keep related actors on one playback
clock. See [delivery](docs/design/rewrite.md#five-rules-built-once) and the
[kill move example](docs/design/rewrite.md#5-the-same-pattern-for-a-kill-move).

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
- Include what a file uses. `SkyrimCoopObjects` uses `Code/plugin/ClientPch.h` and `SkyrimCoopEngine`
  uses `Code/engine/EnginePch.h`. Keep PCHs to third-party, standard and rarely edited headers. Never add a
  service, component or engine struct there.
- Log with spdlog (`spdlog::info/warn/error/debug`), which formats with `std::format` (format strings checked at compile
  time); `std::format` for strings, never `fmt::`
