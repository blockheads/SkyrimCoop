# Mod Support Architecture

SkyrimCoop is **100% modpack-agnostic**. Mod-specific code, plugin-specific workarounds, or modpack assumptions do not
belong inside `SkyrimCoop.dll` or the test harness.

## Three-Layer Model

```
+-------------------------------------------------------------------+
| Layer 3: Per-Mod Compat Patches (OUTSIDE SkyrimCoop)              |
|   e.g. "<Mod> - SkyrimCoop Compat" (small SKSE DLL or ESP/script) |
|   - Installed only by players/packs that use that mod             |
|   - Mod authors can also embed support using SkyrimCoopAPI.h      |
+-------------------------------------------------------------------+
                 |  SKSE Messaging API (C++) or native script (Papyrus)
                 v
+-------------------------------------------------------------------+
| Layer 2: SkyrimCoop Public Mod API (PROPOSED, not yet implemented)|
|   One header (SkyrimCoopAPI.h) + one wire channel opcode          |
|   - Role:      IsOnline(), IsHost(), IsGuest(), PartyMembers()    |
|   - Identity:  IsCopy(Actor*), IsOwner(Actor*), Form <-> NetId    |
|   - Transport: RegisterChannel(name, cb), SendToHost / Broadcast  |
|   - Lifecycle: session join/leave, player join/leave events       |
+-------------------------------------------------------------------+
                 |
                 v
+-------------------------------------------------------------------+
| Layer 1: SkyrimCoop Core (handles most mods automatically)        |
|   - Call-site / chained hooks (reduces hook collision risk with   |
|     other plugins)                                                |
|   - Generic engine sync (actors, quests, magic, inventory, anims, |
|     per-player system quests, Papyrus natives)                    |
+-------------------------------------------------------------------+
```

## Triage Rule for Modpack Testing

When running the test suite against a large modpack (`COOP_PACK=1`) exposes an issue:

1. **Hook collision, crash in our hook, or missing generic engine sync** -> fix in **Layer 1 (SkyrimCoop Core)**.
2. **Mod keeps custom C++ / Papyrus state outside engine sync, or acts wrongly on actor copies / guests** -> fix in
   **Layer 3 (external compat mod)** through **Layer 2 (`SkyrimCoopAPI.h`)**, kept outside `SkyrimCoop` (e.g., a
   dedicated `SkyrimCoopCompat` repository once the first mod needs one).
3. **Pack load times, asset size, or third-party mod CPU/memory bloat** -> fix outside SkyrimCoop (e.g., `SSESlopTweaks`
   and `pack-slim`), configured generically through `pack.json` (`docs/design/testing.md`, The pack duo).
