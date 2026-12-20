# Scripted screens on Steam 1.7.104

[Read-only IDA journal](../journal/1.7.104/rewrite-scenes.tsv). These are static reads. See also
[script dispatch](rewrite-scripts.md) for callback and stack ownership.

## One formatted question

* At NativeFunctionBase::Call (104651) a latent call has the VM wait before Run. Use the existing
  invocation's cause. Identify a Skyrim callback by its vtable in the executable, then its function
  at +0x50 in the same image and its Address Library id.
* Message.Show (55255) formats the body on that stack. For a HUD message it calls 52933 at
  0x140a19d78 and returns -1 to the VM at 0x140a19da7. For a modal message it evaluates the
  button conditions, preserving a failed row as a single space. It supplies OK for no rows.
  At 0x140a19c6c it constructs ScriptMessageBoxCallback (vtable 217737, stack id +0x10,
  VM +0x18). At 0x140a19cc3 it calls 442726 with the body, **address** of the callback
  pointer, offset 0, type 25, depth 4 and a BSTArray of 16-byte BSStrings. Its own reference
  is released at 0x140a19cdc. Intercepting this call leaves one latent stack. Debug.MessageBox
  (55376, calls 52269) and Debug.Notification (55377) have no waiting stack.
* 442726 checks UI availability and suppression, returns a byte and calls 52271 on success.
  The constructor at 0x140963f40 copies the text and labels and holds a strong callback
  at +0x40 (intrusive count at callback +8). The relay can discard the borrowed strings on
  return. The UI callback only writes its local answer. The main loop handles delivery and
  checks the original VM stack number, identity and latent state before returning the result.
* ReturnFromLatent (104807, 0x1414b4840) takes the recursive lock at VM +0x9318 before
  looking up the stack in both the running (+0x9320) and latent (+0x9350) tables. Its
  helper at 0x1414c9f60 uses CalculateCRC32_32 (68220, 0x140ce2570) on the 32-bit id
  masked to capacity minus one. An occupied 24-byte entry has a non-null next pointer
  at +0x10. The chain ends at the table sentinel.
* In 104807 the lock at 0x1414b4884 **already spans the whole return**. Each successful
  lookup pins the stack (increment at 0x1414c9fe7). The VM removes the latent entry
  at 0x1414b48e9, handles the frame objects, assigns the result and calls ProcessReturn
  (104854) at 0x1414b4a1a. That can unlock the callee, try the caller's object lock
  (0x1414bafe0) and suspend the stack (0x1414bb004). Both stack releases, including
  possible destruction, precede unlocking at 0x1414b4b81–0x1414b4ba7. Error logging
  also runs inside the original critical section.
* Our comparison enters that same recursive lock one level earlier. Between acquisitions
  there are just two table reads and pointer comparisons. Hashing precedes the lock.
  The scene queue is drained before entry and updated after return. This introduces no
  distinct lock order on this vanilla path. It does **not** establish a global lock order
  for the VM or third-party replacements of slot 0x2b. Holding our own reference across
  an unlock would protect memory but could let a reused number name another stack at
  the native lookup. Check both entries under lock against the captured instance and
  let Skyrim own the pins. A refused formatted question also uses this comparison
  when returning no selection to the caller of 55255. The check cannot distinguish reuse of both address and id
  before entry. Replacement discards outstanding questions without returning into a new VM.
* 52271 queues under lock 406365 in array 406362. SelectOption (0x140962f50) pins the
  last entry's callback, removes the entry via 52284, clears the menu's showing byte at +0x30
  and uses the button offset at +0x4c. 52284 takes the recursive lock and destroys the entry
  even on lookup failure. Dismiss only by exact callback with the lock held across removal.
  ProcessMessage (52280) handles show 1 and hide 3. ShowNextMessage at 0x140963530 checks
  the showing byte. SelectOption reads the front without locking. Dismissal therefore also
  depends on the [between-frame UI boundary](lockpicking.md). Check concurrent presses,
  unrelated queued boxes and teardown live.

## Who answers and when

Only the host can withhold a native box. A guest's personal VM keeps its original callback.
If a game cannot open the question, it retries while the question is current. If Skyrim removes
the chooser's menu without a valid button the same question reopens. Only an offered button
from that chooser can travel as an answer. A viewer who missed the menu gets the text and
answer together. A message with no configured buttons already has Skyrim's default OK by the
time 442726 runs. A malformed list with no selectable row is refused before a relay can start.

