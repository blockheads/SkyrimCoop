# Lint

The [pre-push hook](../../scripts/hooks/pre-push) runs [`scripts/check.sh`](../../scripts/check.sh)
when installed. Use `build/check/<step>.log` to inspect failures. See the [offline gate](testing.md#handler-rewrite)
for `--no-dll`, platform differences and the Markdown and RE journal shortcut.

Alongside [layout checks](../architecture.md#the-layers), the gate checks for
[retired actor flags and hook dispatch](../../scripts/check_copy_flag.py) and
[misplaced dialogue state or menu access](../../scripts/check_dialogue_place.py).
The full gate also checks the Windows dev link and lints the native tests' files and the plugin's.

## Compiler warnings

[Xmake](../../xmake.lua) treats warnings as errors. `coop.strict` adds conversion, shadowing,
old-cast, prototype, override and unused-code checks. The engine, plugin objects, DLL, loader,
vanilla harness, UI models, sync, encoding and network targets opt in.

`coop.strict.safe` adds `-Wunsafe-buffer-usage` and `-Wnon-virtual-dtor` on the rules, save transfer,
sync, encoding and network targets. The explicit `#pragma clang unsafe_buffer_usage` regions are in
`encoding/Wire/Buffer.cpp` (byte storage), `encoding/Values/NodeMemory.cpp` (graph bytes) and
`network/EnetLink.cpp` (packet data).

Decisions:

- **Missing field initializers are allowed** (`-Wno-missing-field-initializers`): designated initializers that name
  only some fields are the house style.
- **Libraries' headers are system headers** (`add_sysincludedirs`, `/external:I`): their warnings aren't ours.
- **No STL hardening** (`_LIBCPP_HARDENING_MODE`, `_ITERATOR_DEBUG_LEVEL`) in the game. Avoid per-access overhead.
- **No constant-array-index check** (`cppcoreguidelines-pro-bounds-constant-array-index`). It flags
  variable indices even when the caller has checked the bounds. Sanitizers can find out-of-bounds
  accesses on exercised paths.

## Sanitizers

On Linux `COOP_SANITIZE=1` selects `build/sanitize`. ASan and UBSan reports fail the suite
(`-fno-sanitize-recover=all`). [Fuzzing](testing.md#sanitizers-and-fuzzing) is manual.

## clang-tidy

[`scripts/lint.py`](../../scripts/lint.py) asks Xmake for the current compile commands and checks **every
file of the targets below**, skipping those whose clean result still holds.

| Gate step | Selector | Targets |
|---|---|---|
| Handler lint | `--native` | `Network`, `SkyrimCoopRules`, `SkyrimCoopSync`, `SkyrimSaveTransfer`, `SkyrimEncoding` and the four test suites |
| Plugin lint | `--plugin` | `SkyrimCoopObjects` (including adapters, hooks and the configured harness), `SkyrimCoopPlugin` and `SkyrimCoopLoader` |

The handler lint uses the sanitized Linux configuration or the Windows test configuration in Git Bash. It checks a file
with what the file includes itself: the headers that build forces in only save it time.
The plugin lint runs after a successful plugin build and reads its precompiled header, which the same
compiler made. Neither selects `SkyrimCoopEngine` source files directly. Included headers are checked under
the including file's settings. Without a selector the script does both. `FILE...` selects named files of any
target, e.g. an engine source.

[`Code/.clang-tidy`](../../Code/.clang-tidy) and the layer overrides define the checks. The cognitive
complexity limit of 5 applies to `hooks/Intercepts/`. Tests and the UI workbench omit three checks: unchecked
optional access, because tidy cannot see that `REQUIRE` ends the case, `optin.core.EnumCastOutOfRange`, because
tests make invalid enum values on purpose, and the analyzer's `cplusplus.Move`, because `CHECK` names its expression
twice (`bugprone-use-after-move` still runs). Document a real exception on its line with `// NOLINT(<check>): <why>`. A tool crash or parse failure is a finding.

### What is linted again

A clean result is a file named by its key in `build/lint/clean` of the main checkout, written as each file
finishes and shared by every checkout: what one worktree found clean is clean in the next. The key covers
the source, the headers of ours it includes or its command forces in, the compiler arguments, the rules and the tool
version. For a source shared by several targets it follows each target's include paths separately. It ignores
the order in which Xmake lists targets and preserves the order of arguments within each command.
A result nothing asked for in 30 days is deleted.

**A test is linted when it changes itself**, not when a header it includes does. Most changes to a sync header
reach over a hundred tests, which were most of the lint's time. A header of the tests (`Code/tests/fake`) is linted
with the first test that includes it. A change that breaks a test still fails its build.

### The static analyzer

`clang-analyzer-*` follows the paths through each function and gives a function up after a number of steps. It
was more than half of the lint's time, nearly all of it in functions it gives up on anyway. So:

- **40000 steps a function**, not the default 225000. Measured on 2026-12-31 over 60 files: a fifth of the
  analyzer's time, and 74 of 431 functions given up instead of 58. We then inverted a null check in every
  function of 100 files that has one (343 seeded bugs): the default found 99 of them, this limit the same
  99 and one more.
- **A test's functions are analyzed alone** (`ipa=none`): following each one through its fixture took up to a
  minute a file. The sanitizers run every test, and production code is followed in full in its own file.

The lint starts as many files as the cores and the free memory hold ([`scripts/room.py`](../../scripts/room.py)),
at 0.7 GB each, behind the gate's builds and tests.

## AST rules

`CustomChecks` in [`Code/.clang-tidy`](../../Code/.clang-tidy) holds our own rules for what tidy has no check
for. They run with the other checks, in the same parse:

- **`custom-host-implementation`** checks method definitions in the top level of each sync feature. A class
  declared in a feature header with a name like `HostFollowers` belongs in `Host*.cpp`. Other classes
  such as `Followers` use separate files. Shared rules, file-local helpers, core and game wiring are
  outside this check.
- **`custom-held-engine-pointer`:** a raw pointer to a reference-counted engine object (`NiRefObject`,
  `hkReferencedObject`, `TESObjectREFR`: references, actors, nodes) in a static, or in a field of a long-lived
  class (`*Service`, `*Bridge`, `*Engine`, `*Watch`, `*Tracker`, `*Cache`). The engine can free it between frames.
  Hold a handle, a form id, or an `NiPointer` that keeps it alive (`CODE_GUIDELINES.md`, Engine object lifetime).
  A thread-local one is not flagged: it names the actor of the engine call under way, and `custom-hand-scoped` keeps
  it scoped. Not seen: a pointer inside a container, or in a nested struct of such a class.
- **`custom-hand-scoped`:** a thread-local flag, number or pointer set around a call and put back by hand (`std::exchange`, two
  assignments in one block, or an assignment in a destructor). Use `ScopedSet` (`Code/common/ScopedSet.h`): it puts
  the old value back on every return path, and a nested call sees its own value.

The text checks in `lint.py` also flag adjacent anonymous namespaces (`anonymous_reopened`) and
loose trampoline variables or old `HOOK_ID` calls outside the typed hook implementation
(`loose_trampoline`). Use [`Hooks::Detour`](../../Code/hooks/Hooks/Detour.h) and `Hooks::Install`.

`scripts/lint.py --fix [FILE...]` only merges unambiguous namespace reopenings. Without files it
considers all project `.cpp` files. The gate never runs it. The old queued-`this` rule was dropped
because it could not tell whether the owner outlived the queue. Check that lifetime in review.

## Dead code

[`scripts/dead_code.py`](../../scripts/dead_code.py) compares the **configured Windows x64 dev
objects** with `build/windows/x64/dev/SkyrimCoop.map`. It requests fresh compile commands and follows
each command's object output under `build/.objs`. Old objects from a moved source or another target
do not define the set. The check includes every member of the plugin libraries, even an archive member
the linker never selected.

The check also walks the plugin's source folders. Every `.cpp` in those folders must have
a current dev object, including the harness when enabled. Sources under
`Code/sync/<feature>/rules/` must compile in `SkyrimCoopRules`. A stale object or the same
file compiled into a test binary cannot satisfy either check.

- `TARGETS` covers the plugin, its objects, engine, sync, rules, save transfer, encoding, network,
  base, common and UI models. The harness participates through `SkyrimCoopObjects` when enabled.
  The loader, vanilla harness, tests and external sources are outside this link.
- `/Gy` gives functions separate sections. The dev link uses `/opt:ref`, `/opt:noicf` and `/map`
  to discard unreachable sections and keep distinct names for equal functions.
- `llvm-readobj` supplies external functions in `NoDuplicates` COMDAT sections. The checker compares
  their decorated names with the map, then uses `llvm-undname` for diagnostics. Inline and template
  copies in `Any` sections and replacement global allocation operators are outside this check.

Missing targets, an empty map or function set, and stale timestamps fail the check. Each source must
be no newer than its object and each object no newer than the map. Rebuild and relink the dev DLL
before investigating reachability. See `build/check/check-dead-code.log`. Trace lost registrations
and callbacks before deleting a function. Tests alone cannot keep a symbol in the plugin link,
and presence in a harness-enabled map cannot prove use in a player build.

## Engine signatures

[`scripts/check_re.py`](../../scripts/check_re.py) checks the selected runtime's
[engine function table](../re/systems/engine-functions.md) for duplicate, misplaced or unused
`ENGINE_SIGNATURE` declarations. Typed calls and hooks, including `InstallCall` sites, count as uses.
The default Steam 1.7.104 scan selects `SleepWaitOk` ID `524025`. The retained `52488` signature is
specific to the deferred 1.6.1170 configuration and outside this scan
([runtime differences](../re/systems/runtime-versions.md#engine-differences-used-by-this-port)).

With an `origin/dev` merge base the script also checks added notes and journal rows for that runtime
and rejects IDA auto names in added notes and systems prose. ID-to-RVA agreement needs the runtime's
Address Library. The script reports when that comparison was unavailable.

Against the latest hand-set function type in the selected journal, the signature check compares
parameter count and the argument and return positions using XMM registers (`float`, `double`).
Pointers and integers aren't compared: IDA's hand types often say `__int64` for a pointer. IDA's own guesses aren't
compared either. Most stored prototypes are Hex-Rays guesses; on 2026-12-07, 30 of 542 differed from ours in float
positions, and the samples read were IDA's errors. The check covers more as RE sets types (`set_type`).
