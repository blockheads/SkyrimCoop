# Contributing

Thanks for helping. This page is all you need to make a first change.

Start with the [pickup walkthrough](docs/architecture.md#follow-a-pickup).

## Set up

You need:

- Linux (xmake, clang 18 and libstdc++ 13) or Windows (Git Bash, xmake, Visual Studio 2022 Build Tools)
- Skyrim Special Edition on Steam, to run your change in the game
- A reverse engineering tool, to read Skyrim's code. We use IDA; Ghidra or another works too.

```bash
scripts/xmake-linux.sh f        # once: the fast tests
scripts/xmake-msvc.sh f -m dev  # once: the plugin (downloads LLVM and the Windows SDK)
scripts/check.sh                # builds everything and runs the fast tests
```

If that passes, you are ready. Running the plugin in the game is in [docs/design/testing.md](docs/design/testing.md).

On Windows the same commands work from Git Bash, after a one-time setup: see [the README](README.md#windows)
and [Running the duo on Windows](docs/design/testing.md#on-windows).

The fast tests need no game, so most day-to-day work is quick. The game and the RE tool are for finding out what
Skyrim really does.

## Make a change

1. Branch from `dev`.
2. Write a test that fails, then the change that makes it pass.
3. Run `scripts/check.sh`.
4. Open a pull request to `dev`. Say what changed and how you tested it.

## The rules

See the [layer table](docs/architecture.md#the-layers) for allowed dependencies. `scripts/check.sh` runs
`scripts/check_layout.py --strict`.

**Structure**

1. **Describe Skyrim in `Code/engine/`.** Keep typed layouts and native entry points independent of `sync`.
2. **Intercept calls in `Code/hooks/`.** The plugin connects callbacks. Adapters in `Code/adapters/` read
   native state and perform approved operations through feature ports.
3. **Make decisions in `Code/sync/<feature>/rules/`.** Named pure handlers take values and return answers.
   The feature owns the records and applies the answers. Keep Skyrim headers out of `sync`.
4. **Connect features in `Code/sync/game/`.** Only the host constructs shared writers. Every game handles
   local input and presentation.
5. **Keep tests under `Code/tests/`.** Put whole-game flows in `games/` and fake port implementations in `fake/`.

**Size**

6. **A file does one job.** When it grows long, it is doing two: split it.
7. **An interface serves one feature.** When it grows long, split it by who uses it.

**Engine code**

8. **Use typed structs, never raw offsets.** Each struct checks its offsets with `static_assert`.
9. **Every hook names its Address Library ID and the engine function it hooks.**
10. **Look before you reverse.** Search GitHub and Nexus for a mod that already does it.

**Tests**

11. **Every bug fix leaves a fast test** (tier 1 or 2) that fails without the fix.
12. **Test code never changes production interfaces.** The test harness reads the game its own way.
13. **Tests wait for state, never for time.** No sleeps, no retries.

**Style**

14. **Include what you use.** Every header compiles on its own.
15. **No exceptions.** Return `bool` or a result value.
16. **Comments are one or two lines:** what the code is for. The reasoning goes in `docs/`.
17. **Use the glossary's words:** host, guest, owner, copy, player. See [the glossary](docs/design/glossary.md).

Naming and formatting are in [CODE_GUIDELINES.md](CODE_GUIDELINES.md).

## Fixing a bug

1. **Understand it.** Find the engine code that causes it. Write what you learn in `docs/re/systems/`.
2. **Recreate it in the game,** as a player would, in a scenario with two Skyrims.
3. **Show it in a fast test** that fails (tier 2: whole games on the fake engine).
4. **Fix it,** with unit tests for the logic.
5. **The fast test passes,** and so does `scripts/check.sh`.

If the fake engine cannot show the bug, teach the fake what Skyrim does first.

The full flow, with the tools, is in [docs/design/testing.md](docs/design/testing.md) and
[docs/re/README.md](docs/re/README.md).

## Where to find things

- [docs/architecture.md](docs/architecture.md): how the code is organised
- [docs/progress.md](docs/progress.md): what works and what is next
- [docs/bugs.md](docs/bugs.md): open bugs
- [docs/design/testing.md](docs/design/testing.md): the test tiers and how to run them
- [docs/design/repro-mcp.md](docs/design/repro-mcp.md): playing a bug in the two games to recreate it
- [docs/design/glossary.md](docs/design/glossary.md): the words (host, guest, owner, copy, player)
- [docs/re/](docs/re/): what we know about Skyrim's engine

For older notes removed from `docs/design`, `docs/research` or `docs/reports` on 2026-11-26, use
`git show b7b43a3bd:docs/design/<name>.md` with the original path.

## License

GPLv3. Your contribution is under the same license.
