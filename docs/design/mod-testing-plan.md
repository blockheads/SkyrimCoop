# Mod testing plan

Drafted 2026-12-31. Part 1b is done since: GTS boots in about 45 s and holds 60 fps in both games, without a session
([testing.md](testing.md), The pack duo). Next is 1a. Mods come next, and the target is Gate to Sovngarde (GTS): 2,551 plugins,
199 SKSE DLLs, Skyrim **1.6.1170**. The 1.6.1170 part begins once `agent/code-review` is in dev. The rules for where a fix
belongs are in [mod-support.md](mod-support.md). "Read" below means read in code or in the executables.

```text
 1 GTS runs in co-op again           it did on 1 December
        |                            1a the 1.6.1170 gaps   1b it boots   1c keys work
        |
 2 the loop, by itself               both games stay up
        |
        |   tests + an AI playing both characters
        |        -> keep only what a player would notice
        |        -> fix, swap it into the running games, replay
        |
 3 people play                       what they find goes into the same loop
```

- **The loop is short already.** Measured on GTS on 2026-12-01: both games up and connected in 77 to 93 s, and a rebuilt
  DLL in the running games in 7 to 11 s ([testing.md](testing.md), The pack duo).
- **GTS is not 2,551 problems.** 1,211 of its plugins add no script, quest, NPC, spell, weapon or armour of their own.
  1,043 add something with a script. What the rest adds goes through the systems a session already shares. Counted from
  the plugin files, new records only.
- **Checks wait until something fails.** No run without mods first, and no run of GTS alone first. They are for telling
  whose failure it is (below).

## 1. GTS runs in co-op again

### 1a. SkyrimCoop on 1.6.1170

```text
for each patch site that is 1.7.104-only today (79 checked in both executables):
    same place (72)          -> both versions share the value
    moved, has a value (2)   -> SwingImpulseCall, BookModeCall: nothing to do
    moved, needs one (5)     -> DetectionRange     0x16A     TeammateSneakCall  0x52C
                                DetectionLight     0x208     SweepReturn        0x5BB
                                DetectionSneak     0x419
for each raw image address (4):
    look it up by ID         -> MenuStackTarget 82096        CrimeGoldEvents    41061
                                ServeTimeSkillTarget 41568   LocalMapFreezeTarget 68248
for each function whose field offsets differ (28 left):
    compare the fields we use -> RuntimeVersion.h where one moved
build for 1.6.1170, offline gate, then straight to GTS
```

- Today that build refuses to host or join: `DeleteQueueReturn` is 0 (`Code/hooks/Intercepts/Actors.cpp`) and
  `PairSites` is false (`Code/hooks/Intercepts/Pairs.cpp`), so `SessionProblem` (`Code/plugin/Play/Online.cpp`) always
  has an answer.
- Of 969 engine IDs, only 524025 is missing from 1.6.1170's library, and it is already handled. Of 851 functions
  compared, 711 are the same instruction for instruction. 57 of the rest only show the known player +8 and VM +0x10
  shifts.
- The 28: 19516, 29582, 32374, 34145, 34573, 35727, 35728, 37200, 37321, 37347, 37348, 37542, 37710, 37896, 39912,
  40150, 40437, 40438, 40510, 40656, 51968, 51981, 53102, 54037, 68115, 68617, 75940, 77851.
- Not compared: vtable slots (`CursorPostDisplaySlot`, `SetCrimeGoldSlot`) and the actor flag bits.
- 1.6.1170 without mods is there when a failure needs it: [runtime-versions.md](../re/systems/runtime-versions.md), the
  1.6.1170 duo.
- Nothing to revert: support was deleted on 2026-11-26 (`d9c37913b`) and restored on 2026-11-29 (`040947706`). What is
  missing came with the December rewrite, which gave its new patch sites 1.7.104 values only. The five that moved are
  all new sites, so git has no older value for them.

### 1b. It boots

```text
pack folder/
  Plugins.txt        rebuilt from the published pack's own list (checked: byte for byte the file pack.json expects)
  documents/         Skyrim.ini, SkyrimPrefs.ini, with the pack's changes
  pack.json          "local": ".", "documents": "documents"      relative paths already work
  Data/SKSE/Plugins  SkyrimCoop.dll of the day, deployed by the duo; SkyrimSoulsRE.dll set aside
```

- It refuses to boot today because `pack.json` reads Steam's live Plugins.txt, and another pack has replaced that one.
- Skyrim Souls RE unpauses menus, which is what a session already does (`Code/adapters/Time/Menus.cpp`). Both edit the
  same menu flags and pause count, so it stays out of the first runs. Upstream's answer is to turn its own version off
  when Souls RE is loaded; that is the way back in if players want it.
