# Party maps on Steam 1.7.104

[Read journal](../journal/1.7.104/rewrite-maps.tsv) from the read-only Steam database. Addresses below use image
base 0x140000000. This supersedes the hook and handle details in [map-markers](map-markers.md) for the rewrite.
The [CommonLibSSE-NG marker](https://raw.githubusercontent.com/CharmedBaryon/CommonLibSSE-NG/main/include/RE/E/ExtraMapMarker.h)
and [discovery event](https://raw.githubusercontent.com/CharmedBaryon/CommonLibSSE-NG/main/include/RE/L/LocationDiscovery.h)
help identify the data. The call sites and offsets below come from this executable.

## Discovered sites

* 40750 at 0x1407607F0 resolves a reference through 17201 at 0x14076092D, checks the world and distance and calls
  20219 at 0x140760966. 12952 and 12954 test bits 0 and 1 of the marker data byte at +0x10. Calls to 12953 at
  0x1407609F0 and 12955 at 0x1407609FA set visibility and fast travel. The next instructions load EDX with
  0x80000000 at 0x140760A02 and call [rax+0x50] at 0x140760A0A. The REFR slot at 0x141827810 points to
  TESForm::AddChange, 14607 at 0x1401E5650. The HUD and location event follow at 0x140760A24 and 0x140760A4D.
  The event supplies data and a world name without the stable placed reference ID.
* AddToMap (56146) changes visibility at 0x140A44DB8, marks the reference at 0x140A44DC8 and can still set fast
  travel at 0x140A44DDD. EnableFastTravel (56159) changes travel at 0x140A4575C and marks at 0x140A4578B.
  The existing reference callbacks therefore retain just a form number. The serial frame coalesces IDs and
  re-reads both bits via 20219 after the write. Other users of CHANGE_REFR_EXTRA_GAME_ONLY without marker data
  are ignored. No test of the caller is needed, so a wrapper around AddChange is harmless.
* A guest can share a full reveal, including a plugin or console tmm 1 reveal. This is a flags check, without
  a proximity proof. Only the host shares a grey site, hides one or disables travel. The host checks the
  current player life and resolves a real placed marker before ordering the edit. Playback sets only the two bits
  and marks the reference with a scoped echo guard. It leaves the discovery event and notification to the
  discovering game. A subsequent trip uses the local Skyrim handle and existing TravelGate, including guest
  admission. The map adds no travel detour or parallel motion stream.
* The save carries the original sites. A late joiner receives the current pin and up to 128 touched sites in
  one reliable NotifyMapChange, then further pages as needed. These are distinct placed IDs since world open,
  including changes while the save was in flight. Loading starts a fresh set.

## One custom marker

* The guarded E8s are 53114+0x11C (0x14099EB6C to 40535) and 53128+0x51 (0x14099F7E1 to 40536). 53114 resolves
  the marker again at 0x14099EBCD, so an accepted pick runs immediately. 40536 also runs on reset and destruction.
  Only the menu's Remove It passes the second site. Direct playback bypasses both sites.
* 40535 at 0x14074CC30 uses the player's handle at +0x934, moves the temporary reference and selects the
  persistent cell via 20528 at 0x140310820 (world +0x88). It reads the form type at 0x14074CD17 without a null
  guard. Replay requires a live worldspace with a persistent cell and bounded finite coordinates. 40536 at
  0x14074CD90 clears the handle at 0x14074CDF0. The original engine accepts a cell too. The world map pick
  supplies a worldspace, the only destination accepted from a peer.
* Solo calls pass through. A bound inactive or fallen input cannot move the native pin. Loss of control after
  a pick queues restoration on the same world's next active frame. Refusal by the host, including an unknown
  world, sends the picker the current pin or an explicit clear in order with accepted edits.

## Player displays and cost

* 53101 either invokes CreateMarkers at 0x14099C0FA or calls RefreshMarkers (53111) at 0x14099C105.
  After the latter, the adapter projects onto the active camera, adjusting child worlds via 20496. Indoors it
  resolves the location through 18905 or the local player's current location and follows parent locations to a
  worldLocMarker. An interior lacking a resolvable exterior anchor has no world pin. Directions and local pins
  require matching spaces. The layer is noninteractive and independent of quest markers.
* 51668 sizes the compass array at 0x14093867C and fills four values per marker from 0x14093869E. The guarded
  E8 at 0x1409386D8 (51668+0x128) invokes SetCompassMarkers through 82256. The player icon frame at
  0x1432566B0, read at 0x140938647, is the third entry of the six-frame table 406118 at 0x1432566A8 loaded
  by 51669. Append bearing, scale, frame and opacity immediately before the native upload. The next native
  resize retires the slots. The harness reads the last successful slot range directly from the adapter.
* Cost scales with party size. Reuse the existing presented controller or latest motion for the matching life.
  Cache cell spaces and projected world points, reproject for camera movement, skip identical movie writes
  and rebuild labels only on a layer or roster change. Withdrawal drops the worker view. A removed player
  leaves no marker on the next draw. No game references or GFx objects are retained across draws.
* A missing layer, linkage symbol or geometry disables that layer until MapMenu reopens. A failed compass
  upload disables appends until the HUD reopens. Each menu logs once per failed open. The existing LiveMenus
  stack callback resets the guard. map_status exposes cumulative map_failures and compass_failures.

## Live checks still required

Run party-compass-markers, party-world-map-markers and map-marker-reaches-everyone on stock and with SkyUI's
map.swf. Check panning, both map modes, a moving partner, a corpse, closing and reopening, leaving and a host
reload with the map open. Check the player frame against the native HUD slots and the two failure counters.
With incompatible assets verify one warning per affected menu opening and that the other layer still draws.
Walk a guest into a previously grey site and confirm the other player can select it for a trip. Verify a host
script disabling travel and a refused pin on an already open map. Native menu repaint timing, HUD clipping
and the exterior anchors of modded locations need live observation.

Deferred outside Steam 1.7.104 are MapPickCall, MapClearCall and CompassCall. Their guarded swaps stay off
without verified offsets. Discovery uses no version-specific return address.

## Removing the shared pin between placements

The map's removal callback (53128 +0x51) calls 40536. A direct harness call to 40536
bypasses the party hook at that call site. Clearing both games that way leaves the
host's last confirmed pin intact. In the 2026-12-17 07:39:39 run, both players picked
exactly (17224.771484375, -47227.8984375, 27.8515625) in world 60. HostMap suppressed
the second pick as unchanged. At 08:57:49 the picks differed by 0.0078125 on Y and
both arrived. Between placements the host now removes the guest's pin on the map
and the guest checks that it disappeared before the host places the next pin.
