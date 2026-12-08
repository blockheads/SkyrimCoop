# Lint

The code is held to the strictest checks the compiler and tools offer. Every finding is an error, and `scripts/check.sh`
runs every check (the pre-push hook runs it too). A check that can't reach zero without a list of exceptions isn't
gated.

```
scripts/check.sh
  build the native tests      strict warnings, ASan + UBSan   (Linux)
  run them                    a sanitizer report fails the suite
  check RE notes              one signature per engine ID, agreeing with IDA's hand-set types
  build plugin                strict warnings (clang-cl)
  check dead code             a function nothing calls       scripts/dead_code.py
  lint                        clang-tidy + AST rules         scripts/lint.py, changed files, cached
```

## Compiler warnings

`coop.strict` (`xmake.lua`) is the list: conversions, shadowing, old casts, missing prototypes, missing `override`,
unused code and the rest. Every warning is an error. Each layer's target takes it (`sync`, `encoding`, `network`,
`plugin` and the engine through `SkyrimCoopObjects`, `hotreload`, `vanilla_harness`, `ui_models`).

`coop.strict.safe` adds `-Wunsafe-buffer-usage` and `-Wnon-virtual-dtor` for the layers that have no reason for raw
memory (`sync`, `encoding`, `network`). The marked unsafe spots are the only raw buffer code there, each inside
`#pragma clang unsafe_buffer_usage begin/end`:

- `encoding/Wire/Buffer.cpp`: the byte buffer itself;
- `network/EnetLink.cpp`: enet's packet data;
- `sync/animation/NodeMemory.cpp`: a graph node's raw bytes.

Decisions:

- **Missing field initializers are allowed** (`-Wno-missing-field-initializers`): designated initializers that name
  only some fields are the house style.
- **Libraries' headers are system headers** (`add_sysincludedirs`, `/external:I`): their warnings aren't ours.
- **No STL hardening** (`_LIBCPP_HARDENING_MODE`, `_ITERATOR_DEBUG_LEVEL`): checks on every access would cost the
  game's frame. The sanitized tests catch the same bugs.
- **No constant-array-index check** (`cppcoreguidelines-pro-bounds-constant-array-index`): it flags every array
  indexed by a variable and asks for `gsl::at`. The sanitized tests catch an index out of range.

## Sanitizers

On Linux the gate builds the native tests with ASan and UBSan (`COOP_SANITIZE=1 scripts/xmake-linux.sh`,
`build/sanitize`), with `-fno-sanitize-recover=all`: any report stops the suite and fails the gate. The fuzz target
(`FuzzMessages`) is still run by hand (`docs/design/testing.md`, Sanitizers and fuzzing).

## clang-tidy

`Code/.clang-tidy` lists the checks: `bugprone-*`, `clang-analyzer-*`, `performance-*`, const correctness, member
initialization, `nullptr`, `override`, `[[nodiscard]]`, internal linkage, and redundant code. A layer's own
`.clang-tidy` changes only what that layer can't meet: the engine-facing layers (`engine`, `harness`, `plugin`) say
why next to each check they leave out. A real exception is `// NOLINT(<check>): <why>` on its line; `lint.py` prints
how many there are. Tests are linted like the rest, without `bugprone-unchecked-optional-access`: a
test reads an optional after `REQUIRE`, which ends the case, and tidy can't see that.

Our headers are checked too (`HeaderFilterRegex`), through each file that includes them and under that file's layer's
checks: a check an engine header can't meet (a reversed vtable's slot names) is left out in every layer that includes
engine headers. Conversions meant to be implicit (`BSFixedString` and a literal, `GamePtr` and its pointer) are marked.

`lint.py` with no argument lints the files a change reaches: a changed `.cpp`, and every `.cpp` that includes a
changed header, through other headers too. A tool that crashes, is killed or can't compile a file is a finding, never a
clean file.

A file costs 2–35 s, mostly the static analyzer (`clang-analyzer-*`, about 70%); the regular checks take well under
a second. So `lint.py` runs as many files at once as the free memory holds (1.2 GB each, up to 8). It also skips a
file that was clean before, until the file, a header it includes (forced ones too), its compile command or the lint's
rules change (`build/lint/clean.json`).

## AST rules

`scripts/lint/ast_rules.txt` holds clang-query rules for what tidy has no check for:

- **`held_engine_pointer`:** a raw pointer to a reference-counted engine object (`NiRefObject`,
  `hkReferencedObject`, `TESObjectREFR`: references, actors, nodes) in a static, or in a field of a long-lived
  class (`*Service`, `*Bridge`, `*Engine`, `*Watch`, `*Tracker`, `*Cache`). The engine can free it between frames.
  Hold a handle, a form id, or an `NiPointer` that keeps it alive (`CODE_GUIDELINES.md`, Engine object lifetime).
  A thread-local one is not flagged: it names the actor of the engine call under way, and `hand_scoped` keeps it
  scoped. Not seen: a pointer inside a container, or in a nested struct of such a class.
- **`hand_scoped`:** a thread-local flag, number or pointer set around a call and put back by hand (`std::exchange`, two
  assignments in one block, or an assignment in a destructor). Use `ScopedSet` (`Code/common/ScopedSet.h`): it puts
  the old value back on every return path, and a nested call sees its own value.

`lint.py` also reads each file's text for two layout rules (`layout`; tests in `scripts/test_lint.py`):

- **`anonymous_reopened`:** an anonymous namespace closed and opened again at its level with only comments, blank
  and preprocessor lines between: one namespace, the comment inside it.
- **`trampoline_apart`** (`Code/engine`): a `Hooks::TrampolineOf<id>` at namespace scope is followed, past blank
  lines, namespace braces and other trampolines, by the definition that first calls it (its hook, a helper or member
  that calls it before the hook, a struct whose functions do), or by the declaration of a hook defined further down
  (a file that lists its hooks first). No comment between: the hook's comment sits above the trampoline, a pair
  struct (`Ask`) above both. Not seen: a comment that names another hook, a hook with no comment, file-local
  state far from the hook that uses it, and a `Hooks::Trampoline<>` two IDs share.

One rule was dropped. "Queued work captures `this`" can't tell a safe capture from a bad one: every queue a service
uses belongs to the `World` that owns the service and is destroyed with it.

## Dead code

`scripts/dead_code.py` reads the plugin's dev link, over the plugin's own objects and the static libraries it links
(`encoding`, `network`, `base`, `common`, `ui_models`):

1. `/Gy` gives every function its own section.
2. `/opt:ref` drops each section no caller reaches.
3. `/map` lists the sections the linker kept.

A function defined out of line in our objects that the map lacks is called by nothing, so the check fails until it's
deleted. Code only tests call is dead too: a test checks behaviour through production code, it doesn't keep an
accessor alive. The global `operator new` and `delete` we replace are left out: the runtime picks which forms it
calls. A link flag change needs a relink: delete `SkyrimCoop.dll`.

## Engine signatures

`scripts/check_re.py` checks that each engine function has one signature in `Code/engine/Functions/`
(`docs/re/systems/engine-functions.md`). It also compares each signature with the prototype set by hand in IDA, the
latest `type` row the RE journals hold for its ID. The two must agree on the parameter count and on which parameters,
and which return, travel in XMM registers (`float`, `double`).

Pointers and integers aren't compared: IDA's hand types often say `__int64` for a pointer. IDA's own guesses aren't
compared either. Most stored prototypes are Hex-Rays guesses; on 2026-12-07, 30 of 542 differed from ours in float
positions, and the samples read were IDA's errors. The check covers more as RE sets types (`set_type`).