- **GTS alone, when a crash needs it.** `COOP_PACK=1 coop_test.py launch --vanilla` starts one game without our plugin. On
  2026-12-01 GTS alone was up in 47 s this way; `SkyrimCoopVanillaHarness` has to be built for 1.6.1170. A crash or freeze there is
  GTS's or Proton's, not ours.

### 1c. Keys work

```text
may a key be pressed?
    now:   only "HUD Menu" and "LoadWaitSpinner" are open
    then:  every open menu neither pauses, nor takes the cursor, nor is modal
startup boxes:  pack.json "startup_notices" = the text of each one-button box
finding NPCs:   by form ID, never by name (the pack renames them)
```

- The first is in `scripts/coop_harness/actions/input.py` and `Code/harness/TestHarness/Play/PlayerInput.cpp`. Mods
  keep HUD menus open all the time, so without it nearly every scenario that presses a key fails for the same reason.
- GTS shows a setup box on a new game. Booting from a save made in the pack avoids it.

## 2. The loop

```text
boot GTS once, both players in the world
   |
   +--> the gate scenarios (26), then an AI playing both characters
   |          walk, talk, trade, steal, fight, die, save, rejoin
   |          and what only GTS has:
   |             a face in RaceMenu, a Campfire tent, hunger and cold,
   |             climbing (SkyParkour), lock-on (True Directional Movement),
   |             Precision's hits, a settings page, a modded follower
   |    keep:  crash, freeze, stuck, an action that does nothing,
   |           a lost item or lost progress, something plainly wrong on screen
   |    drop:  a pose or an object slightly off
   |    each one kept is saved as a replay
   |    fix -> cog swap -> replay it
   +----------'
```

- The AI plays through the `skyrim-coop` MCP (`go_to`, `talk`, `use`, `take`, `fight`, `travel`, `screenshot`,
  `checkpoint`, `record_export`). Nobody has let one play freely yet. The first evening is a trial: if its list is no use,
  stop it and keep the scenarios.
- The scenarios test Skyrim's own features. Green on GTS says the mods did not break co-op; it says nothing about whether
  survival, RaceMenu or climbing work in a session. That is what the playing is for.
- The whole suite runs on GTS once, when the gate is green there.
- A cog swap installs hooks late, and on GTS MinHook's thread freeze hung once on a late hook. If it comes back it is the
  first thing to fix, since the loop depends on it.

### Whose failure is it?

```text
replay it; it passes                       -> note it
happens on GTS without SkyrimCoop          -> not ours
fails on 1.6.1170 without mods             -> version gap: RuntimeVersion.h
the pack moved the place or the NPC        -> the scenario: another target, or a skip that says why
a menu, box or name confused it            -> the harness
crash, hook clash, something unsynced      -> SkyrimCoop core: a failing fast test first
the mod keeps its own state                -> list it; a patch outside SkyrimCoop if it matters
```

- On vanilla the gate takes about 29 minutes and the whole suite about 3 h 50. GTS will be slower; by how much is
  unknown.
- Three scenarios need vanilla late saves and cannot run on GTS as they are.
- **Memory.** Two GTS games used about 15 GB uncapped. On 2026-12-31 this machine had 11 GB available and its swap was
  full. A starved game stalls, and that reads as our bug. Close the browser and stop other workers before a GTS run. Two
  of its four memory slots are empty (2 x 16 GB fitted). Packs use pair 1 only.
- **Hooks to suspect first.** None of our 318 function hooks is on a function that a GTS mod is known to copy raw
  ([hook-coexistence.md](../re/systems/hook-coexistence.md)). 26 of them are functions that seven of the pack's DLLs
  also name in their source: 36564, 38770, 38899, 52486, 68115-68117 (Engine Fixes); 32784, 32803, 34518, 68617, 77226
  (Open Animation Replacer); 63050 (Paired Animation Improvements); 26231, 34526, 38586, 38628 (PapyrusExtender);
  43690 (PhotoMode); 38627, 60849, 63358, 63587, 77851 (Precision); 37542, 38626, 55923 (po3's Tweaks).
- Known from the last GTS runs (2 December, before the rewrite): an unexplained `1429BDE3`.

### What a mod remembers about a guest

```text
in the session     each game runs the mod for its own player        should work
on a rejoin        the guest loads the host's save, so
                     the mod DLL's own data (.skse)     is the HOST's
                     the mod's quest scripts            are the guest's, for 16 quests
```

- **The limit of 16 is too low for GTS.** 226 of its quests are a player's own by our rule (`BodyRecord`,
  `Code/sync/scripts/rules/Body.cpp`), and 184 of those run from the start with a script. Vanilla has 2. A character
  carries 16 (`kMaxPersonalQuests`, `Code/encoding/Values/CharacterSheet.h`), taken in load order, and GTS's first ones
  are mostly settings pages and small helpers. The guest still runs all of them; past 16 their values are the host's
  after a rejoin. Counted from the plugin files. A quest with nothing to save takes no place, so which 16 get in is not
  known. Raising the limit is small; it makes the guest's ten-second check longer, which
  `PersonalScriptStatus().samples` measures.
