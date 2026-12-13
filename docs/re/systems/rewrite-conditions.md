# Who answers a world condition

Steam 1.7.104, read in IDA on 2026-12-12. [Read journal](../journal/1.7.104/rewrite-conditions.tsv).
The addresses below are VAs. The record observations are offline. No live verdict was measured in this lane.

## Where the answer belongs

- The simple entry 29888 at `1404A6E20` builds parameters from two references. Its callers include crafting,
  perks, magic, idles and the stats menu. World callers pass their own parameters to 29889 at `1404A6E70`,
  which jumps to 29895 at `1404A6E75`. Both entries share this walk. The adapter marks the parameters of
  29889 on this thread. A nested personal list retains its own meaning.
- Package eligibility 29619 sets the actor at `14049DA1C` and tests the package's list at +60 hex at
  `14049DA8A`. The quest visitor 32430 starts with the singleton in both roles at `1405371FF`, sets
  the event at `140537208` and tests the quest's list at `14053721F`. Event construction 32330 widens
  both handles and integers at `1405328D7–1405328FA`. Only a registered type 0 field can identify a
  character. A unique player handle gives the direct context. Multiple different players need an explicit
  doer from the sender. This lane consumes events already in the host game.
- The walk installs quest, event and package context at `1404A701E–1404A7069`, calls 29924 at
  `1404A707F` and handles OR at `1404A7104–1404A715F`. Item 29924 resolves swapped, fixed, alias,
  event and package operands. An omitted first reference can use the target at `1404A8183–1404A818A`.
  It calls the condition function at `1404A81CA` with subject, two arguments and a double output.
  The pointer is at `14207EAD0 + 50h * function`. The global or constant and the comparison follow,
  including 29891 at `1404A820C`. Returning one raw reading here preserves negation and the original walk.

| CTDA | Native operation |
| --- | --- |
| 1, 639 | 21405 and 21406. For a party distance use 19823 with world checking enabled. Incomparable places yield FLT_MAX at `1402F4167`. 21405 can otherwise skip this check for a persistent reference. 639's second operand is a threshold. |
| 27 | 21422 tests the singleton at `140330CEB` and calls 40520 at `140330D00`. The NPC branch at `140330D26` tests another actor. Only a player viewer needs camera reports. |
| 32, 67, 230, 310 | 21476 uses the first reference. 21474 and 21475 can use the second reference instead of the subject. |
| 300, 325, 359, 360, 444, 445, 562 | 21577, 21709, 21652, 21654, 21653, 21402, 21649 test interior, package location, location, alias, list, zone and keyword. |
| 603, 604 | Both reach 21801. The alias has been resolved at `14033ABE1`. |
| 45, 375, 376, 403, 459 | 21433 asks for detection at `140331638` using the two actors. Stealth owns the calculation. Bounty reads 21705, 21706, 21703 and relationship rank 21679 retain the shared player. |

Explicit dialogue and script contexts take precedence. The spell path keeps the victim as subject and
caster as target. Fixed PlayerRef and implicit PC reads follow the caster. See [conditions](conditions.md).
World timers can ask the party even when GetPlayer already returned a copy. Personal timers remain local.
A Papyrus getter returning one location, cell or world can only return a single form. A matching place
named in the caller's arguments takes precedence, then proximity to its reference. This cannot recover
an arbitrary later comparison with a property. Boolean CTDA place predicates aggregate independently.

## Sight and resumption

53829 sends the singleton to 40520 at `1409D1A0E`. The camera frustum test is at `14074BCE5`.
54698 and 53830 reject non-actor targets for ordinary NPCs. A guest viewer uses its own game even for
a marker. The host samples its own camera synchronously. It sends a reliable NotifyCheckSight for each
other eligible viewer on demand and accepts RequestReportSight only for the current world, authenticated
owner, life, target and outstanding ticket. Actor targets use a life, placed objects a plugin form.
An unregistered temporary target has no portable identity and can only be tested locally.

A single yes settles the question. A negative condition requires a no from every eligible viewer.
A missing target counts as a no when the viewer reports it, including an unloaded placed cell or
missing actor copy. A marker needs no mesh. The host excludes a guest until its first location and
while joining, travelling, recalled or returning. A pending travel vote leaves cameras available.

Each waiting Papyrus stack gets one second from the first host frame that can ask the camera.
The same frame dates a fresh read for renewal. A pause before a new call consumes none of its
wait. A pause after dispatch counts toward the deadline. On expiry the host resumes that call
once with false and releases the save boundary. The deadline leaves the shared camera result alone.
Until the first answer, the condition stays unknown in either direction. During renewal the last
confirmed answer stands until the guest reports a change or the watch ends. The
[game cases](../../../Code/tests/games/spatial_flows.cpp) delay both replies beyond the deadline.

