# What crash breadcrumbs cost: VirtualQuery on every hook call

Found 2026-11-01 on the Windows duo, after the 2026-10-31 playtest lagged (fights halved the host's frame rate).

## What breadcrumbs do

`Code/plugin/Breadcrumbs.cpp` records every call of every hook of ours (`Hooks::SetHookObserver` wraps each hook in a
stub that calls `Breadcrumbs::RecordHook` with the hook's name and first argument), so a crash log shows what our
code did just before. A call on an object not among the hook's last 24 got a description of the object: its class
from MSVC RTTI and, for a form, its id (`Describe` → `Rtti::ClassName` and `Rtti::IsForm`).

Reading an arbitrary first argument must never fault (our crash handler takes any access violation for a crash), so
`Rtti::Locator` checks the address with `VirtualQuery` first. Each description made two (`ClassName`, then `IsForm`).

## Why that was slow

- Hooks run far more than expected, mostly on the engine's job threads: in the 3-actor QASmoke cell, 32-38 thousand
  calls a second per game; in a 15-wolf fight, 46-54 thousand. The busiest: `HookIsTrue` (condition evaluation),
  `HookCompareFilterInfo` (Havok's collision filter, on the physics jobs), `HookGetCurrentScene`, `HookIsInCombat`,
  `HookResolve`.
- Most calls are on a new object (conditions, collision pairs), so most paid two `VirtualQuery` calls.
- `VirtualQuery` is a system call (`NtQueryVirtualMemory`) that walks the process's address-space tree; Skyrim maps
  so much that each one took tens of microseconds.
- Every call also took one global spin lock.

Sampled stacks (`coop_test.py profile --stacks`) put 40% of each job thread in
`Breadcrumbs::RecordHook` → `Rtti::ClassName` → `VirtualQuery`.

## Measured (Windows duo, QASmoke, 2026-11-01)

| | idle CPU | idle fps | 15 wolves: host fps | 15 wolves: guest fps |
|---|---|---|---|---|
| before | 283-309% of a core | 54 | 28.7 | 45.2 |
| hook breadcrumbs off | 123-127% | 59 | 59.8 | 58.1 |
| fix | 123-126% | 59 | 59.8 | 58.6 |

(The games are vsync-capped near 60.)

## The fix

- A hook describes a new object at most every 50 ms (`cDescribeEveryMs`); the rest keep the object's address and
  are described when the crash handler dumps them, marked `(now)`.
- One `VirtualQuery` per description (`Rtti::ClassName(..., bool& aIsForm)`).
- Calls are still all counted per hook (`Breadcrumbs::Totals`, which `coop_test.py profile` reports as rates).

A hook that runs per object on the job threads should stay cheap; `coop_test.py profile` shows any that is not
(docs/design/testing.md, Profiling).

## Hook names on clang-cl, 2026-12-12

Steam SE 1.7.104, Whiterun, `053551-duo` at `be630c8ee`, six seconds of sampled stacks
(`20261212-053659`). Host and guest recorded 674,509 and 489,448 calls/s respectively, all named
`const`. RecordHook occurred on 18.94% and 9.48% of sampled stacks. The compiler expanded
`__FUNCSIG__` inside NameOf's lambda as the lambda's call operator. That defeated the exclusion
list and sent even engine locks through the global recording lock. The name is now obtained in
the function template itself, and exclusion is a constant on each hook type. A rename cannot
enable these stubs. [Repeat capture and affected measurements](../../design/testing.md#which-profiles-can-be-compared).

Guest UpdateAI still accounted for 98,674 calls/s in `20261212-054052`. Of 56 guest samples
involving UpdateAI, mode lookup or upkeep, 53 led through ProcessLists::UpdateLowActorsAI+0x255.
IDA 1.7.104, 41302 (RVA 77be80). Workers claim indices in a low-actor list, check the last
update, and stop at the end of the list or their performance counter deadline (77c144).
This is a time-budgeted engine loop. Call counts alone do not estimate time spent in our callback.

## Quest aliases at a new world, Gate to Sovngarde, 2026-12-31

Skyrim 1.6.1170, two games, `coc` from the main menu to QASmoke. The host's main thread stayed at 100% for about 24 s;
70% of its samples were in our DLL. The engine fills the start-up quests' aliases by offering every reference to
`25160` and testing its conditions (`29889`, `29924`), and we hook all three. Three costs were ours:

- `AliasCandidate` was recorded, so every reference took the recording lock. It is not recorded now.
- The dev build was `-O1`: `std::atomic` loads and array iterators were real calls. The Windows dev build is now `-O2`
  with `/Ob1`, which inlines only what is declared inline: plain `-O2` also dropped the copies of our own functions, and
  `scripts/dead_code.py` took many of them for dead.
- Without a session, each condition still asked through `Input()`, which took the lock inside
  `std::atomic<std::shared_ptr>`. `Attached()`, a plain flag, now answers first.

`AliasCandidate` also read each reference's type, and most are not in the cache. It only compares addresses now.

| Main thread, menu to room | busy stretch | ours |
|---|---|---|
| all but the build setting (`-O1`) | 20.0 s | 50-60% |
| `-O2 /Ob1` | 9.0 s | 38% |
| with the flag in front and no type read | 9.0 s | 21% |

The last step moved the cache misses to the engine's own read, so it saved no measurable time. What remains is the
engine's scan: 25160's checks, `ExtraDataList::GetExtraData` and its lock, and the conditions.
