# Shared dialogue in one place: does the copy pattern fit?

An audit (2026-12-08, branch `feature/ownership` at `ea2e227ad`). No production code changed. The question:
can everything that exists because a conversation is shared live in one place, as copy logic now does
(`Code/sync/copy`, `Code/engine/Copy`), so every other feature deals with one ordinary conversation?

The model is not in question here (the host's game runs the conversation and says every line, each topic is
judged on the host for each player's character, every menu shows the party's list:
[`dialogue-on-guests.md`](dialogue-on-guests.md)). Only where the code lives.

## Plain findings

**Does the pattern fit? Partly. It is mostly true already, and the part that is not true is small.**

- **Shared dialogue is already in one place, by the copy rule's own measure.** Counting every mention of the
  shared conversation's types, messages and menu outside `sync/dialogue`, the bridge and the wiring gives
  **3, all in one file** (`FollowerService.cpp`). The same count for copies started at 690. There are no
  "100 if statements" about a shared conversation spread through the features. The copy refactor's payoff
  (features shrink because they stop asking) is not available here at that size.
- **Why: the picker already reaches features through one generic door.** A line's script runs on the host
  "for" the player who picked it: `GuestScripts::ScopedCause`, set in one hook (`BeginTopicInfo`, 25616).
  Features read "the player this script runs for" (the cause), which activations, triggers and story events
  set too. Barter, training, Speech experience, rewards and fines all ride that door and never mention a
  conversation.
- **The worries features re-solve are three, not eight**, and only in two features:
  1. *The picker's menu*: a menu the host's line opens belongs on the picker's screen. Solved three ways
     today (routed native for barter and training; a private message pair for follower trade; not at all
     for gifts).
  2. *That menu and the dialogue menu*: it must wait for, close, or sit over the dialogue menu, and the
     conversation must survive it. Solved twice (`DialogueService::OnMenu` for barter;
     `FollowerService::OnTrade`/`OnUpdate` for trade).
  3. *One at a time, freed on close, timeout or leaving*: follower trade's `m_trading` map. Its only instance.

  Rejected as feature worries (each lives in one place already): whose conversation it is, the NPC facing a
  talker who is a copy, who hears the line, say-once.
- **Does `FollowerService` go? Yes.** All 120 lines of it, its two messages and `HostFollowers`' trade part
  (about 35 lines) are worries 1 to 3 written out for one menu. A generic rule in the dialogue place replaces
  them. Read in IDA: it cannot be only "route `Actor.OpenInventory` like barter", because that native opens
  nothing unless the actor is a player teammate, a flag a guest's copy does not have (54728, below). The
  generic rule has to force the open or carry the menu itself.
- **Size of the move.** Out of features: about 190 lines (follower trade) and about 25 (barter, out of
  `DialogueService`). Into the place: about 110 (one `PickerMenus` rule, host and guest). Net about 100 lines
  fewer, one message pair generic instead of one per menu, gifts and a horse's or a mod's menu covered by the
  same rule. Then a larger, optional tidy: the bridge (898 lines) moved to `Code/engine/Dialogue/` and split
  by topic, which moves code and deletes none.
- **Where the mess is, plainly.** Inside the place, not around it: 2,574 lines in `sync/dialogue` and 898 in
  the bridge, most of it the party's list on every menu (held shows, voice-ready swaps, the highlight, the
  merge) and the host's conversation without its menu. That is the model's cost, as the earlier audit found.
  Putting it in one place does not shrink it, because it is in one place.

So: do the small thing (follower trade and barter onto one picker-menu rule, plus a gate that holds the count
at 0). Do not expect the copy refactor's effect. The folder split is worth doing only for the same-name rule
and the gate, and says so below.

## What was read, what was inferred

