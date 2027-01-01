# What the test harness costs a frame: its replies' JSON

Found 2026-11-18 on the Linux duo: both games stalled ~400 ms about once a second for the first ~20 s of
`horse-passes-between-riders`, with nothing else running.

## Where the harness runs

`TestHarness::Poll` runs on the main thread from our `HookMainLoop`, the hook on `Main::Update` (ID 36564,
`ProcessEvents_Enter`, `SkyrimVM64.cpp`), before the engine's frame (sampled stack: 36544 → `HookMainLoop` →
`HookPoll`). Before this change the command server answered every request there in full: the command's engine
reads, its JSON, and `dump()`. So a slow command held the frame for as long as it took. (The draw, `Main::DrawFrame_36558`,
read in IDA on the way, is not on that path: its frames were other samples'.)

## What took the frame (measured)

- The stalls were the repro scene's world baseline (`ReproActions.scene` → `check_world`): it calls `world_state`
  with details (every reference in the loaded cells, its pose nodes, bodies, graph variables) on both games back to
  back for up to 3 s (`WORLD_WINDOW`). In Riverwood one call took 178 ms on average, 451 ms at most, on the game's
  main thread. The `Frame stalled` lines: five ~420 ms stalls 1.2 s apart on each game, the two games ~0.5 s out of step.
- Per-command counters (`harness <cmd> us`, `profile`'s Counters table) and the sampled stacks
  (`coop_test.py profile --stacks`) put most of it in building the nlohmann JSON and writing it out; the engine reads
  (`EngineCalls::GetLoadedReferences`) were the smaller part.
- Smaller, all the time: the status file (`BuildStatus().dump(2)` every 250 ms) 10.6 ms average, 80 ms at most, and
  each `status` request ~6 ms (the scene polls it ~6 times a second).

## Today

- `CommandServer` runs each command on the main thread, where the engine is safe to read, and answers it in the same
  frame. A reply held for the next frame can meet a `coc`'s load frame (3.6 s), and Python's 3 s timeout then closes the
  connection (two runs of three, measured with a console line's output).
- The status reply lists active effects for the player only; an actor's own snapshot and bug reports list an NPC's. In
  Whiterun on Gate to Sovngarde they were 444 KB of a 530 KB reply (3,319 effects on 38 actors). The fallback
  `status.json` is written at most 1% of the time. Together, 2026-12-31: our update's p95 about 50 ms to 0.7.
- A reply whose JSON cannot be written (nlohmann throws on a non-UTF-8 name) is a refusal (`DumpCommandReply`).
- From 2026-11-18 until the rewrite, `world_state` only copied the references on the main thread and a worker built
  their JSON: 21 ms on average, 29 ms at most. The rewrite dropped that, and its queue went on 2026-12-22. One call now
  holds the game for 0.28 s (2,671 references, 0.38 s at most). If a scenario needs a smooth game while it reads every
  reference, bring it back (`git show 250d7f1a8`).