The pending call retains the VM, stack number and stack address. On the same VM, `ReturnToStack` checks
both running and latent entries under [104807's lock](rewrite-scenes.md#one-formatted-question).
Exit answers false. World replacement drops the wait, including a post racing shutdown.

The reliable ticket is now a subscription. Guests sample locally every 100 ms and send only the first
answer and changes. After three seconds of continued demand the host renews the same ticket. The
guest samples again even if nothing changed. An ordered reply that took longer than three seconds
still applies while that watch is active. A new player life, departure or expiry ends the watch.
The guest reads the life assigned earlier in the same batch even before the VM view catches up.
A finished VM call stays finished.
Both sides retire an unrenewed ticket at four seconds, measured from the send or first sample
respectively. The reliable channel preserves order within a ticket. The leaf lock covers lookup,
stack retirement and outgoing work only. VM access, camera reads and transport happen outside it.

For two guests and thirty steadily requested targets the old 10 Hz exchange could send 600 checks and
600 reports per second. With stable visibility the new cadence is 60 initial checks and replies, then
20 of each per second on average, plus actual changes. These are message counts from the schedule.
An isolated request now costs at most 40 guest samples when renewals stop. Enable the harness
command `actor_timings` and take the difference of the population's `actor_calls.sight` calls and ns
over the interval to measure guest work in Dispatch::See. No Whiterun packet capture or solo profile of 29889, 29924 or the command detours was run.

54037 polls the registration at VM+720 hex. It calls 53829 at `1409E39D7`, sends an edge at
`1409E3A4A` and writes state at `1409E3A62`. Unknown repeats the last state. On the first unknown the
adapter temporarily matches the no-edge state on this one slot, stops this poll using the camera-work
flag and restores never-polled on return. A known first loss can still fire.

29889 tests Active before marking a walk and does no list pre-scan. A waiting item holds that walk
false, including any later OR alternatives. The next natural walk rechecks distance, location and the
other conditions from scratch. I scanned the five masters below for CTDA 27 and GetRandomPercent
(77, see [dev commands](dev-commands.md)) anywhere in the same winning PACK, QUST or SCEN record.
No record contained both. A mod combining them could reroll on a later walk.

One-shot engine conditions are synchronous. For a quest start event, dialogue choice or perk
application, the host cannot replay the caller once the event or choice has passed. A cold
guest camera therefore cannot make that first walk pass, even for a negative test. A subsequent
event or reopened menu can use a fresh answer. A host camera that already satisfies the query
still wins immediately. The repeatable phase and registration paths below have their own retry
points. This restriction applies specifically to player camera tests, not guest position checks.

24126 calls phase start 24304 at `1403A7A6C`. A false return with no pending
fragment would skip the phase at `1403A7B23`. A deferred start returns true to keep the phase selected.
24305 already holds an unfinished phase when its end list fails at `1403ADECA`. A caller that never
revisits a list, such as a one-shot quest rejection, cannot in general be resumed by this mechanism.
A standalone item has no list continuation. This code does not start quests, send stages or replace a package scheduler.

## Record and live checks

Using `scripts/re/dialogue_census.py` Plugins with DEFAULT_PLUGINS, walk the winning PACK, QUST and
SCEN records and unpack 32-byte CTDAs as `<B3xfHHIIIIi`. The five installed masters contain respectively
106, 207 and 363 distance items and 5, 21 and 7 sight items, counting all operands. Examples include
WICraftItem03 (0009BB27, global threshold), CWSiegeDefenderStartingScene (00106E33, alias 23, OR),
MQ105BorriTeachScene (0002F7AF, NPC seeing PlayerRef, negated), and the two HearthFires name-calling
scenes (0301652D/E, PlayerRef seeing aliases 0 and 14). The latter four items are the explicit
player-camera scene checks. No CTDA 27 appeared in the scanned MGEF, SPEL, ENCH or INFO records.

Register `party_conditions.run` for two fresh Riverwood games. The harness command `package_condition`
takes the host NPC's form as `actor`. It checks the installed WIAdditem03Say (0010FE01) list shape,
runs it through 29889 and tests the inverse on a local copy. With just the guest inside 750, near must
pass and far fail. With both outside, the results reverse. This demonstrates package condition
eligibility only. It does not install the package or prove a quest advanced.