A departing chooser, a deed whose player is already gone, or a session ending with the VM
still running has no remaining person authorised to decide. Return the no-result value -1
used by the HUD path of 55255. Never guess a button from its number or translated label.
For the standing stone fixture (MESG 00016869, Cancel 1 in `story-box-host-answers`), the
`Show() == 0` acceptance check fails just as on Cancel. A script that uses a consequential
catch-all else will take it. There is no universal Papyrus cancel index. This trade-off avoids
both selecting an offered action and leaving a latent stack orphaned in a continuing solo game.
On destructive replacement discard the old wait without touching the new VM.

## Playback

The host also withholds recognised effects at 104651 and consumes its own ordered screen
changes. The host and every guest apply the same union of held controls. A picked INFO's
screen belongs to the party. Its trade or training menu still belongs to the picker through
normal script dispatch. A deed without an INFO keeps its own screen.

* DisablePlayerControls and EnablePlayerControls (55454/55455) call 68545 with movement
  and jump 0x401, fighting 0x40, looking 2, sneaking 0x80 and main menus 0x100. They also
  reset input handlers, write a camera lock byte at PlayerControls +0x4c + index, call
  42345 for activation and set the journal lock at 0x143258ec4. Only slots 0 and 1 are read
  by 42342. Read activation through 55568 and the journal through 55569. Never index the
  native array directly with a script or peer value.
* PlayerCharacter::SaveGame calls 68548 at 0x14074d8f9 and writes both ControlMap
  words (+0x120 enabled, +0x124 stored). LoadGame calls 68549 at 0x14074f414 to
  restore them verbatim. A joining guest loaded 0xfffffabe before scene playback
  (movement and jump, fighting, main menus off). Activation was still on. The take
  and release had the same holder, but replay took only activation (0x4000).
  Keep the ControlMap bits host playback actually took with the visitor's fresh
  save. After replaying the current holds, the guest adopts the still-disabled
  bits and returns any whose last holder let go during the transfer. A pre-existing
  Skyrim lock never enters that mask.
* Game.SetCameraTarget (55575), ForceFirstPerson (55564), ForceThirdPerson (55565) and
  SetPlayerAIDriven (55577) use the existing engine calls. 40586 sets bit 3 at player
  +0xbea. It dereferences the movement controller, and on release the process at +0xf8.
* FadeOutGame (55456) takes direction, colour, delay and duration. ShakeCamera (55494)
  uses the local player position for a null origin at [0x140a25550](../journal/1.7.104/agent-suite-one.tsv).
  Only the host broadcasts a quest shake in `Scenes::Submit`. To check delivery in the other
  direction, wait for a fresh guest chat line on the host. `Session::Send` orders that line
  with the guest's earlier reliable requests.
  ShakeController (55495), SetHudCartMode (55498), TriggerScreenBlood (55584) and PlayBink
  (55488) use local devices. PlayBink passes the name and four flags to the movie player.
