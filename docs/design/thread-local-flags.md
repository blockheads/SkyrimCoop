# The thread_local flags: an audit

Read-only audit of every `thread_local` in `Code/hooks`, `Code/sync` and `Code/plugin` on `feature/ownership`
(9df5ebd95, 2026-12-08): 60 lines, 56 variables. No production code changed. A `thread_local` flag is a hidden
argument or a hidden global: one hook sets it so another, deeper in the same engine call, behaves differently.

## Plain findings

1. **The typed scope and its lint already exist.** `ScopedSet<T>` (`Code/common/ScopedSet.h`, 22 lines) and the
   `hand_scoped` AST rule landed in 3815ca3b3 (2026-12-07). 41 of the 56 variables are set through it. So
   `refactor-plan.md`'s "a typed scope and lint for about 33 `thread_local` flags" is mostly done: 33 is the count of
   `thread_local bool` lines, and every one that is set at all is set by `ScopedSet`, but `t_giving` (its own RAII
   type) and one of `g_forceAnimation`'s four setters.
2. **Nothing is left set by an early return.** No flag is cleared by hand on a path a `return` can skip. Seven are
   still set by hand (list below); each was read to its end and none can leak today.
3. **One flag can stay set, with no effect found.** `t_consoleScript` (`ConsoleHook.cpp`) is set in the hook on
   `ScriptCompiler::Compile` (21954) and cleared in the hook on `Script::Invoke` (21886). Read in IDA:
   `Script::CompileAndRun_Impl` (441582) calls Invoke only when Compile answered true **and** the compiled length
   (`Script+0x28`) is not 0. A console line that compiles to nothing leaves the pointer set. No wrong behaviour
   follows today: every Invoke of that address I found is preceded by a new console compile, which sets it again.
   It is a stale raw pointer compared by address, nothing more.
4. **Three are dead.** `s_cancelAnimationWaitEvent` and `s_cancelAnimationEvent` (`ReferenceHooks/World.cpp`) are
   never written: their checks are always true. `extern thread_local const char* g_animErrorCode`
   (`Bridges/AnimationBody.cpp:64`) has no definition and no use. Also `extern ... g_forceAnimation` in
   `ActorHooks.cpp:154` is unused there.
5. **Wrong thread: none found.** A `thread_local` cannot be read on another thread; the real question is whether
   the reader runs later, or on another thread, than the setter assumed. Where the engine does hop, the code already
   turns the flag into data that travels (four places, below). Five flags rely on an engine order I did not read
   (listed under "Not read").
6. **Nesting works** wherever it happens: `ScopedSet` puts the old value back, the counters count. Two cases
   inherit the outer value on purpose (`t_criminal`, `s_playerAction`).
7. **One more typed scope would add code and remove no risk.** Shown below on two flags: +7 lines each, same
   behaviour. Recommendation: leave the hidden arguments as they are.
8. **Worth doing, all small:** delete the dead ones (about -8 lines), declare `g_forceAnimation` once in a header
   (-4), finish three hand-set leftovers with `ScopedSet` (-8), two cheap lint rules. Details under "Order of work".

### How many of each kind

| Kind | Count | Which |
|---|---|---|
| 1 re-entrancy guard | 1 | `t_reporting`; plus one use of `ScopedReferencesOverride` (see its row) |
| 2 hidden argument | 44 | the rest; two also carry a result back (`t_pCall`, `s_walks`) |
| 3 hidden result | 3 | `t_judgements`, `t_consoleScript`, `s_freedWornList` |
| 4 cache or scratch | 3 | `t_slot`, `t_logged`, `Sides`' `s_caller` |
| 5 something else | 2 | `t_running`, `t_inUpdate`: "is this thread inside our frame" |
| dead | 3 | `s_cancelAnimationWaitEvent`, `s_cancelAnimationEvent`, `g_animErrorCode` (a declaration only) |

The 44 hidden arguments say one of three things:

- **"This engine call is ours, not the game's"** (do not report it, do not refuse it): `g_forceAnimation`,
  `s_replayedAction`, `t_addReported`, `s_raising`, `t_silent`, `s_skipFragments`, `s_inStream`, `s_holding`,
  `t_pickUpGranted`, `t_fromRequest`, `t_judgedHere`, `t_suppressRouting`, `t_explosionPlaces`, `t_unwinding`,
  every `ScopedOverride`.
