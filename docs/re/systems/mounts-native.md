# Native seat lifetime on Steam 1.7.104

These are RVAs from image base `0x140000000`. See [mounts](mounts.md) for the measured approach and
[passenger graph lifetime](player-mount.md) for the deletion crash. The observations below come from
reading the executable. The new adapter still needs a live check.

## Getting a link

| ID | RVA | Observation |
| --- | --- | --- |
| 19649 → 12075 | `2E6710` → `173AA0` | Pass an empty interaction pointer. The getter retains a non-null result at +08. Rider handle is +14 and target is +10. |
| 37864 | `6A77C0` | Normal activation can start or dismount. A horse another player rides needs a separate boarding request. |
| 37905, 39669 | `6ABE40`, `716FB0` | The low-process path can attach and return false. A high-process approach can call 37905 repeatedly before 41540 attaches. |
| 41532 → 41540 | `78CF30` → `78D720` | Installing a different interaction can detach the previous one. Resuming the same interaction keeps the original serial. |
| 38699 → 38704 → 41530 | `6D3050` → `6D34A0` → `78CA60` | Quick seating can revisit 41540. Capture the link before the quick call and inspect it again afterwards. |
| 37792, 41709, 41710 | `6A51B0`, `796940`, `7969F0` | The movement controller pointer is at Actor +150. Disable and enable update the controller's +1C5 player control flag. Use the functions to change control. |

## Seating and retirement

| ID | RVA | Observation |
| --- | --- | --- |
| 40353, 40356 | `73CF80`, `73D300` | OnSeated can call 40358 directly or queue work through `788650`. Update can reach 40358 later. |
| 40358 | `73D5E0` | Calls 20312 for controller setup. At `73D8B2` the graph attach takes the interaction's channel array at +20. The byte at +18 is written at `73D8B7` even if binding failed. |
| 20312 → 20319 | `304E80` → `305550` | One or both rider roots can get a controller. Keep each successful return with the root that received it. |
| 63365 → 63381 | `BC0E70` → `BC1C10` | Horse graph manager takes the rider as a dependent. Locks the horse at +A8 then the rider at +A0. |
| 41539 | `78D610` | Calls vfunc +48, clears extra interactions including the horse's single slot, then invalidates the handles. Capture identity before calling through. |
| 40354 | `73D090` | Function entry. `73D190` is inside cleanup. Calls `304FD0` for controller removal. With the flag clear and both managers available it calls 63367. It can release the channel array without unbinding the original pair. |
| 70521, 70517 | `EEB7A0`, `EEB3A0` | The helper finds a sync controller on each rider 3D and removes it. NiObjectNET +18 heads the list, NiTimeController +40 links the next. Remove only the retained controller still on its original root. |
| 63367 | `BC0FC0` | The search at `BC2BB0` compares dependent manager pointers with the low bit masked. Detach takes the same lock order as attach. |
| 63358, 42767 | `BC0680`, `7C6A10` | Graph update polls channels at `BC0743` under the rider's +A0 lock. ActorSpeedChannel can read a raw horse pointer. |
| 20318 | `305230` | The controller update uses the saddle node at +58 and handles at +48 and +4C. |

`Riding` retains both actor references through each installation. It captures the actual managers, copy
channels, roots and controllers during 40358. This permits retiring a partial installation or an old 3D
after the actor's current graph changes. A horse's single slot cannot enumerate passengers.

The reader count covers executing 40358, 63358 and 20318 calls across all seats. It may delay cleanup for
an unrelated actor. It cannot see a queued job before it enters a hook. Retire on the frame thread at the
engine's between-frame boundary, keep the callbacks installed through the drain and finish mount shutdown
before clearing copies. Verify queued seating, 3D replacement, driver deletion with two passengers and
detach during a quick mount on the live build.