Read in full: `sync/dialogue` headers, `DialogueService.cpp`, `HostConversation.cpp`, `GuestDialogue.cpp`,
`DialogueMenuPolicy.h`, `SpeechService.cpp`; `DialogueBridge.cpp` lines 36-535 (state and every hook);
`sync/followers/*`, `FollowerMessages.h`, `engine/AI/FollowerTargets.cpp`; `PlayerNatives.cpp`,
`HostPlayerNatives.*`, `PartyNatives.cpp` 255-420, `PartyRules.cpp` 95-200, `NativeReach.cpp` 60-200,
`CodeReach.h` (the `Call` kinds); `Copy/Speech.cpp`, `ActorHooks/Speech.cpp`; `ownership.md`,
`dialogue-on-guests.md`, `followers.md`. `HostDialogue.cpp`: `OnPick`, `Leave`, `Face` and its function list.

Read in IDA (1.7.104, comments written there): `papyrus::Actor::OpenInventory` (54728) and the callers of
`ContainerMenu::OpenMenu` (51140).

By grep only (each mention seen in its line, the file not read): the other files of the inventory.

Inferred, marked where used: why `FollowerService` closes the dialogue menu before opening; that two games in
one follower's inventory would be safe.

## 1. The inventory

Mentions of dialogue, a conversation, `MenuTopicManager` or talking in `Code/`, outside `sync/dialogue`.
Classes: **(a)** shared-dialogue machinery in another place; **(b)** a feature that had to learn the
conversation is shared; **(c)** ordinary use any single-player mod would have. Lines are the file's whole
length unless a range is given.

### The place itself (for scale)

- `sync/dialogue/` 2,574 lines of production code and unit tests:
  - shared: `HostDialogue` 572, `HostConversation` 381, `GuestDialogue` 266, `DialogueService` 582,
    `DialogueMenuPolicy.h` 149, `PartyOptionText` 36, `IDialogueBridge.h` 134
  - not about a conversation at all: `SpeechService` 160, `IActorSpeech.h` 21, `DialogueEvent.h`,
    `SubtitleEvent.h`, `VoiceFiles.h` (an owner's voice and subtitles reaching its copies: any NPC's bark)
  - `SpeakerUpdate.h` 11: a crash guard, (b) below
- `engine/Bridges/DialogueBridge.cpp` 898, `.h` 44

### (a) Machinery in another place

- `engine/Misc/MenuTopicManager.cpp` 170, `.h` 118: the engine struct, plus `BuildOption`, `SetOptions`,
  `Options`, `AskKeepingPicked`, which exist only to show another game's list and judge for others.
- `engine/Misc/JudgedFor.cpp` 200 (lines 56-112 are the speech-check arithmetic, dialogue's alone),
  `JudgedRules.h` 89: judging conditions for another player's character. Shared with spells
  (`MagicTarget.cpp:164,185`) and story events (`BGSStoryManager.cpp:35`), so it is the party model's, not
  dialogue's. It stays where it is; only the speech check is dialogue's.
- `engine/Functions/Misc.h` 12 lines: the signatures of `MenuTopicManager`'s functions.
- `encoding/Messages/DialogueMessages.h` 293, `DialogueOption.h` 37, `Opcodes.h` 20 lines: the messages.
- `engine/Copy/Speech.cpp` 43: a copy says only its owner's lines (`ProcessResponse` 39643, `SpeakSound`
  37542). Copy logic, in the copy place. Correct where it is.
- `engine/Bridges/GuestEngine.cpp:360-366`, `QuestStarts.h` 17, `TESQuest::LoadDialogue`: a quest started by
  sync loads its lines, because a guest's menu builds the party's options from its own forms.

### (b) Features that learned the conversation is shared: the full list

1. **`sync/followers/FollowerService.cpp` 86, `.h` 34.** The whole file. Opens the picker's trade menu when
   the host says so, closes the dialogue menu first (`:42-46`), waits for it (`:61`), tells the host when
   the menu closed (`:49-57`), gives up after 5 s (`:63`), forgets on disconnect.
2. **`sync/followers/HostFollowers.cpp:40-44, 54-60, 91-114`, `.h:26,29,30`** (about 35 lines). The trading
   map: one player in a follower's inventory, a chat line for the second, pruned when the player or the
   follower is gone.
3. **`engine/AI/FollowerTargets.cpp:78-103, 153-161`** (about 35 lines). `OpenInventoryMenu` (51140): on the
   host, a mode-3 open on a follower is swallowed and recorded as a `Trade` order for the picker; `Plain`
   and `OpenInventory` open it past the hook on the picker's game.
