# A queued delete can name a copy omitted from the save

Steam 1.7.104, RVAs from `0x140000000`. [Copy retirement](copy-lifecycle.md) calls
`ObjectReference.Delete` (56154). For a nonpersistent target, `+0xA45484` calls
`QueuePostRenderCall` (53955). The copy's `kRefPermanentlyDeleted` bit suppresses its
change form (19527). The other confirmed actor test, `Character::CanRespawn`
(37730, `+0x6A0E69`), returns false for that bit. The VM saves the queued handle independently.

## Reproduce offline

From the checkout holding the archived `native-save` run, with Python and `lz4` installed, run

```sh
python3 scripts/re/deletion_queue.py build/coop-test/runs/20261212-084343-duo/transfer-check/*.ess
```

The first transfer and the ordinary save have four empty queues on both sides.
After the host reload, `host-SkyrimCoop0f935adb7b7582f0.ess` and
`guest-SkyrimCoop6898a773d7a7de14.ess` have identical decompressed bodies (7,581,374 bytes).
In both, Papyrus global 1001 at payload offset `0x593255` holds
`01 00 00 00  05  00 00 00 00  80 08 3C`. Queue four has one DeleteFunctor at
`0x593259`, stack 0, RefID `80 08 3C`. It decodes to the host's guest copy `FF00083C`
in `native-save.log`. Its change form is absent. The chicken `FF000840` has an ACHR.

## Why loading fails

- 54041 saves four counted queues through 54067. The last two are the post-render
  pair at VM `+0x88F8` and `+0x8900`. `DeleteFunctor::SaveImpl` (56117) writes type 5 and
  the stack through 53418, then a three-byte RefID through 53831. The latter uses
  handle lookup 12332. A deleted flag alone does not establish that the handle is gone.
- 54049 loads queue four at `+0x9E5AE7` via 54068 and 53419. `DeleteFunctor::LoadImpl`
  (56118) calls 53832. A decoded zero is accepted. A nonzero target missing from
  `LookupFormByID` at `+0x9D1BC7` returns false at `+0x9D1C0C`.
- That failure skips the SKSE hook at `+0x9E5B3B`, sets the corrupt flag at
  `+0x9E59C0` and reaches the message box in 54018 at `+0x9E1C7A`. This is the
  disassembled path. The guest log shows the party read only on the first load.

## Guarded reload

On `5ce4e29ec`, `20261212-201928-duo` passed both host reloads with the guest in
the inn. The old actor handles retired. Running the same reader on
`transfer-check/*.ess` reported four empty queues for all nine files, including
the two private captures. [The live record](../../design/testing.md#session-checks-at-final-integration)
separates the player copies from their private bases. A registered base by itself
does not identify a pending delete.

## Limits

The reader uses `save_diff` and locates the queues by the single observed v6 string
list (count 1, length 8, `cwscript`) read by 54051. This is a heuristic. It supports
empty queues and type 5 entries only. Exit 1 flags a missing created target, 2 means
inconclusive and takes precedence, and 0 means no such signal. A file check cannot
prove live form lookup, copy ownership or loadability. A frame delay gives no guarantee
of completion either. 53929 can skip processing at `+0x9D85A6` and 54069 checks its
time budget at `+0x9E7FF8`.