* MusicType.Add/Remove (55273/55274), ImageSpaceModifier.Apply/ApplyCrossFade/Remove/
  RemoveCrossFade (55936/55937/55939/55949) and help messages (55256/55272) take local
  forms or strings. PopTo (55938) stops the old modifier before triggering its successor.
  Resolve plugin forms with [CommonLib's form types](https://github.com/CharmedBaryon/CommonLibSSE-NG/blob/main/include/RE/F/FormTypes.h)
  and the session's common load order. No VM arguments or pointers cross the wire.

### Removing an image by form

Steam 1.7.104, [December 17 reads](../journal/1.7.104/agent-suite-one.tsv). The monks'
quest fragment calls `LoopFX.PopTo(OutroFX, fimodstrength)`. At `0x140a3a55c` PopTo
(`55938`) stops the loop and tail-calls Trigger with the supplied strength. If neither
weight is positive, Apply (`18567`, `0x1402a3681`) never sets the start time. Remove
(`55939`) passes the form alone to `18573`, which removes the first matching instance.

Measured in QASmoke with the vanilla stand-in and SkyrimCoop absent. Applying `EF95F`
at frame 22 and switching to `EF961` with strength zero at frame 226 left one outro
with start −10001 at frame 430. Remove on the outro form at frame 634 left none,
confirmed at frame 836. In co-op the same form stayed in both games after cleanup.
A direct native call has no previous Papyrus frame, so its caller handle names the
form instead of the quest. For that Remove, use the first matching image hold in the
same audience. A script with a caller frame releases only its own hold.

### A guest arriving during an image modifier

Steam 1.7.104, [reads on 2026-12-13](../journal/1.7.104/rewrite-scenes.tsv).
A dragon's absorb can finish without a script calling Remove. A FadeToBlackHold can
outlive the same script. Skyrim keeps the active instances in TES at +0x108. For an
ordinary Apply, the last matching instance gives the current playback position.

* 55936 tail-calls 18570 with the form, strength and no target. The constructor 18565
  writes the form at +0x28 and the initial start at +0x20. 18570 appends the instance,
  drops its temporary reference and returns its address in RAX. Verify the new pointer
  is on the list before touching it.
* 18567 initializes a start at or below −10001 seconds using the float clock 400912.
  18566 compares age strictly greater than duration, and only for animated forms. The
  [form data](https://github.com/alandtse/CommonLibSSE-NG/blob/main/include/RE/T/TESImageSpaceModifier.h)
  has the animated flag at +0x20 and duration at +0x24.
* 36587 advances the effect clock and 18651 normalizes age by duration.
  35656 writes the strength, age, flags and form for eligible images. 35657 calls
  18570 and restores the start and flags. An image may already exist when a guest
  loads the host's save. Cross-fades also retain their own pointers.
* The constructor writes strength at +0x14. At 0x1402a3681 the per-frame Apply
  (18567) reads it and a second weight at +0x38 before passing the form on.
  The [CommonLib layout](https://github.com/alandtse/CommonLibSSE-NG/blob/main/include/RE/I/ImageSpaceModifierInstance.h)
  agrees. If the host removes a hold and applies a weaker one during transfer,
  update strength on the latest ordinary instance when resuming. Leave the other
  weight and cross-fade instances alone.
* On another image call or a join, the host checks party holds that reached playback.
  An Apply in this same frame can still be waiting. Drop missing and finished holds.
  A snapshot carries the elapsed seconds, including zero for a held fade. The guest
  resumes a saved instance if present or starts one otherwise. A script can remove
  an image that was loaded before the session had any holders. Local playback
  forgets finished images before comparing holds or cleaning up on exit.
  The two cross-fade flag bits belong to the separate Blend path.
* 18573 removes every instance of the matching form. On a match, the branch at
  0x1402a3eef returns to the same list slot to inspect the successor. Only a
  mismatch advances the iterator. This corrects the earlier "first instance"
  interpretation. Wait for the last holder before removing. Two holds of the
  same form share the age of the newest instance.
* Each [visitor](../../../Code/sync/join/Visits.h) remembers the ordinary images
  present at capture. For a reused file, [Storage](../../../Code/plugin/Play/Storage.cpp)
  takes the list on the successful main-thread return of 442580. This is after
  35657 and before waiting for the loading menu to close. An effect can end in
  that wait. The observation cannot reconstruct a removal inside 442580 itself.
  Exclude forms with flag 1, which 35656 skips. At admission
  compare the captured forms with the host's current list and any new calls still
  waiting to play. Send a final Remove for each captured form that ended during
  transfer or belongs only to the host player. A shared hold wins if both used
  the same form. A guest's unrelated load effects are outside this comparison.
  A timed image with no recorded holder, such as one loaded before hosting,
  continues at its saved age on the guest and ends later by the transfer time.

For the harness check, [ScreenStatus](../../../Code/harness/TestHarness/Play/ScreenStatus.cpp)
copies form IDs and strengths at `TESLoadGameEvent` during the
[main-thread load](save-game.md#loading). The command that reads this copy runs in
[Poll](../../../Code/harness/TestHarness/TestHarness.cpp) on the main frame. The
[offline check](../../../scripts/coop_harness/checks/images.py) first requires a
new load and the earlier strength on the guest. Only then can sustained agreement at
the replacement strength demonstrate a change to the restored effect.

The [main-loop intercept](../../../Code/hooks/Intercepts/Frames.cpp) runs the list read
and playback before 36564 releases the next [frame's jobs](lock-order.md#orders-the-frame-keeps-apart).
This is true of both OnlineFrame and the harness session. The [VM callback](../../../Code/adapters/Scripts/NativeCalls.cpp)
at 104651 posts the recognized Apply, PopTo and Remove arguments and returns without
running the originals. List access stays off the VM job. Neither the 18570 append nor
the 36587 pass provides a general list lock. This assumes other plugins respect the
engine's frame boundary.

The [smoke cases](../../../Code/tests/games/scene_flows.cpp) check arrival during and
after playback, a simultaneous held fade and a new absorb by another script. The
[rule cases](../../../Code/tests/unit/scenes/screen_tests.cpp) include the last key.
The [archived observations](../../../scripts/coop_harness/test_native_images.py) use
the installed Skyrim.esm DNAM records. FadeToBlackImod (000F756D) runs for three
seconds. FadeToBlackHoldImod (000F756E) stays until Remove. TG05SequenceImod
(000613A4) runs for 165 seconds. The packet describes the host's age at sampling
and does not compensate for time in flight. Once the host sends the first save chunk,
the check replaces the held fade at strength 0.1 with the same form at 0.25.
Waiting and Transfer must be the only entry notices when the replacement appears
on the host. Ready comes afterwards. Both games should show one matching instance
of each active form. The counts alone cannot identify an instance across loads.

### A story stages the local player

Steam 1.7.104. The [reads](../journal/1.7.104/rewrite-scenes.tsv) cover Actor.PlayIdle
(54732 and 55105) and ObjectReference.MoveTo (56199 and 56101). The dispatch at 104651
classifies the actual Skyrim callback and the player reference in self, or argument zero
for Debug.SendAnimationEvent (55380, see [animation reads](../journal/1.7.104/agent-player-anim-event.tsv)).
An NPC call continues normally. On a party call the host runs the native on its own
player even if the script held another player's copy. Only peers receive the event.
A guest's private action is directed to that life alone. For a guest MoveTo,
the caller holds the mover's reference through the synchronous 56199 call
that builds the job. The job resolves the mover again when it runs.

* 54732 passes the actor, idle and a null target to 55105. A live process and a valid
  idle are required. The host's actual bool is returned and only successful party
  idles are relayed. For a private remote idle there is no synchronous result from
  that game. The VM receives true once this world's inbox accepts the request.
  An invalid idle or a closed inbox returns false. The receiver calls
  54732 with its own VM, player and plugin idle. Graph events use the player's graph
  holder with the supplied name. These inputs have no replay on join.
* 56199 constructs a 64-byte MoveToFunctor. The mover and marker handles are at
  +10 and +14 hex, the translation and rotation offsets at +18 and +24, and
  match-rotation at +30. The next byte is zero for this callback. 53955 posts it.
  Only slot 1 equal to 56101 and the matching stack can carry the call's cause.
  56101 resolves both references, adds the offsets and calls 56626. For a guest deed
  we use that marker and the live mover registration, return None and leave the copy
  in place. The host asks the current guest life to move. Its regular 40438 slot
  leads if it leaves the area, and a local displacement stays personal. An absolute
  private job, a stale mover or a missing marker increments the corresponding
  `game.script_moves` counter. There is no synthetic VM result on a remote game.
* A party MoveTo runs the original on the host. A changed native slot without a door
  or map marker gets ordinary Travel ordering, including the leader's actual landing
  (40744). A story also takes everyone within a room. Setup alone keeps a local slot.
  An immediate or unchanged slot supplies no second move.
* A guest may still be loading a vision when the return trip arrives. Travel keeps
  both legs and their corrections in order. No frame budget runs during a load.
  A superseding door keeps its usual priority. If the settled destination cannot
  be queued, the receiving game logs and counts a recall request. Only the matching
  guest, life and outstanding trip or deed can trigger the host's join recall.
  The script queue, dialogue and control release never wait for that trip.

## Who owns a scene walk on Steam 1.7.104

A forced greeting can cast a visiting player's copy on the host. For that actor 37247
must read the host scene, even if the visitor reports no scene. On guests the same
query on a copy reads the reported scene. The report applied to a copy is tracked
separately from the host's native answer. No copy starts a second scene.

The walk comes only from the host player's live scene and package. A guest waits for
the matching life's motion cell because a newly spawned copy can still be standing at
the guest. Indoors the cells must match. Outdoors there is no wall at a 4096-unit
grid boundary. Another cell qualifies while Movement finds the host's exact cell
and position on the guest's attached grid in the same worldspace. Both place
reads use Movement's `CellKey`, including worldspace and signed grid coordinates
for a generated cell. No cell is loaded to play a walk.

The walk also waits through travel, death, a fall, a mounted or paired action,
an interactive menu, and an unrelated AI hold or running package. A blocked player can take
the current walk once safe. A finished walk has no replay. A script's own request
for AI control can outlast the package.

The frame [tries the menu stack lock](rewrite-time.md#who-owns-the-menu-stack)
once. A busy job defers starting or changing a package. On a successful read we
yield to a menu using a menu input context, modal, item, application, cursor or
pause flags. Include the cursor update flag because a gamepad can clear the cursor
bit (82310). This also covers interactive dialogue. Persistent overlays stay up.
This assumes a personal menu still advertises input after co-op removes its pause
flags. A custom movie with no such flags is invisible to this check. The walk
never dismisses a menu.

* 40586 at RVA 7559f0 calls the movement controller at +60 or +68 hex. On release
  it reads the running package through the player process, handles camera type 37,
  then clears bit 3 of the byte at +bea. It leaves the slot occupied. Both the
  controller and process must exist. A failed live control change retries.
* 38959 at RVA 6e0420 takes the slot lock when the package changes. The call at
  6e049e to 6e0e60 releases the previous package. It also ends and clears the old
  package data, target and procedure state before testing the successor at 6e050c.
  Passing null therefore ends a walk without installing a replacement. At scene
  end or leave we release our driven layer, then clear only our own slot with
  matching process, form, data identity and start-time bits. We never dereference
  saved addresses. These identities assume no complete same-frame reuse of all
  four values between main-loop observations. A world replacement invalidates them.
  As with other control releases, a departing player needs its controller and
  process still present for 40586. A missing controller cannot be operated on.

Which scenes walk the player (read from the game's data with `scripts/re/dialogue_census.py`'s reader on
2026-12-20, Skyrim.esm, Update and the three DLCs; not an IDA read). Only two scenes have a package action on a
player alias: `MQ101Scene4` (the cart ride) and `RelationshipMarriageWeddingSceneView` (74791), whose alias 14
runs `MarriageWeddingPlayerTraveltoAltarPackage` (FF7F0) from phase 2 to phase 9. No scene of The Way of the Voice
(MQ105) has the player among its actors, and its stage 270 fragment only calls `Game.DisablePlayerControls`, so
`setstage MQ105 270` casts nobody (the old staging of `greybeards-scene-casts-party`, which never passed).
The wedding quest (7404E) starts the scene from its stage 10 fragment; the scene sets stage 20 when the player is
when its phase 1 completes (a `GetDistance` condition of 1000 units; `SetPlayerAIDriven`, controls taken) and stage 30 at the vows (`SetPlayerAIDriven(false)`).
Measured in the temple (`20261220-111212`, a probe): the host's player read scene 74791 at once, both players ran
FF7F0 from 14 s (host to (-1469, 216), guest to (-1425, 209), from (-1334, 258)), and both read no package from
63 s, with the scene still on the host's player for the priest's forced greeting.

The harness population reply counts changes to a known life's package on the
reporting side (`package_changes`). The subset where all other actor fields match
is `package_only`. Take deltas around a market walk. Initial sightings and life
replacements do not count.

## A copy leaving furniture on Steam 1.7.104

[The crosshair measurements](dialogue.md#the-crosshair-on-a-seated-actor-17104-2026-11-08)
found 18 keyframed bodies on Lucan in the world at his counter and none in the
world once he left. 40063 detaches graph physics, then keyframes and adds bodies
on layer 33. 39912 normally takes them out again, resets the ragdoll and uses
38087 to attach the graphs to the cell's world. We assume stepping when a standing
owner has no bodies in the world. If it retains a biped (for example with
`bAddBipedWhenKeyframed`), we also sample its layer 8 or 33 and graph stepping.
This does not infer other mod-specific standing layers.

[KnockExplosion and KillImpl](physics.md#a-lying-ragdolls-layer-and-group-read-in-ida-on-17104-and-in-skyrimesm-2026-11-21)
set layer 32. A knocked or dead copy drops the furniture link. If the seat detached
its physics world, 38087 gives that world back without resetting the falling
ragdoll. The fall owns motion and collision. EndKnockState, GetUpEndHandler or
ClearDeathState returns the biped to layer 8. Once the native knock state clears,
a living worker applies the latest owner pose. A corpse never gets a standing
keyframe from this path. A mount or kill move can hold the body until it releases it.

[The furniture link](furniture-graphs.md) uses the copy registration, model and graph,
its controller, the resolved furniture identity and root, and the requested pose.
An unchanged seat does no body, filter or graph work. This assumes a late furniture
graph accompanies a model change. Reuse of the identical furniture root and handle
between samples can escape detection. A changed worker graph can share its previous
manager's dependent list. On live removal 63366 runs with the dependent pinned.
After a world replacement the frame thread drops the pin in `ActorCopies::Clear`
when the entries are erased. That runs from the main loop's between-frame service
(`Plugin.cpp`, `Online::Frame`, `Game::ClearCopies`). No worker snapshot owns the
dependent and no old-world manager is looked up through a new registration.
