# Reading harness controls

The native [command table](../../Code/harness/TestHarness/CommandUse.h) labels the route a request
attempted. For example, a successful `store` can reply
`{"ok":true,"queued":true,"harness":{"route":"fixture","staging":true}}`.
Keep checking the original result and the resulting game state. A refusal can follow a partial
change, and queueing a move says nothing about whether the host accepted it.

| Route | Staging | Meaning |
| --- | --- | --- |
| `input` | false | Device or button input, including steering and scheduled submission. This describes the input path. It cannot certify a human press or successful delivery. |
| `observation` | false | A read, result poll or observation control such as resetting a trace. |
| `fixture` | true | Direct setup or cleanup. `store` posts to the holder inbox or calls `RemoveItem` directly. Neither exercises the container menu, 51141 or its transfer checks. |
| `engine` | true | A shortcut into an action such as `activate`, `dialogue_pick` or a mutating Papyrus call. It can exercise real downstream gameplay while skipping the initiating input. |
| `console` | true | An arbitrary console line. Count even apparent queries conservatively because a line can run a batch. |
| `control` | true | Session or process control, such as `join_world` or reload. |
| `unclassified` | absent | Unknown request. Python also reports missing metadata and lost replies here. |

Mixed commands follow the request. For example, `trainings` reads, while `trainings` with
`set: 0` stages. `crime` with `lock_check` can report a crime. Papyrus `player_action` sets
the action's origin and cannot turn a direct call into input. Scheduled result polls count as
observations. Python returns the original input label on the delivered result.

Each shortcut prints a `[staging]` line. The runner saves `controls` in flow history, failure
evidence, soak results and playthrough steps. A failure snapshot precedes runner restoration.
The full flow includes cleanup. Counts describe RPC attempts from both games. File controls
(`boot.txt`, `session.txt`, and `console.txt` for the vanilla stand-in) record `written` separately from any game reply.
The recorded tool transcript includes nested calls in each top-level entry. Exported comments
flag staging, unclassified calls and setup carried over from before recording. These annotations
leave playback and verdicts unchanged.
