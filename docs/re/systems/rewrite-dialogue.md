# Shared dialogue on Steam 1.7.104

This maps the rewrite to the existing [dialogue findings](dialogue.md) and [copy upkeep](actor-ai-and-copies.md).
It describes the implementation. No new disassembly or live measurements were made for this port.

## One speaker, one script

- `24715` catches a press on an engaged speaker before Skyrim can ignore it. `37469` and `39643` suppress Talk
  and responses for another player. `37200` queues a start. A true result for a forced greeting acknowledges the
  queue. The host checks the actual manager speaker after the native start. During that start `52853` and `40496`
  are held so a witness stays free. `39465` and `38011` follow the current participant's handle.
- `35287` captures the topics tried by `35303`, including topics rejected for the host. The host asks `25544`
  for each available character and constructs options through `35254`. The menu can show one row with a different
  INFO for each eligible character. A new build invalidates the old vote even if the drawing stays identical.
  Only the host picks through `35269` and `35283`, or skips through `35290`.
- During judgement and `25616` dispatch, `Coop::Native::ActiveLine()` in `adapters/Dialogue/Conversations.h`
  exposes a thread-local context. Copy `line` for deferred work. It names the conversation, step, speaker life,
  player, character life, topic, INFO and quest. During judgement `judging` is true and INFO is still unknown.
  Dispatch stages 0 and 1 are start and end. An end matching the begun speaker handle and INFO keeps the original
  picker after retargeting. Native pointers expire with the callback and the character can already be gone.
  The script and condition owners supply PlayerRef substitution, party charges and routing a personal menu to its
  picker. This port already intercepts `25616`.

## Local presentation

- Each game follows the latest step independently. The forced request retires trade quotes in host inbox order.
  The `35272` sink observes menu events. The adapter copies interactive menu names, releases its lock, checks
  open state through `82074` and requests local closure through `13631`. A later trade opened by the answer
  suspends only its own screen. A stalled display warns locally and keeps checking while the step is live.
- `51509` and `51508` submit the displayed turn. `52857` waits for the shared rows. A refill arms the movie
  through `52858`. A hidden continuation also needs its skip key armed. Never populate a goodbye just to join it.
- A mirror suppresses its own fragment, voice and subtitle. Only current recipients get live `37542` and `52626`
  events. Force display applies to the conversation subtitle. Voice needs a matching copy, AI process and 3D.
  The process check also protects `37541` after deletion. Copy upkeep already runs `37752`, the sound callback
  and the high-process lip graph. No late voice replay or independent scene casting is added.

## Live checks still needed

Use the harness `dialogue` command for the manager, movie and shared step, and `dialogue_trace` for transitions.
Check `dialogue-npc-starts` with the host journal open, merchant interruption, an end fragment after the picker
leaves, an Invisible Continue skip, a guest-only choice, a deleted speaker and rapid rejoining during a goodbye.
Check first-frame and distant speech with an unbound or unloading copy. A game missing the speaker cannot open its
native menu until resolution succeeds. Verify custom menus produce open events and check for a delayed close
crossing a new show. Scene effects and script-controlled cutscenes require the script and animation paths.