- **Survival needs.** Survival Mode Improved took the scripts off the hunger, cold and exhaustion quests and does the
  work in its DLL. Its values come with the host's save (inferred from its files, not tried).
- **RaceMenu.** Sculpting, overlays and body morphs are in its own `.skse` record. We replace only our own record
  there (`ProjectCoSave`), and copies show the vanilla part of a face. The requirements put these looks out of scope
  ([actors.md](../requirements/features/actors.md)).
- Carrying such data needs one adapter per mod ([ideas.md](../ideas.md), Per-player mod data). Accept the gap at
  first and raise only the limit.

### Efficiency

```text
measured on vanilla    5 Nov   vanilla alone, host and guest: all 55-60 fps
                       12 Dec  host 16.4 ms, guest 18.0 ms a frame (median), Whiterun's market
measured on GTS        never
already gone           comparing every quest and every global several times a second
                       GTS has about 8,600 quests and 13,200 globals; vanilla 2,274 and 1,117
first to look at       the guest's UpdateAI hook, about 99,000 calls a second in Whiterun
```

- The games are capped near 60 fps, so a small cost can hide in the vanilla numbers.
- Only changed quests and globals are read now (`Code/sync/quests/HostQuests.cpp`, `Code/sync/world/HostVariables.cpp`);
  the full lists are read once, when a world starts.
- No optimization without a number from GTS. Fix what is at the top of the difference between the two walks.

## 3. People play

Ready when: it boots and joins 5 times of 5; the gate is green apart from skips with a reason; an hour of play has no
crash or freeze; saving and rejoining works. The host's mod list must match on every game (plugin names, order and
slots are checked; SKSE DLLs, INIs and assets are not).

A friend needs GTS as well, and `sms` cannot hand it out today: the host's `published.json` points at the deleted Vortex
downloads. Its store has every one of those files, so this is a fix in SkyrimModSync, not here.

## What upstream has for specific mods

- **Behaviour mods (Nemesis, Pandora, movement and combat packs).** Upstream sends animation variables by number from
  a list per creature, which has to be extended for such mods. Not needed here: a sync point carries the graph's whole
  variable array and refuses only a different size (`Code/adapters/Animation/GraphPlayback.cpp`), so equal files on
  every game are enough. Open: Open Animation Replacer picks some animations at random, and those picks are not sent
  ([bugs.md](../bugs.md)).
- **DLL blocklist.** It lives in their launcher. Of its entries GTS has Engine Fixes, whose 7.x they accept as it is,
  and Souls RE (above).
- **Mod check on join.** Ours is stricter already (`Code/sync/join/rules/Compatibility.cpp`).
- **Public compatibility list** (232 entries, player reports). In GTS and flagged there: Behavior Data Injector, Leaps
  of Faith, Skyrim Sewers. Listed as working: SkyUI, USSEP, JK's mods, most of Immersive Speechcraft.

## The decompilation as a reference

[skyrim_decomp](https://github.com/Mudcrab-Team/skyrim_decomp) rewrites 1.7.104 as C++ that compiles to the same
bytes. It is a place to read, not something to run or build on: there is no game in it, and its README says none can
be built.

```text
engine ID -> 1.7.104 address -> reconstruction/INDEX.md -> the C++ file
                                        -> check it in IDA, note it as usual
```

- On 2026-12-31 it had 636 of the 852 functions we name, 204 of the 318 we hook and 11 of the 28 above. 557 of the 636
  are the same on 1.6.1170, so they describe GTS's version too.
- Missing are many of the long ones: 16059 `RemoveItem`, 38586 `ProcessHitEvent`, 40533 `PickUpObject`, 82082
  `UI::ProcessMessages`.
- Three functions compared with our own notes agree: 37541, 52486, 38820. Matching bytes prove what the code does, not
  its names; 38820 is unnamed there and is our `FinishReanimate`.
- Read it, never copy it in. Its licence says it grants no rights in Bethesda's work.
- The job, if wanted: fetch only the files behind our IDs (48 MB; the whole repository is about 5 GB) with
  `scripts/re/fetch_references.sh`, and let `scripts/re/id.py` print the file for an ID.
