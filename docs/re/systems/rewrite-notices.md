# Script notices and guest placements on Steam 1.7.104

## Messages

[Scripted screens](rewrite-scenes.md) records the formatting and callback sites. At 104651
the adapter checks the function table in the executable before reading the native callback
at +0x50. An external table or callback continues through the original native on this game.
An old routed-call packet has no executor or reply stack in this path.

For Message.Show (55255) the MESG box flag selects between the two sinks. A private modal
keeps its native callback. Host questions use the formatted text and offered button positions
at 442726. The viewer can dismiss its menu. Only the chooser answers the VM.
Debug.MessageBox (55376) has no latent answer.

A guest's own messages stay on its game under [each player's own R8](../../requirements/party/each-players-own.md).
DeliverScript excludes guest world events. A direct guest query with no deed or story
ancestry has no authority to speak for the party. Both Message.Show and Debug.Notification
(55377) run locally in that case, without waiting for a network reply. This changes the old
test's unowned guest HUD relay. Setup and body effects also keep their native presentation.

Only the host supplies the party's story notice under [the party's R10](../../requirements/party/the-partys.md).
A guest stack restored from the host's save with no identifiable owner, or one carrying an
explicit story cause, cannot repeat it. The host captures the formatted HUD text at 52933
inside 55255 or reads the original Debug.Notification argument. The existing screen-change
stream presents that text once per game.

## Placement and return

[Read-only journal](../journal/1.7.104/rewrite-notices.tsv) and [earlier findings](summons.md).
Both natives receive VM, stack id and the origin reference.

* PlaceAtMe (56203, 0x140a46de0) takes a base form, a 32-bit count and two byte flags for
  persistence and initial disable. The function resolves the created handle at 0x140a470b3,
  checks initial disable at 0x140a470c5 and returns the last reference at 0x140a47153.
* PlaceActorAtMe (56204, 0x140a47180) takes a TESNPC, a 32-bit level modifier and a zone.
  It sets the level modifier at 0x140a47220, sets the base at 0x140a4724c, passes the
  character to 13723 at 0x140a47301 and returns it at 0x140a4732b. It does not wait for
  actor discovery.

The guest waits on its own stack before posting. Only personal calls at PlayerRef are
forwarded. The host resolves that player's current ready copy and calls the corresponding
native once with the host VM and stack id zero. The host keeps the local form and handle
until the same allocation appears in the actor census or the existing object creation path.
An actor answer includes the created NPC subject and life. An object answer includes its
host birth. The guest waits for its own ready registration or matching object twin before
binding the returned variable. No borrowed pointer survives a call.

The five-second wait uses the session frame clock. Refusal, expiry and departure resume
with None. On VM replacement, pending work is discarded. Stack retirement invalidates
the local ticket. The final native return rechecks the running and latent entries against
the saved VM and stack instance under the VM lock, as for [message boxes](rewrite-scenes.md).
A failed local spawn has no handle to wake it. Guests can retry that registration at
250 ms, then 1 s and 2 s intervals, always rechecking for an existing copy before spawning.
This never issues a second placement on the host. Placed references wake on attachment.

For a single ordinary temporary static the same ticket can disable the returned object.
The guest checks its exact VM, stack and local form. The host checks the sender, character,
ticket, object birth and original handle. A timeout can reach the host before or after the
birth report. Either order retires a known marker. The two ends remember up to 32 returned
markers per guest. A delayed disable in an unrelated stack is outside this contract.

The supported placement set is NPCs and the bases handled by WorldRefs::Placeable.
The default encounter zone is required. Count is bounded to 1–16, the level modifier
to 0–4 and outstanding calls to 32 per guest. The host rejects temporary bases.
A guest can request such a placement at its own character. The host cannot attest which
script originated the request.

The reads above establish the native call shapes. Live checks still need a guest effect
placing a slow-loading NPC, a hidden XMarker with its own guest form, leaving while
waiting and a mod showing startup, modal and HUD messages.