4. **`encoding/Structs/FollowerMessages.h` 26**, two opcodes; `IPlayerBridge::OpenFollowerInventory`
   (`ports/IPlayerBridge.h:25-26`, `SkyrimBridgePlayer.cpp:358`, the fake's `FakePlayer.cpp:255-261`).
5. **`sync/dialogue/DialogueService.cpp:228-247`** and `m_bartering` / `m_resuming` through
   that file (nine mentions, about 25 lines), `DialogueMenuPolicy::CloseEndsConversation`,
   `DialogueBridge.cpp:108-112, 408, 763` (`IsBartering`). The leak in the other direction: the dialogue place knows barter by name
   (`"BarterMenu"`), to close its menu while the barter menu is up, keep the conversation, and reopen after.
   Follower trade solved the same worry again in its own folder.
6. **`engine/Bridges/CrimeBridge.cpp:630-632`.** A fine paid in a guard's line: the payer is the player the
   script runs for (`GuestScripts::NativeGuest()`). It asks for the cause, not the conversation: this is the
   generic door working. Listed because it is a feature acting for the picker; nothing to change.
7. **`engine/AI/FollowerTargets.cpp:48-55`** (`Record`): Recruit, Follow, Wait, Dismiss are noted with the
   cause as "who the follower follows". Same as 6: the cause, not the conversation. Stays.
8. **`engine/ActorHooks/Speech.cpp:38-46`, `sync/dialogue/SpeakerUpdate.h`.** `UpdateInDialogue` (37541) is
   skipped for a speaker with no process in a session: a guest's copy deleted mid-conversation. A copy
   lifecycle fact that shows up in dialogue; one hook, in dialogue's hook file already.
9. **`sync/join/HostSaveTransfer.h:32`, `JoinService.h:44`.** A join waits for the host's game to be able to
   save; "a conversation can take minutes". Whether the host's conversation without its menu blocks saving
   was not read. A wait a feature carries because of dialogue, shared or not: closer to (c).
10. **`sync/game/HostAuthority.cpp:86,105`, `GuestService.cpp:100`, `HostService.cpp:362,380`,
    `HostServiceReload.cpp:117`.** Wiring every feature has (a joiner is sent the conversation, a leaver
    leaves it, the role is made and dropped). Not a leak.

Items 1 to 5 are this refactor's `if (IsCopy())`. That is the whole of it: about 215 lines in five files.

### (c) Ordinary uses

- `engine/Papyrus/GuestScripts.cpp:396,456`, `.h:28`, `sync/scripts/StoryGifts.h:19`,
  `sync/items/InventoryChangeEvent.h:37`: "a quest's script" includes a line's fragment. The story's, shared
  or not.
- `engine/AI/AIProcess.h/.cpp` (`talkingToPC`, 39347), `Actor.h:457,501`, `TESObjectREFR.h:104`,
  `Combat/CombatGroup.h:75`, `Forms/TESTopic.h`, `Forms/TESQuest.h:47`, `References.cpp:94`,
  `sync/actorstate/AiStatePart.h:30`, `sync/actorstate/IActorState.h:21`: engine fields and comments.
- `engine/Misc/SubtitleManager.cpp` 62, `Bridges/SkyrimBridgeSpeech.cpp` 26: the voice and subtitle relay.
- `sync/world/ActivatePrompts.h`, `items/ContainerOpens.h`, `CanTalkToPlayer` (37469): players do not talk
  to, loot or pickpocket each other. About other players, not about a shared conversation.
- `sync/movement/MovementService.cpp:305`, `plugin/Ui/UiInput.cpp:37,161`, `encoding/Messages/JoinMessages.h`:
  comments.
- `plugin/SkyrimEngine.cpp`, `sync/core/IEngine.h`, `World.h`, `game/World.cpp`: the bridge and service made.
- `plugin/Diagnostics/EngineReads.*`, `Snapshot.cpp`, `harness/TestHarness/*` (about 70 mentions): readouts
  and test commands.
- `Code/external/steam/*`: Steam's own "conversation".
- Tests: `tests/host_authority/dialogue_tests.cpp` 979 (43 cases), `tests/games/dialogue_flows.cpp` 1,182,
  `dialogue_races.cpp` 549, `dialogue_walk.cpp` 613, `FakeDialogue.h` 697, `follower_flows.cpp` 168,
  `host_authority/follower_tests.cpp`, and one to four mentions in about 25 other test files.

## 2. The worries, named

Each candidate, confirmed or rejected from the code.

- **Whose conversation is it (the picker).** *Not a feature worry.* `HostConversation::LineFor` names the
  picker; `BeginTopicInfo` wraps the line in `ScopedCause`; from there a feature sees only
  `GuestScripts::NativeGuest()` (five readers: followers, crime's fine, magic's `ScriptFor`, quest starts,
  world events), and `PartyNatives::Scope` routes natives by it. One maker, one read. This is the copy
  pattern already built, under another name.
- **The picker's menu.** *Confirmed, worry 1.* How each menu reaches the picker today:
  - Training: `Game.ShowTrainingMenu` is a global whose code reaches this game's player, so
    `PartyRules::RouteOf` sends it to the cause's game (`kCauseGame`, `RoutedCallRequest`). Generic.
  - Barter: `Actor.ShowBarterMenu` is a method on the merchant; `NativeReach` names its engine call
    (`BarterMenu::OpenMenu` 50955) as `Call::kPlayerMenu`, routed the same way. Generic, one sink line.
  - Follower trade: `Actor.OpenInventory` calls `ContainerMenu::OpenMenu` (51140), which is not a sink. It
    is caught one level down, in the engine hook, and sent by its own message pair.
  - The audited branch opened gifts on the host. The handler rewrite sends the
    [gift to the picker](../re/systems/rewrite-commerce.md#a-guest-gives-valdr-a-potion)
    and keeps the script wait on the host.
  - Why trade is not a routed call (read in IDA, 54728):
    ```
    Actor.OpenInventory(abForceOpen)
      if actor.flags1 bit 26 (player teammate) or abForceOpen:  ContainerMenu::OpenMenu(actor, 3)
      else: nothing
    ```
    A guest's copy of the follower has no teammate bit (`dialogue-on-guests.md`, "Speaker flags": absent).
    Routed as written, the native opens nothing on the picker's game. The host's game passed that check;
    the call sent on must say so (`abForceOpen` true), or the menu is carried as a menu, not as a native.
- **A menu that must wait for the dialogue menu.** *Confirmed, worry 2*, solved twice and differently:
  barter opens first and `DialogueService` then closes the dialogue menu, keeps the conversation, reopens
  after; trade closes the dialogue menu first and opens when it is gone; training opens over it. Why trade
  closes first was not found written down (inferred: on a guest the conversation's close arrives after the
  line's script ran, so the menu would open under a live dialogue menu).
- **One at a time, freed on close, timeout or disconnect.** *Confirmed, worry 3, one instance.* Only
  `HostFollowers::m_trading`. No container, merchant or trainer has a lock (searched `Code/sync` for one).
  The conversation's own one-at-a-time is the model, inside the place.
- **The NPC facing a talker who is a copy.** *Rejected.* `LookAt`, `SetDialogueHeadtrack` (39465),
  `ShouldRotateToTrack` (38011), `NotifyDialogueFace`: all inside the place. No feature asks.
- **Who hears the line.** *Rejected.* `SpeechService` relays every owned actor's voice to its copies, in a
  conversation or not. `GuestDialogue` caches lines to replay a greeting: inside the place.
- **Say-once.** *Rejected as a feature worry.* Written only on the host (`BeginTopicInfo` returns for a copy).
  It matters to the judging question, not to placement.

## 3. Follower trade, concretely

Today:

```
host's game                         host's rules                picker's game
-----------                         ------------                -------------
line's script, cause = picker
 Actor.OpenInventory()
  51140 hook: mode 3, a follower
   -> order {Trade, picker}
   (menu not opened here)
HostEngine::TakeFollowerOrders ---> HostFollowers::Update
                                     alias filled?
                                     m_trading has it? -> chat "already trading"
                                     m_trading[npc] = picker
                                     NotifyFollowerTrade -----> FollowerService::OnTrade
                                                                  dialogue menu open? close it, wait
                                                                  OpenFollowerInventory (51140 Plain)
                                                                  5 s without a menu -> give up
                                     OnTradeClosed <----------- ContainerMenu closed:
                                      erase                       FollowerTradeClosedRequest
                                     each update: prune (player or follower gone)
```

With one rule, `PickerMenus`, in the dialogue place:

```
host's game                         host's rules                picker's game
-----------                         ------------                -------------
line's script, cause = picker
 any native reaching a menu sink
  (50955 barter, 51140 container,
   the gift menu's opener)
  -> routed call, forced            HostPlayerNatives::ToOwner
     (RoutedCallRequest, kOwner) --> HostPickerMenus:
                                      in use by another? chat line, dropped
                                      else InUse[ref] = picker
                                     NotifyRoutedCall --------> GuestEngine::RunPlayerNative
                                                                 a menu call? PickerMenus holds it
                                                                  until the dialogue menu is closed
                                                                  (asks it to close, keeps the
                                                                   conversation), then runs it
                                     PickerMenuClosedRequest <-- the menu it opened closed,
                                      erase                       or never opened in 5 s
                                     a player or reference gone: erase
```

- **What goes:** `FollowerService.*` (120), `FollowerMessages.h` (26) and its two opcodes,
  `HostFollowers`' trade part (about 35), `Followers::Command::Trade`, `IPlayerBridge::OpenFollowerInventory`
  and its two implementations, `FollowerTargets::OpenInventory` and `OpenInventoryMenu::Plain`, the
  `BarterMenu` branch of `DialogueService::OnMenu` with `m_bartering` (about 25).
- **What comes:** `sync/dialogue/PickerMenus.h` (the rule: hold until the dialogue menu is closed, the 5 s
  give-up, pure and unit tested), `HostPickerMenus` (the in-use map, about 40), `GuestPickerMenus` (about
  50), one message (`PickerMenuClosedRequest`), a sink line for 51140 in `NativeReach`, and the forced
  argument.
- **What stays in followers:** the anchors. `HostFollowers::Update` minus trade, `Anchors.h`, `Records.h`,
  `State.h`, `FollowerTargets`' `Teammate`, `SetBase`, `Resolve`, `Reevaluate`, `Set`. Who a follower follows
  is not trade and not dialogue; it reads the cause and stays as it is.
- **What cannot be made generic, and why:**
  1. *The forced open.* `OpenInventory`'s teammate test is the native's own; barter has no such test. Either
     the routed call's argument is rewritten for this one native (a per-native line, small, honest), or
     copies carry the teammate bit (the "speaker flags" row of the earlier audit, which nothing else needs
     today). Recommendation: the argument, in the one table that already names sinks.
  2. *The host's own player.* Today its trade also passes through `GrantTrade`, only for the lock. A routed
     call is made only for a guest's cause, so the host's own open must be told to `HostPickerMenus` another
     way, or the lock does not cover the host. This is the one piece that needs care.
  3. *The lock itself.* `ownership.md` decision 10 calls it a host rule, not a hold, and it stays a host
     rule here. Whether it is needed at all is an open question (below): chests have none.
  4. *The second mode-3 opener* (`sub_140A67930`: opens only within a distance of this game's player, else a
     HUD message; its caller was not identified, likely the favor command). It tests distance to the host's
     player, so for a guest far from the host it refuses on the host before any hook sees it. Not handled
     today either.

### Every other feature with this shape

- **A container (chest, corpse):** opened by the player's own activation on its own game; no line's script,
  no picker, no lock. Contents ride inventory sync. Not this shape.
- **Pickpocket, a corpse of an NPC:** `TESNPC::Activate` to 51140 on the player's own game; refused only for
  another player's character (`ContainerOpens::Refused`). Not this shape.
- **A merchant (barter):** this shape. Routed native (`kPlayerMenu`), plus the dialogue menu handling in
  `DialogueService::OnMenu`. No lock: two players can barter with one merchant in turn through the one
  conversation.
- **A trainer:** this shape. Routed native (a global on the player). Opens over the dialogue menu; no lock.
- **Gifts:** this shape, unbuilt.
- **A horse's inventory (saddlebags), a mod's `OpenInventory(true)`:** this shape; today a horse is not in
  the follower target map, so the menu opens on the host's game for a guest's cause. Covered by the rule.
- **The wait menu:** the player's own menu on its own game; `GuestWait` syncs what the wait did. Not this
  shape.
- **Lockpicking:** the player's own menu; the result goes to the host (`LockpickUnlock` 51968, the crime
  check). Not this shape.
- **A book:** the player's own menu. Not this shape.

Three built instances (barter, training, trade) and two unbuilt (gifts, any other actor's inventory).

## 4. The target

### Layout

```
Code/sync/dialogue/            decides; no Skyrim header; fast tests
  HostDialogue.*               the host's rule (as today)
  HostConversation.*           the host's game's role (as today)
  GuestDialogue.*              a guest's role (as today)
  DialogueService.*            every game's part, minus barter
  Menu.h                       was DialogueMenuPolicy.h: the menu's rules
  PartyList.h/.cpp             MergeDialogueLists, SameOptionIn, PartyOptionText
  PickerMenus.h                NEW: the menu a line opens for its picker
  HostPickerMenus.*            NEW: who uses which reference (was m_trading)
  GuestPickerMenus.*           NEW: hold, open, tell (was FollowerService)
  IDialogueBridge.h            the port

Code/sync/speech/              moved out: not about a conversation
  SpeechService.*, IActorSpeech.h, DialogueEvent.h, SubtitleEvent.h,
  VoiceFiles.h

Code/engine/Dialogue/          does; was Bridges/DialogueBridge.cpp (898)
  Bridge.cpp                   IDialogueBridge's methods
  Start.cpp                    37200, 24715, 37469, 52853, 40496
  PartyList.cpp                35287, 35303, 52857, 52858, ReplaceOptions
  Menu.cpp                     51509, 51508, 35272, the SWF reads and writes
  Line.cpp                     25616 (the picker's cause), 39465, 38011
  PickerMenus.cpp              51140's host side; the forced argument
  MenuTopicManager.*           moved from engine/Misc
```

The same-name rule holds for `PartyList`, `Menu` and `PickerMenus`. `Start` and `Line` have no file of their
name in sync (their decisions are in the roles): engine-only topics, as perks are for copies.

### What a feature sees

One thing only, and it has it today: **the player a script runs for.**

```cpp
// engine side: in a native or a hook under a script
uint32_t GuestScripts::NativeGuest();   // 0: this game's player; else a guest's character
// sync side: nothing. A feature's messages arrive as its own requests.
```

A feature may ask *for whom*. It can never ask: is a conversation open, who is in it, which step, which NPC,
is the dialogue menu up, is this the picker's game. If a feature needs a menu opened for the picker it calls
the native (or the engine's opener) as a single-player mod would; `PickerMenus` takes it from there.

### The three questions

- **What decides (sync).** `HostDialogue` (who is in it, which pick is said, when it ends), the roles (when
  a list is a step's, when the menu joins), `Menu.h` (what the menu may show and take), `PartyList` (the
  merge), `PickerMenus` (when the picker's menu may open, who may use a reference). All fast-tested today
  except the new file.
- **What does (engine).** `Code/engine/Dialogue/`: the hooks and SWF calls. It decides more than
  `engine/Copy` is allowed to: `ShowList::Hook` (the held show, the already-shown test), `BuildList::Hook`
  (ordering each character's list), `ShouldRotateToTrack`. Each already asks a `DialogueMenuPolicy` function
  for the rule, but the branching is in the hook. A complexity cap of 5 as in `Copy/.clang-tidy` would list
  most of this folder's hooks as offenders on day one.
- **How the gate keeps it.** Three checks, strongest first:
  1. *A count that must be 0* (`scripts/check_dialogue_place.py`, in `check.sh` beside
     `check_copy_flag.py`): mentions of `DialogueService`, `IDialogueBridge`, `HostDialogue`,
     `HostConversation`, `GuestDialogue`, `MenuTopicManager`, a `Dialogue*Request` / `NotifyDialogue*`
     message or the string `"Dialogue Menu"` outside `sync/dialogue`, `engine/Dialogue` and the wiring
     (`sync/game`, `core/IEngine.h`, `core/World.h`, `plugin/SkyrimEngine.cpp`, `engine/Functions`). Today 3
     (`FollowerService.cpp`); 0 after the first PR. Not a ratchet from hundreds: a wall at zero.
  2. *Layout* (`check_layout.py --strict`): a `sync/dialogue` topic with an engine half has a file of its
     name in `engine/Dialogue`.
  3. *The decide-nothing cap* on `engine/Dialogue`: weak, as it is for copies, and weaker here (above).
     Recommendation: do not add it until the hooks are thinner; an offenders list that starts with the whole
     folder teaches nothing.

  **What no check catches.** A feature that reads `NativeGuest()` and then acts as if a conversation were
  open (it cannot tell, but it can assume); a feature that listens to `MenuEvent` for a menu a line opened
  and guesses the rest (`FollowerService` did exactly this with `"ContainerMenu"`: the count would not have
  caught it without the `DialogueService` mention beside it); a new per-menu message pair in a feature's
  own folder. A type only the place can make (a `Picker` token, as `CopyActor` is) was considered and is not
  recommended: the only thing to hand it to is the routed call, which the place makes itself.

## 5. What gets simpler, and what does not

### Follower trade: simpler

Before (`HostFollowers.cpp`, `FollowerService.cpp`, `FollowerTargets.cpp`; 190 lines in all):

```cpp
// engine, host                                       // sync, host
if (s_active && aMode == 3 && targets.contains(ref))  if (cOrder.What == Command::Trade)
{   orders.push_back({ref, cause, Trade}); return; }      GrantTrade(*it, OwnerOf(cOrder.Character));
// sync, picker's game
m_trading = msg.NpcId;  m_until = now + 5s;
if (dialogue.IsMenuOpen()) dialogue.CloseMenu(); else OpenPending();
```

After (followers: nothing; the engine's sink table: one line, `Forced` being a sketched new field):

```cpp
cAdd(s_openContainer, {.Kind = Call::kPlayerMenu, .Forced = true});   // 51140, beside 50955
```

### Barter in `DialogueService`: simpler, a little

Before:

```cpp
void DialogueService::OnMenu(const MenuEvent& e) {
    if (e.Menu != "BarterMenu" || !m_pRole || !m_joined || !m_conversation) return;
    m_bartering = e.Opening;  ...  if (m_bartering) CloseMenu(); else { m_resuming = true; ShowMenu(); }
```

After: the same lines in `GuestPickerMenus`, keyed on "the menu this game opened for a routed menu call"
and not on a name. `DialogueService` keeps one question, `PickerMenus::Open()`, where it read `m_bartering`
(nine mentions). The code moves and loses its string; it does not get shorter.

### `HostFollowers`: simpler

`Update` loses the trade branch and the prune (lines 40-44, 54-60), the class its map, `GrantTrade`,
`OnTradeClosed` and its router registration. What is left reads as one thing: anchors.

### The bridge split: clearer to find, no simpler

898 lines in one file become six files of the same total. A reader looking for "why did the menu take no
pick" opens `Menu.cpp`, not a file with 16 hooks. Nothing is deleted and no hook gets thinner. Worth it only
if the same-name rule is wanted here; say no to this PR and nothing else in the plan changes.

### `SpeechService` out of `dialogue/`: clearer, no simpler

A move of five files. It makes the gate's count honest (a feature may use speech; it may not use the
conversation).

### Crime's fine, magic's `ScriptFor`, the follower orders: no change

They read the cause. That is the interface.

### What does not get simpler, because the model causes it

- `DialogueService` (582 lines): joined, opening, closing, the step, the list shown or not, the highlight,
  the picked text. Every field exists because a menu shows a list its engine did not build, for a
  conversation its game does not run.
- `DialogueBridge`'s list hooks and `DialogueMenuPolicy`: the held show, `PassesVoiceReady`, `ShownRow`,
  `RolloverHold`. The party's list on every menu.
- `HostConversation`: the conversation without its menu, `m_awaitingList`, `m_engineShowed`, the judged
  list per player.
- One conversation at a time for the whole party.

The earlier audit priced these: about 200 lines if guests judged, another 600 to 800 if each menu showed its
own list. Keeping the model keeps them, in whatever folder.

## 6. The order of work

Each PR passes `scripts/check.sh`; none needs the duo to merge. The duo scenarios that would then be worth a
run are named, for whoever batches them.

1. **Prototype: `PickerMenus` on follower trade and barter.** The 51140 sink with the forced argument;
   `PickerMenus.h` with unit tests; `HostPickerMenus`, `GuestPickerMenus`; `FollowerService`,
   `FollowerMessages.h`, the trade part of `HostFollowers` and `FollowerTargets` deleted; barter's branch
   out of `DialogueService`. Tests: `follower_flows.cpp`'s trade flow and `follower_tests.cpp`'s lock cases
   rewritten on the new rule, the barter flows unchanged and green. **For the user to read before the
   rest.** Duo afterwards: `follower-hireling`, `dialogue-guest-barter-return-accepts-choice`.
2. **The gate.** `scripts/check_dialogue_place.py` at 0, in `check.sh`, with a test as `test_copy_rules.py`.
3. **Speech out.** `sync/speech/`; includes follow.
4. **Gifts on the rule** (a feature, not a refactor): the gift menu's opener as a sink. Needs its engine
   function read first (step 0).
5. **Optional: `Code/engine/Dialogue/`.** The bridge split by topic, `MenuTopicManager` moved, the layout
   rule. A move.
6. **Optional: rename** `DialogueMenuPolicy.h` to `Menu.h`, `PartyList` split out of `HostDialogue`.

Stop after 2 and the question in the brief is answered in code: no feature mentions a shared conversation,
and a check keeps it so.

## Open questions, each with a recommendation

1. **Is the one-at-a-time lock on a follower's inventory needed?** Chests have none, and open item menus are
   rebuilt on a change (`ItemMenuWatch`). Dropping it deletes `HostPickerMenus`, the closed message and the
   5 s give-up: about 90 more lines. Not proven safe here: a follower re-equips after a trade, and two menus
   on one actor were not tried. Recommendation: keep it in PR 1 in its generic form; try two players in one
   follower on the duo once; delete it if nothing breaks.
2. **Forced argument or teammate bit on copies?** Recommendation: the argument. The bit is the right answer
   only if guests ever judge their own lists.
3. **The host's own player and the lock** (section 3, item 2). Recommendation: the host's game's own 51140
   open on a reference tells `HostPickerMenus` through the same in-process route a guest's would, so the
   lock is one rule for every player. Settle in PR 1.
4. **Should barter and training move from the Papyrus native to the engine's opener** (one hook per menu,
   mods' other natives covered)? Recommendation: no. The sink table already is that: a native is routed by
   the engine function its code reaches.
5. **A new folder name (`shareddialogue`)?** Recommendation: no. `sync/dialogue` holds nothing else once
   speech moves out; a rename is 60 include lines for no new information.
6. **The engine folder at all?** Recommendation: after PR 2, only if wanted for symmetry with copies. It
   buys navigation, not less code.

## Not read, not verified

- No game was run. Nothing here was tried in Skyrim or in the fast tests.
- `HostDialogue.cpp` beyond `OnPick`, `Leave`, `Face`; `DialogueBridge.cpp` lines 535-898 (the bridge's
  methods and SWF calls); `PartyRules.cpp` outside 95-200; `GlobalCall.cpp` beyond `IsAllowedRoutedCall`'s
  first lines; the test files (sizes and case counts only).
- Whether `Actor.OpenInventory(true)` is accepted by `IsAllowedRoutedCall` and opens mode 3 on a guest's
  copy: inferred from the native's code, not run.
- How a guest's transfer in a follower's container menu reaches the host (assumed: the inventory sync a
  looted NPC uses).
- The caller of `sub_140A67930`; the gift menu's opener; whether the host's conversation without its menu
  blocks a save.
- Why `FollowerService` closes the dialogue menu before opening the container, where barter opens first.
- The line counts of what goes and comes are estimates from the functions named, not from a trial change.
- The (c) files were classified from their matching lines, not read whole.
