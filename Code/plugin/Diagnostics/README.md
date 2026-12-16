# Diagnostic reports

`/bug` writes each game's note, snapshot, log and message history under
`Documents/My Games/Skyrim Special Edition/SkyrimCoop/reports`. Only the
host can attach a save. Its newest ordinary save must have this world's
WRLD in the matching SKSE file.

**The shared folder holds up to 16 distinct save attachments.** A report can
reuse an identical pair even at the limit. If the folder is full or the
writer cannot safely check or store the pair, the report still works. The
note, chat result and the next export containing that note explain the
omission. The clipboard still gets just the zip path.

To make room, export what you need, then move old attachment folders out of
`SkyrimCoop/reports/saves`. Keep both files together. Earlier reports may
share them. The mod never prunes reports, crash logs, zips or save copies.
The limit applies to attached saves only. Each pair can contain up to
256 MiB of game data and 256 MiB of SKSE data. All sixteen attachments
together can therefore occupy up to 8 GiB, before filesystem overhead.

## How two games share the folder

- The writer checks at most 4,096 entries in the game save folder and 64
  entries in the attachment store. Older pair directories, old flat `.ess`
  files and incomplete reservations count towards the limit.
- A writer claims the first free numbered directory by creating it
  exclusively. If two writers race for the same slot, the loser can still
  write its small report. An interrupted writer leaves the slot occupied.
- Both files share a name derived from the SHA-256 digests of their exact
  bytes. Reuse checks both files byte for byte. `save.txt` names the relative
  `.ess` path. The matching `.skse` differs only in its extension.
- `/export` includes each referenced pair once, even if it predates the
  previous export. A reference must match a file found inside the store.
  Each configured game instance has its own export timestamp. A crash
  bundle needs no save slot.
