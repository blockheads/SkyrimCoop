# enet peers: a rejoin's connection

Not Skyrim: enet6 v6.1.3 (`SirLynix/enet6`, the xmake package), read in its source (`src/protocol.c`, `peer.c`,
`host.c`). What a guest's game must know when it connects again right after a connection ended.

## A rejoin on the same peer took the old connection's end (2026-12-06)

A guest joining from the main menu asks for its characters on one connection; the host answers with
`NotifyCharacterChoices` and kicks it (`Server::Kick`, `enet_peer_disconnect_later`, reason 2), and the pick joins on a
new connection. The guest picked at once (one option) inside the same `Client::Update` that received the choices:

```
OfferCharacters -> Transport.Close()       old peer: disconnect_later, m_leaving
Choose -> ConnectAgain -> Connect (then ConnectByIp)
  DropLeaving: enet_peer_reset(old)        the client's host had one peer
  enet_host_connect                        the new connection gets that same peer, CONNECTING
next enet_host_service: the host's DISCONNECT for the old connection arrives
  -> "Disconnected (reason: 2)" on the new connection, in the same millisecond
```

Why enet takes it (`enet_protocol_handle_incoming_commands`, read): a datagram goes to `host->peers[peerID]` from its
header, and is dropped for another session only if `peer->outgoingPeerID < ENET_PROTOCOL_MAXIMUM_PEER_ID &&
sessionID != peer->incomingSessionID`. `enet_peer_reset` sets `outgoingPeerID` to 0xFFF, and a connecting peer keeps
it until `VERIFY_CONNECT` (`enet_protocol_handle_verify_connect`; `enet_host_connect` gives it a fresh `connectID`, which
this check does not read). So while the new connection waits for the host's answer, the session check is skipped; the address matches (the same host, the same tunnel), and
`enet_protocol_handle_disconnect` on a `CONNECTING` peer dispatches it as `ZOMBIE` with the old command's data: a
disconnect event, reason 2. The host's `DISCONNECT` is reliable and resent until it hears the guest's own, so the
window is a round trip or more. Read in the source; measured on the duo only as the timing and the reason (2 on the
new connection, in the millisecond it was made). That the datagram was the old connection's `DISCONNECT` is inferred:
no capture. A timeout or a refused `VERIFY_CONNECT` also ends a connect, but neither carries the kick's reason.

Fix: the client's host has four peers (`Client::kPeers`, `Link::Open`), and a left connection keeps its peer until its
own disconnect event (`m_leaving`, ignored by `Update`); a connect resets none. `enet_host_connect` takes the first free
peer, so a new connection is never on one an old connection's datagrams still address. Only a fourth connection while
three still leave drops the oldest (`DropLeaving`). A connect closed before its handshake is not kept: enet resets
that peer at once (`enet_peer_disconnect_later` falls through to `enet_peer_disconnect`, which resets a peer not
`CONNECTED`), so it is free and no event of it will come. Not checked yet: whether this also lets a leave's queued
record reach the host before an immediate direct rejoin (`bugs.md`, "A leave's last record").

GameTests: `MemoryLink` models a game's peers (`Open(n)`, a connection id per peer, the first free one per connect)
and a reset peer's far side's disconnect still on its way, delivered to a holder of that peer still connecting to
the same host, unless the holder's own connect comes first (`join_flows.cpp`, "A friend's pick joins on a new
connection while the host still ends the one that asked"; "A join right after a connect given up before the host
answered is its own").

## Why it failed 20 s later

The failure was reported by `JoinService::OnUpdate`'s `kConnectSeconds` (20 s) deadline, not by the disconnect. Both
duo flows leave through the session's end (`SessionService::End`, the harness's `leave_session`), which set
`m_ending`; only a `ConnectedEvent` (an accepted join) cleared it. The character-choice connection is never accepted,
so `JoinService::OnDisconnected` returned at its `IsEnding()` guard and the join waited out its deadline, reporting
"unreachable" (and a host's refusal the same way). Now a new join clears a finished end (`SessionService::JoinStarts`
from `JoinService::Join`). Not at the end's finish: `ReturnToMainMenu` (papyrus `Game.QuitToMainMenu`, 55490) fades,
and its `FadeThenMainMenuCallback::Run` (55646) hook calls `QuitToMainMenu` again later, which must still find the end
finished, or it runs it again and clears a kick's or the host's leaving reason (`session_exit_flows.cpp`, kicked and
host left, now run that callback). GameTests: "A join after leaving through the session's end fails at once when its
connection ends".

## A long frame cost the poses after it (2026-12-23)

enet drops unreliable packets while it thinks the link is congested (`enet_peer_throttle`): each acknowledgement whose
round trip exceeds the last five seconds' by twice their variance takes 2 of 32 off the share that is sent. The game
answers once a frame, so the messages sent during one long frame are all answered late and take the share to zero.

- `native-mounts` `20261223-083131`: a frame of 464 ms, then up to 1.4 s with hardly a movement sample either way. Those
  that came were not late. The horse's copy stood 276 units behind and leapt.
- `UnitTests "A long frame costs no pose sent after it"`: 3 of the next 60 poses arrived.

`EnetLink` sets `packetThrottleDeceleration` to 0 once connected. Steam's games use the same link through a tunnel.
