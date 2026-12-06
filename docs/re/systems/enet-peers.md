# enet peers: a rejoin's connection

Not Skyrim: enet6 v6.1.3 (`SirLynix/enet6`, the xmake package), read in its source (`src/protocol.c`, `peer.c`,
`host.c`). What a guest's game must know when it connects again right after a connection ended.

## A rejoin on the same peer took the old connection's end (2026-12-06)

A guest joining from the main menu asks for its characters on one connection; the host answers with
`NotifyCharacterChoices` and kicks it (`Server::Kick`, `enet_peer_disconnect_later`, reason 2), and the pick joins on a
new connection. The guest picked at once (one option) inside the same `Client::Update` that received the choices:

```
OfferCharacters -> Transport.Close()       old peer: disconnect_later, m_leaving
Choose -> ConnectAgain -> ConnectByIp
  DropLeaving: enet_peer_reset(old)        the client's host had one peer
  enet_host_connect                        the new connection gets that same peer, CONNECTING
next enet_host_service: the host's DISCONNECT for the old connection arrives
  -> "Disconnected (reason: 2)" on the new connection, in the same millisecond
```

Why enet takes it (`enet_protocol_handle_incoming_commands`, read): a datagram goes to `host->peers[peerID]` from its
header, and is dropped for another session only if `peer->outgoingPeerID < ENET_PROTOCOL_MAXIMUM_PEER_ID &&
sessionID != peer->incomingSessionID`. `enet_peer_reset` sets `outgoingPeerID` to 0xFFF and `connectID` to 0, and a
connecting peer keeps them until `VERIFY_CONNECT` (`enet_protocol_handle_verify_connect`). So while the new connection
waits for the host's answer, the session check is skipped; the address matches (the same host, the same tunnel), and
`enet_protocol_handle_disconnect` on a `CONNECTING` peer dispatches it as `ZOMBIE` with the old command's data: a
disconnect event, reason 2. The host's `DISCONNECT` is reliable and resent until it hears the guest's own, so the
window is a round trip or more. A connecting guest can be ended by nothing else: the host knows a connection only
after it is verified.

Fix: the client's host has two peers (`Client`, `Link::Open(2)`), and a connect no longer resets the leaving one
(`DropLeaving` only when another connection leaves, or the client goes). `enet_host_connect` takes the first free
peer, so the new connection is on the other one; the old connection's datagrams carry the old peer's id and end that
one (its disconnect event, which `Update` ignores for `m_leaving`). Not checked yet: whether this also lets a leave's queued
record reach the host before an immediate direct rejoin (`bugs.md`, "A leave's last record").

GameTests: `MemoryLink` models a game's peers (`Open(n)`, a connection id per peer, the first free one per connect)
and a reset peer's far side's disconnect still on its way, delivered to a still-connecting holder of that peer
(`join_flows.cpp`, "A friend's pick joins on a new connection while the host still ends the one that asked").

## Why it failed 20 s later

The failure was reported by `JoinService::OnUpdate`'s `kConnectSeconds` (20 s) deadline, not by the disconnect. Both
duo flows leave through the session's end (`SessionService::End`, the harness's `leave_session`), which set
`m_ending`; only a `ConnectedEvent` (an accepted join) cleared it. The character-choice connection is never accepted,
so `JoinService::OnDisconnected` returned at its `IsEnding()` guard and the join waited out its deadline, reporting
"unreachable" (and a host's refusal the same way). Now the end clears once it has finished (`SessionService::Finish`).
GameTests: "A join after leaving through the session's end fails at once when its connection ends".