- **"This is for player X"** (the engine names its own player; a guest's character stands in): `t_criminal`,
  `t_payer`, `t_warned`, both `t_pJudged`, `t_mode`, `t_nativeGuest` and its four companions, `t_pCall`,
  `t_losPoll`.
- **"The outer call is of this kind"** (a fact the inner function's arguments do not carry): `s_playerAction`,
  `t_source`, `t_worldImpact`, `s_swinger`, `s_copyTracking`, `s_fastTravel`, `s_restoring`, `s_owner`, `s_picks`,
  `s_applyHealPerkBonus`, `s_applyStaminaPerkBonus`, `t_inConsoleInvoke`, `t_consoleText`, `t_stretch`, `t_giving`,
  `s_walks`.

### Set by hand today (listed first, as asked)

None can be left set by an early return. "Lint" says whether `hand_scoped` sees it.

| Flag | How | Early return between? | Lint sees it |
|---|---|---|---|
| `t_consoleScript` | set in 21954's hook, cleared in 21886's | n/a: two hooks; finding 3 | no (two functions) |
| `t_nativeDepth` | `++` at `GuestScripts.cpp:309`, `--` at `:329` | no: only loop jumps | no (`++`) |
| `s_picks` | `GraphStreamHooks.cpp:403` and `:405` around one call | no | no (a `std::span`) |
| `g_forceAnimation` at 37321 | `DeathActions::WithLocalReset`: exchange, call, put back | no | no (a `bool&`) |
| `t_giving` | `StoryGifts::Run`: saved in its constructor, put back in its destructor | RAII | no (a `bool&`) |
| `t_inUpdate` | `++InUpdate()` / `--InUpdate()` around `Frame` (`World.cpp:227`) | no | no (an `int&`) |
| `s_owner` | `ScopedSet`, and `= nullptr` in its reader to use it once | RAII | no (one assignment) |

`s_walks` (`Begin`/`End` around `Real`), `s_freedWornList` (a local RAII `Depth`) and `ScopedOverride` (a counter in
a constructor and destructor) are small state types of their own, correct as written. `t_slot`, `t_logged` and
`s_caller` are written once and never cleared: caches.

### Where the engine hops threads, and the code already follows

A flag only reaches hooks under the same C++ call. These four places were written for a hop, and are the model for
any new one: **turn the flag into data on the thing that travels.**

- `t_criminal` → `s_pending` (`CrimeBridge.cpp`): 39557 records the criminal by the witness's process; 39631, on
  the AI threads, looks it up and opens its own scope.
- `t_judgedHere` → `HitData::kJudgedHere`: `ProcessHit` (38586) queued off the main thread copies the hit whole,
  the mark with it, and comes through the hook again.
- `t_nativeGuest` → `ScriptTags`: a call queued under a native is tagged (104943), the tag moves to its stack
  (104848) and to its delay functor (53954, 53955); the native that later runs on a VM thread reads it back.
- `t_nativeScript` → `StoryGifts`' functor marks → `t_giving` when the functor runs (56095).

### Not read: engine order these depend on

Inferred from our comments and docs, not from the disassembly, unless marked.

- `ScopedSpellCastOverride` (`MagicService.cpp:185`) is raised around `CastSpell`; `AddTarget` (34526) reads it.
  An effect that lands in that call sees it. A projectile's effect lands frames later, outside the scope, and is
  judged by `EffectRules`' ordinary path. I did not read which deliveries land inside the call.
- `t_payer`: `PayFine` (40659) asks `GuestScripts::NativeGuest()`. Right only if 40659 runs inside the script's
  native on that thread. IDA shows no direct caller (two data references); not followed.
- `g_forceAnimation`: `KillImpl` (37896), `SetWeaponDrawn`, `Resurrect` (37321) reach `PerformAction` (38949) in
  the same call. Not read; the death and draw scenarios pass on it.
- `t_worldImpact`: the enchantment's `AddTarget` runs inside `Projectile::HandleHits` (44204 → 44205). Our comment.
- `t_silent`: `ForceActorValue` reaches the sink 38505 through 38470 in the same call. Our comment.

Read, in docs, comments or IDA: `s_fastTravel` (40445 around 36291, `calendar.md`), `s_skipFragments` (25260
sends on this thread: the code's comment only), `t_consoleScript` (IDA, this audit), `s_copyTracking` (38009 calls
37758 with the tracker first, `stealth.md`).

## Could simply go

| What | Why | Lines |
|---|---|---|
| `s_cancelAnimationWaitEvent`, `s_cancelAnimationEvent` | never written; both checks always pass | -2 |
| `extern ... g_animErrorCode` (`AnimationBody.cpp:64`) | no definition, no use | -1 |
| `extern ... g_forceAnimation` (`ActorHooks.cpp:154`) | unused in that file | -1 |
| `// TODO: make scoped override` (`AnimationHooks.cpp:41`) | done: every setter is scoped | -1 |
| `g_forceAnimation`'s three other `extern`s | one declaration in a hooks header | -3, +1 |
| `DeathActions::WithLocalReset` | a `ScopedSet` and the call; the fake engine uses it too (2 lines there) | about -6 |
| `t_nativeDepth`'s `++`/`--` | `ScopedSet(t_nativeDepth, t_nativeDepth + 1)` | -1 |
| `s_picks`' two assignments | `ScopedSet<std::span<const GraphPick>>` | -1 |

Checked against "no reader found is not no reader": the two cancel flags have readers and no writer anywhere in
`Code/` (`git grep -w`); `g_animErrorCode` has neither, and the plugin links without a definition.

**Not available as a real argument, or not smaller:**

- `t_pickUpGranted` is the one flag passed to our own function: `ItemCalls::PickUpGranted` calls
  `PickUpObject::Hook` directly. A real `bool aGranted` needs the body split from the hook (about +2 lines). No
  risk shown either way. Leave.
- `s_applyHealPerkBonus` / `s_applyStaminaPerkBonus` are real arguments of `MagicCalls::AddTarget`, turned into
  flags because 34053 and 21622, under 34526, have no parameter for them. Stay.
- **The side split does not replace any.** `s_copyTracking` is set in `OnCopy<38009>` and read in a `Detour<37758>`
  whose first actor is that copy, so `OnCopy<37758>` looks possible. It is not: 37758 has other callers for a copy
  (`StealthEye.cpp:72`, crime's detection), and the flag means "from ProcessTracking", not "a copy".
  `s_holding` likewise means "inside our Hold", read by `OnCopy` hooks that already know the actor is a copy.
  `PlayerHands::CopySwings()` carries the swinger to 19526, whose arguments have no actor.

## One typed scope for the hidden arguments?

No. It exists in two layers already, and the rule the code follows is sound:

- Setter and reader in one `.cpp`: the flag is in the anonymous namespace, set by a bare
  `const ScopedSet cScope(flag, true);`. The variable's name is the reason. One line.
- Setter in another file: a named scope type in the header, holding a `ScopedSet`: `GuestScripts::ScopedCause`,
  `JudgedFor::Scope`, `WorldHits::JudgedHere`, `DragonSouls::ScopedSilence`, `LockOrder::FrameStretch`,
  `PartyNatives::Scope`, `StoryGifts::Run`, `StartLock`, and `ScopedOverride<Tag>` (11 kinds, one line each).

### Shown on `t_explosionPlaces` (`ModManagerHooks.cpp`)

Today, 2 lines are the flag's (plus its reader, unchanged either way):

```cpp
thread_local bool t_explosionPlaces = false;                       // :19

struct ExplosionInitialize : Hooks::Detour<43830>
{
    static void Hook(void* apExplosion)
    {
        const ScopedSet cScope(t_explosionPlaces, true);           // :26
        Real(apExplosion);
    }
};
```

As a named scope, 9 lines:

```cpp
thread_local bool t_explosionPlaces = false;
class ScopedExplosionPlaces
{
  public:
    ScopedExplosionPlaces() noexcept : m_set(t_explosionPlaces, true) {}

  private:
    ScopedSet<bool> m_set;
};
...
        const ScopedExplosionPlaces cScope;
```

+7 lines, the same object code, the same nesting, the same early-return safety. The measured precedent is
`DragonSouls::ScopedSilence`: 8 lines of class in the header and 4 of constructor, for what a same-file flag does
in one. It earns them only because `JoinBridge.cpp` sets it.

### Shown on `g_forceAnimation` (the one real global)

Today: 1 definition and a stale TODO (`AnimationHooks.cpp:41`), 4 `extern` lines in four `.cpp` files (one
unused), 4 setters (three `ScopedSet`, one `WithLocalReset`). 6 declaration lines.

```cpp
// DeathCalls.cpp:10, ItemCalls.cpp:38, ActorValueEvents.cpp:19, ActorHooks.cpp:154
extern thread_local bool g_forceAnimation;
...
        const ScopedSet cScope(g_forceAnimation, true);            // DeathCalls.cpp:59
        aActor.KillImpl(pKiller, 100.f, true, cRagdoll);
```

As a named scope (`ScopedForcedAction`: 8 lines of class in a header, 4 of constructor in `AnimationHooks.cpp`),
the externs and the TODO go: +12, -5, **+7 lines**. What it buys: the variable becomes private to one file.

The smaller way to the same end: one `extern` line in a hooks header, the four in `.cpp` files and the TODO
deleted: +1, -5, **-4 lines**. The setters stay one line each.

Both examples add code for no removed risk. The risk a scope type could remove (a set without its clear) is the
one `ScopedSet` already removed. **Recommendation: leave the hidden-argument flags as bare `ScopedSet`s; add a
named type only when a second file must set one, as today.**

A second idea, also not recommended: fold the bare bools into `ScopedOverride<Tag>`, which is the most compact
form (one `using` line a kind). It is a counter, so an inner scope cannot say "not here": `t_worldImpact` is set to
`!pShooter`, `s_applyHealPerkBonus` to its argument. And 17 of the hidden arguments carry a value, not a bool.

## What lint could enforce

Not run: these are matcher sketches for `scripts/lint/ast_rules.txt`, with what each would flag today by reading.
No rule here is keyed on a comment.

1. **`extern_thread_local`: an `extern thread_local` declared in a `.cpp`.** Declare it in a header or make it
   file-local. Flags 5 lines today: the four `g_forceAnimation` externs and `g_animErrorCode`. Zero after PR 2.
   `varDecl(hasThreadStorageDuration(), unless(isDefinition()), isExpansionInMainFile())`.
2. **`thread_local_by_reference`: a function returning a non-const reference to a `thread_local`, or one bound to
   a non-const reference parameter other than `ScopedSet`'s.** This is how three hand-scoped sets escape
   `hand_scoped` today. Flags `GivingHere()` (`StoryGifts.cpp:22`), `InUpdate()` (`World.cpp:82`) and
   `ActorValueEvents.cpp:54`. The first two would need rewriting to pass; see "Leave alone".
3. **Widen `hand_scoped`'s `scoped` to any type and to `++`/`--`.** Flags `s_picks` (`:403`, `:405`) and
   `t_nativeDepth` (`:309`, `:329`); zero after PR 3. `ScopedOverride`'s counter and `ItemMenuWatch`'s two (in
   `Code/engine`) are in constructors and destructors: the rule must skip a `++`/`--` there, or name those types.

**Not recommended: "no bare `thread_local bool` outside the scope type".** It would flag 27 live flags, all
already RAII, and passing it costs the +7 lines each shown above (about +190). A rule on every write to a
`thread_local` is also wrong: `t_consoleScript`, `s_owner`'s use-once clear, `t_slot` and `s_caller` are single
writes that are correct, and each would need an exemption.

## Order of work (small PRs, most dangerous first)

Nothing here is dangerous; the order is by how sure the gain is.

1. **Dead flags and orphan declarations.** The two cancel flags, `g_animErrorCode`, the unused extern, the TODO.
   About -8 lines. No behaviour change: the conditions drop a term that was always true.
2. **`g_forceAnimation` declared once**, in a hooks header; `s_playerAction` and `s_replayedAction` moved into
   `AnimationHooks.cpp`'s anonymous namespace (they have external linkage today, with file-local names). -4 lines.
   With lint rule 1.
3. **Hand-set leftovers onto `ScopedSet`**: `t_nativeDepth`, `s_picks`, `WithLocalReset` (the fake engine's
   resurrect changes with it; `GameTests` covers it). About -8 lines. With lint rule 3.
4. **`t_consoleScript`, only if wanted**: forget the script when the compile produced no code (`Script+0x28`
   is 0; needs that field typed), or leave it and keep the IDA comment. One or two lines; no bug shown.
5. **`Hooks::HookBase::Caller()` on a `Detour` is never set** (`Sides.h:93`, `:146`: only `Split::Run` writes
   `s_caller`, and a `Detour`'s `Hook` is installed without `Run`). Its two users are split hooks, so nothing is
   wrong today; a `Detour` that called it would read null. Moving `Caller()` off `HookBase` onto the split kinds
   makes that a compile error, about +4 lines. Optional. Also: read `Caller()` before `Real`, as both users do; a
   recursive call overwrites it.

## Leave alone

- Every hidden argument set by a bare `ScopedSet` or a named scope (the table below): right as written.
- `ScopedOverride<Tag>` and its 11 kinds. The one thing to know: a scope covers **everything** the engine does
  under the call, the game's own side effects included (`InventoryService.cpp:723` resets an inventory under two
  of them, on purpose). No wrong case found.
- `StoryGifts::Run`: its value is computed under a lock in the constructor body; a `ScopedSet` member needs a
  helper and saves nothing.
- `World.cpp`'s `InUpdate` and `t_logged`: debug and test builds only, a diagnostic.
- `FreedWornList`, `AliasArrayWalks`: engine facts with unit tests, one per thread by design.
- `LockOrder`'s three, `CrashHandler`'s `t_unwinding`, `MainLoopTasks`' `t_running`.
- The crime trio, `JudgedFor`, the five `t_native*`: the "for player X" family. They are what `party-model.md`
  needs from an engine that names one player.

## Every flag

Each entry: the flag and where it is defined, what it means, its kind (1-5 as in the table above); **Set**
(who writes; RAII means `ScopedSet` unless said); **Read** (who reads); **Thread** (where it runs, and how I know:
C = read in our code or its comments, D = our docs, I = IDA in this audit, ? = not read); **Nests** (can a scope
open inside itself, and what happens). "Same call" means the reader runs under the setter's engine call, on its
thread. Numbers are Address Library IDs of the hooked or called function. Paths are under `Code/hooks/` unless
they start with `sync/` or `plugin/`.

### Animation and actions

- **`g_forceAnimation` `AnimationHooks.cpp:42`**: the action under way is one we make on this actor: a copy takes it,
  and it is not sent. Kind: 2.
  - Set: RAII: `DeathCalls.cpp:59` (37896), `ItemCalls.cpp:157`, `:191`; by hand: 37321's hook via `WithLocalReset`.
  - Read: 38949's hook (`ActionRules::Before`/`After`).
  - Thread: any; same call (?).
  - Nests: yes, restores.
- **`s_playerAction` `:44`**: this game's player's own action is under way; its partner's half starts inside it.
  Kind: 2.
  - Set: RAII in 38949's hook.
  - Read: 38949's hook, nested.
  - Thread: same call (C).
  - Nests: yes: inherits (`old or player`).
- **`s_replayedAction` `:46`**: a replayed action is under way: its owner's game judged it. Kind: 2.
  - Set: RAII in `ActorActions::Force` around 38953.
  - Read: 38949's hook; 78260's hook.
  - Thread: same call (D, `kill-moves.md`).
  - Nests: yes, restores.
- **`g_animErrorCode` `Bridges/AnimationBody.cpp:64`**: nothing: a declaration with no definition. Kind: dead.
  - Set: nobody.
  - Read: nobody.

### Items

- **`t_addReported` `ActorHooks/Item.cpp:75`**: 37525 reported this add; 19688 under it does not report it again.
  Kind: 2.
  - Set: RAII in 37525's hook.
  - Read: 19688's hook.
  - Thread: same call (C).
  - Nests: yes, stays true.
- **`t_pickUpGranted` `PlayerCharacterHooks.cpp:117`**: the host granted this pick-up: do not ask again. Kind: 2.
  - Set: RAII in `ItemCalls::PickUpGranted`.
  - Read: 40533's hook, called directly.
  - Thread: main (C).
  - Nests: not nested.
- **`s_freedWornList` `ReferenceHooks/Item.cpp:152`**: the list 19694 freed inside this `RemoveItem`: not taken or
  freed again. Kind: 3.
  - Set: 19694's hook (`Unequipped`); depth by a local RAII in 16059's hook.
  - Read: 16059's hook (`IsFreed`).
  - Thread: same call (D, `inventory-changes.md`).
  - Nests: yes: 16059 calls itself, a slot a depth (8).
- **`s_walks` `ReferenceHooks/AliasInstances.cpp:15`**: 12728 is walking an alias array: an emptied array is removed
  after the walk. Kind: 2+3.
  - Set: 12728's hook: `Begin`/`End` by hand around `Real`.
  - Read: 12047's hook (`Defers`).
  - Thread: same call (D, `form-state.md`).
  - Nests: yes: counted, lists kept to the outermost.
- **`ScopedOverride<Tag>::s_refCount` `sync/items/Overrides.h:19`**: this change is ours (or the host's, or the
  player's own): hooks under it do not report or refuse it. Kind: 2.
  - Set: RAII counter; 11 kinds, about 60 scopes.
  - Read: `IsOverriden()`, about 40 reads.
  - Thread: same call; set from `sync` twice (`MagicService.cpp:185` ?, `InventoryService.cpp:723`).
  - Nests: yes, counted; cannot be switched off inside.

`ScopedReferencesOverride` is also used as a real re-entrancy guard (kind 1): 19790's hook raises it, then calls
`SetPosition` again (`ActorHooks/Movement.cpp:53`, named `recursionGuard`).

### Crime (`Bridges/CrimeBridge.cpp`)

- **`t_criminal` `:42`**: the crime being raised for "the player" is this guest's copy's. Kind: 2.
  - Set: RAII: hooks on 37425, 37426, 37428, 37427, 39631, 37534; `CrimeBridge::Judge` (`:940`).
  - Read: hooks on 39515, 39557, 37757; the swapped calls in 37556 (29811, 29855).
  - Thread: main and AI threads; 39557 → 39631 carried by `s_pending` (C).
  - Nests: yes: inherits the outer when the inner has no guest.
- **`t_payer` `:43`**: the fine being paid is this guest's. Kind: 2.
  - Set: RAII in 40659's hook, from `GuestScripts::NativeGuest()`.
  - Read: hooks on 37511, 16120; 40659's own tail.
  - Thread: same call; the source is ?.
  - Nests: not nested.
- **`t_warned` `:44`**: the steal warning's step names this guest's copy, not the player. Kind: 2.
  - Set: RAII in 39673's hook.
  - Read: the five swapped calls in 39673; 16120's hook.
  - Thread: AI thread, same call (C).
  - Nests: not nested.

### Dialogue and conditions

- **`t_pJudged` `Bridges/DialogueBridge.cpp:67`**: a list build is on: judge each topic for these characters too.
  Kind: 2.
  - Set: RAII in 35287's hook.
  - Read: 35303's hook.
  - Thread: main, same call (C).
  - Nests: not nested.
- **`t_judgements` `:68`**: the build's topics, each with every character's line. Kind: 3.
  - Set: 35303's hook appends; 35287's hook clears before and after.
  - Read: 35287's hook.
  - Thread: main (C).
  - Nests: not nested; a nested build would mix.
- **`t_pJudged` `Misc/JudgedFor.cpp:23`**: conditions on this thread are judged for this character as the player.
  Kind: 2.
  - Set: RAII: `JudgedFor::Scope` (35303, 34062, `MagicCalls::AddTarget`, `BGSStoryManager.cpp:36`, harness).
  - Read: 29924's hook; `JudgedFor::Get()`.
  - Thread: every thread, same call (C).
  - Nests: yes, inner wins, restores.
- **`t_mode` `:24`**: whether the player as subject or target becomes the character. Kind: 2.
  - Set: RAII, same `Scope`.
  - Read: 29924's hook.
  - Thread: as above.
  - Nests: as above.

### Combat

- **`t_fromRequest` `Combat/Traps.cpp:22`**: this trap contact is the one a guest asked the host to raise. Kind: 2.
  - Set: RAII in `Traps::RaiseContact` around the event push.
  - Read: 53999's hook.
  - Thread: main, same call (?: the dispatcher calls its sinks in the push).
  - Nests: not nested.
- **`t_source` `Combat/WorldHits.cpp:21`**: the damage under way is a hit's, the world's hit's, or no hit's. Kind: 2.
  - Set: RAII in 38586's hook.
  - Read: `Before<37335>`; `Copy/Hits.cpp` via `WorldHits::Current()`.
  - Thread: any; 38586 queued runs the hook again (C).
  - Nests: yes, inner hit wins.
- **`t_judgedHere` `:22`**: hits made here are this game's own to judge. Kind: 2.
  - Set: RAII: `WorldHits::JudgedHere` (38185's hook, `Traps.cpp:104`).
  - Read: 38586's hook, which writes it into the hit.
  - Thread: carried by `HitData::kJudgedHere` (C).
  - Nests: yes, stays true.
- **`s_holding` `Copy/CombatGroups.cpp:42`**: this thread is inside our Hold, with 403935's lock: the copy's start is
  ours. Kind: 2.
  - Set: RAII: `StartLock`.
  - Read: `OnCopy` hooks on 38566, 46873, 46874; 37534's hook (`PartyAggro.cpp:275`).
  - Thread: main, same call (C).
  - Nests: `StartLock(false)` inside would switch it off; not done.
- **`s_copyTracking` `Copy/HeadTracking.cpp:20`**: a copy's `ProcessTracking` is asking: its own detection is not
  asked. Kind: 2.
  - Set: RAII in `OnCopy<38009>`.
  - Read: 37758's hook.
  - Thread: same call (D, `stealth.md`).
  - Nests: not nested.
- **`s_swinger` `PlayerHands.cpp:50`**: the actor whose swing 38628 runs now. Kind: 2.
  - Set: RAII in 38628's hook.
  - Read: the swing's impulse call; 25931's and 19526's hooks.
  - Thread: main: 38603 sends it there (C).
  - Nests: not nested.
- **`t_worldImpact` `Projectiles/ProjectileHooks.cpp:106`**: the projectile hitting now was shot by no actor. Kind: 2.
  - Set: RAII in 44204's hook (`!pShooter`).
  - Read: 34526's hook via `CombatCalls::WorldImpact()`.
  - Thread: same call (C; ?).
  - Nests: yes, inner sets its own.

### Magic

- **`s_applyHealPerkBonus` `Magic/MagicTargetHooks.cpp:124`**: the effect being added gets the heal perk's bonus.
  Kind: 2.
  - Set: RAII in `MagicCalls::AddTarget` from its argument.
  - Read: 34053's hook.
  - Thread: main, same call (C).
  - Nests: restores.
- **`s_applyStaminaPerkBonus` `:125`**: another player's character has perk 0x581F9 for this add. Kind: 2.
  - Set: as above.
  - Read: 21622's hook.
  - Thread: as above.
  - Nests: restores.

### Scripts (`Papyrus/`)

- **`t_nativeGuest` `GuestScripts.cpp:177`**: calls this thread queues, and effects it makes, are for this player.
  Kind: 2.
  - Set: RAII: 104651's hook, 55744's hook, `ScopedCause` (10 users).
  - Read: hooks on 104943, 53954, 53955; `NativeGuest()` (5 users).
  - Thread: VM threads and main; carried by `ScriptTags` (C).
  - Nests: yes, inner wins, restores.
- **`t_nativeStory`, `t_nativeStartup` `:178`, `:179`**: the running native's stack is the story's, or a start-up's.
  Kind: 2.
  - Set: RAII in 104651's hook.
  - Read: 104943's hook.
  - Thread: as above.
  - Nests: as above.
- **`t_nativeDepth` `:180`**: how many natives are running on this thread. Kind: 2.
  - Set: by hand `++`/`--` in 104651's hook.
  - Read: 104943's hook; `InNative()`, `StoryCalling()`.
  - Thread: as above.
  - Nests: counted.
- **`t_nativeScript` `:181`**: the script whose function called the running native. Kind: 2.
  - Set: RAII in 104651's hook.
  - Read: 53954's and 53955's hooks; `StoryCalling()`, `NativeScript()`.
  - Thread: as above.
  - Nests: inner wins.
- **`t_giving` `sync/scripts/StoryGifts.cpp:24`**: the `AddItem` running now was queued by a quest's script. Kind: 2.
  - Set: `StoryGifts::Run`, by hand RAII, in 56095's hook.
  - Read: item hooks via `GuestScripts::StoryGiving()`.
  - Thread: main: the functor's run (C).
  - Nests: yes, restores.
- **`t_losPoll` `GuestSight.cpp:26`**: the sight question comes from the registrations' poll, of this VM. Kind: 2.
  - Set: RAII in 54037's hook.
  - Read: 53829's hook.
  - Thread: same call (C).
  - Nests: not nested.
- **`t_pCall` `PartyNatives.cpp:73`**: a script's controls call is running, for this holder. Kind: 2+3.
  - Set: RAII: `PartyNatives::Scope`.
  - Read: 68545's hook, which also writes what was asked into it.
  - Thread: VM thread, same call (C).
  - Nests: yes, inner wins.

### Console, quests, world

- **`t_consoleScript` `ConsoleHook.cpp:30`**: the script the console just compiled: its run is this game's typed line.
  Kind: 3.
  - Set: by hand in 21954's hook.
  - Read: 21886's hook, which clears it.
  - Thread: main, 441582 calls both (I).
  - Nests: stays set if nothing was compiled (finding 3).
- **`t_inConsoleInvoke` `:31`**: a typed console line is running. Kind: 2.
  - Set: RAII in 21886's hook.
  - Read: `InGuestConsole()`.
  - Thread: same call (D, `console.md`).
  - Nests: restores.
- **`t_suppressRouting` `:32`**: the line running is one the host was sent: do not send it on. Kind: 2.
  - Set: RAII in 21886's hook.
  - Read: `InGuestConsole()`.
  - Thread: as above.
  - Nests: restores.
- **`t_consoleText` `:33`**: the running line's text. Kind: 2.
  - Set: RAII in 21886's hook.
  - Read: `CurrentLine()`.
  - Thread: as above.
  - Nests: restores.
- **`s_skipFragments` `Forms/TESQuestHooks.cpp:29`**: the stage being set runs no fragment, only its callback.
  Kind: 2.
  - Set: RAII in `ScriptCalls::SetStageWithoutFragments`.
  - Read: 53987's hook.
  - Thread: same call (C: 25260).
  - Nests: not nested.
- **`s_raising` `Misc/StoryEventsHooks.cpp:30`**: this story event is one we raise for a character: not a guest's own
  to send. Kind: 2.
  - Set: RAII in `Add` around 32359.
  - Read: 32330's hook.
  - Thread: same call (C: 32330's one caller).
  - Nests: not nested.
- **`t_explosionPlaces` `ModManagerHooks.cpp:19`**: the reference being created is an explosion's placed object.
  Kind: 2.
  - Set: RAII in 43830's hook.
  - Read: `HostEngine.cpp:192` via `WorldCalls::ExplosionPlaces()`.
  - Thread: same call (C: 13723 under 43830).
  - Nests: stays true.
- **`s_fastTravel` `TimeManagerHooks.cpp:21`**: the time passing now is a fast travel's. Kind: 2.
  - Set: RAII in 40445's hook.
  - Read: 36291's hook.
  - Thread: main, same call (D, `calendar.md`).
  - Nests: not nested.
- **`t_silent` `DragonSouls.cpp:16`**: souls written now are set, not gained: no HUD line, no event. Kind: 2.
  - Set: RAII: `DragonSouls::ScopedSilence` (`JoinBridge.cpp:404`).
  - Read: 38505's hook.
  - Thread: main, same call (?).
  - Nests: stays true.
- **`s_cancelAnimationWaitEvent` `ReferenceHooks/World.cpp:31`**: nothing: always false. Kind: dead.
  - Set: nobody.
  - Read: 56206's hook.
- **`s_cancelAnimationEvent` `:47`**: nothing: always false. Kind: dead.
  - Set: nobody.
  - Read: 56205's hook.

### The graph (`Havok/`)

- **`s_restoring` `GraphInternalState.cpp:199`**: a state restore is on: walk with Havok's own 59318. Kind: 2.
  - Set: RAII around 58373.
  - Read: 59319's hook.
  - Thread: the graph's update thread, same call (C).
  - Nests: not nested.
- **`s_inStream` `GraphStreamHooks.cpp:38`**: the engine calls under way are the stream's own replay: pass them, do
  not record. Kind: 2.
  - Set: RAII in 63587's hook around the replay.
  - Read: hooks on 63568, 63591, 63587, 58329, 59583, 63050.
  - Thread: job threads, same call (C).
  - Nests: not nested: 63587's hook passes through when set.
- **`s_owner` `:194`**: an owner's 63587 is under way: the first 58329 on its behaviour graph is its step. Kind: 2.
  - Set: RAII in 63587's hook; cleared once read.
  - Read: 58329's hook.
  - Thread: as above.
  - Nests: restores.
- **`s_picks` `:196`**: the owner's picks for the copy's step being replayed. Kind: 2.
  - Set: by hand around `GraphUpdate::Plain` in `SkyrimGraphTarget::Update`.
  - Read: hooks on 59583, 63050.
  - Thread: as above.
  - Nests: not nested (`s_inStream`).

### Diagnostics and the frame

- **`t_slot` `BSCore/LockOrder.cpp:64`**: this thread's record of held locks. Kind: 4.
  - Set: once a thread, `CurrentSlot`.
  - Read: the lock hooks.
  - Thread: per thread by design.
  - Nests: n/a.
- **`t_reporting` `:65`**: our report is running: the locks it takes are not tracked. Kind: 1.
  - Set: RAII in `Report`.
  - Read: hooks on 68233, 68234 and the others.
  - Thread: same call (C).
  - Nests: stays true.
- **`t_stretch` `:66`**: which stretch of the frame this thread is in. Kind: 2.
  - Set: RAII: `LockOrder::FrameStretch`.
  - Read: the edge recorder.
  - Thread: main (C).
  - Nests: restores.
- **`s_caller` `Hooks/Sides.h:142`**: where the engine called this ID from. Kind: 4.
  - Set: `Split<Id>::Run`, each call.
  - Read: `HookBase::Caller()` (`Copy/Hits.cpp:74`, `:83`).
  - Thread: same call (C).
  - Nests: a recursive call overwrites it; read before `Real`.
- **`t_running` `MainLoopTasks.cpp:12`**: this thread is draining the main loop's tasks: run now, do not queue.
  Kind: 5.
  - Set: RAII in `Run`.
  - Read: `RunOrQueue`.
  - Thread: main (C).
  - Nests: stays true.
- **`t_unwinding` `plugin/CrashHandler.cpp:42`**: a fault now is the stack walker's own: let it through. Kind: 2.
  - Set: RAII in `UnwindFrame`, `UnwindLeaf`.
  - Read: the vectored exception handler.
  - Thread: same thread: SEH (C).
  - Nests: restores.
- **`t_inUpdate` `sync/game/World.cpp:84`**: this thread is inside `World::Update` (debug and test builds). Kind: 5.
  - Set: by hand `++`/`--` around `Frame`.
  - Read: `CheckThread`.
  - Thread: main (C).
  - Nests: counted.
- **`t_logged` `:90`**: the callers already logged on this thread. Kind: 4.
  - Set: `CheckThread`.
  - Read: `CheckThread`.
  - Thread: per thread by design.
  - Nests: n/a.

## Outside the three folders

Not asked for; noted so the count is whole. `Code/engine/Interface/ItemMenuWatch.cpp:28` has two depth counters
(`t_changeDepth`, `t_uiDepth`), raised and lowered in `Change`'s and `UiCall`'s constructors and destructors. The
harness has two (`ActivateWatch.cpp:61`, `ConsoleOutput.cpp:37`), both `ScopedSet`.

## What was read

- **Read in the code:** every definition, every writer and every reader of the 56 variables (`git grep -w` for each
  name, then the functions), `ScopedSet.h`, `Overrides.h`, `Sides.h`, `scripts/lint/ast_rules.txt`.
- **Read in IDA (1.7.104):** `Script::CompileAndRun_Impl` (441582), its two siblings 441583 (compile only) and
  441584 (invoke only), `Console::RunQueuedCommands` (442673) and the ForEach walk 442679; comments recorded on
  each. The ForEach filter compiles with compiler name 0, which our Compile hook passes through.
- **Taken from our docs or comments, not re-read:** every "same call" marked C or D above.
- **Run:** the existing lint (`scripts/lint.py`, 628 files changed since `dev`): 0 problems, so `hand_scoped` flags
  nothing today.
- **Not done:** the new matchers above were not run (they are sketches); no test was run; the five orders under
  "Not read" are open.
