# Playtesting: reporting bugs

When something goes wrong, press **Enter** and type:

```
/bug what happened
```

Every player's game saves its recent log, network messages and view of each character.
The host also tries to attach the newest ordinary save and matching co-save for this world.
If it can't, the report still works and the chat explains what was left out. Include your own
notes and an F12 screenshot if something looks wrong.

The reports folder holds up to 16 distinct save attachments. If it fills up, export the
reports you need first, then move old attachment folders out of `SkyrimCoop/reports/saves`.
Keep each pair together. Several reports can share one save.

At the end of the session, press **Enter** and type:

```
/export
```

The chat shows where the zip went, and the path is copied to your clipboard. Send that zip (each player sends
their own).

**After a crash or a freeze:** start the game again. A zip with the crash is made at start in
`Documents/My Games/Skyrim Special Edition/SkyrimCoop/`; send the newest `SkyrimCoop-*.zip` there.

On Linux (Proton) that folder is in the game's prefix:
`~/.steam/steam/steamapps/compatdata/489830/pfx/drive_c/users/steamuser/Documents/My Games/Skyrim Special Edition/SkyrimCoop/`.

For a quick performance reading, type **`/perf`** in the chat. It shows frame and co-op update times, working
memory, network message traffic, connection round trips/loss, the largest message types, and the last world join's
transfer and loading times. Local in-process messages are excluded from network traffic. Message byte counts are
before transport compression; reports also include ENet datagram totals, which include retransmissions but exclude
Steam's tunnel framing. If a join or gameplay slows down, use `/bug` immediately so every game's report captures it.
