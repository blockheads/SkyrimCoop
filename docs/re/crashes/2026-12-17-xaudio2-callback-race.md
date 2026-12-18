# 2026-12-17: guest crash in XAudio2_7 seconds after launch (Wine bug, not ours)

**Symptom.** Twice on 2026-12-17 a guest died 4 to 7 s after its launch, with no SkyrimCoop frame on the stack:

- 10:13:04, party-save: `XAudio2_7.dll+186FA`, uptime 7281 ms. Log: `build/crash-evidence/crash-2026-12-17-10-13-04.log` in suite-two's worktree.
- 19:39:02, journey-first-session: `XAudio2_7.dll+18789`, uptime 4019 ms. Log: `build/coop-test/pair-2/runs/20261217-193753-journey-first-session/guest-crash-2026-12-17-19-39-02.log`.

Both crash on the same instruction and with the same registers:

```text
Unhandled exception "EXCEPTION_ACCESS_VIOLATION" at XAudio2_7.dll+0018789  mov rcx, [rdx+rax*8]
Access Violation: Tried to read memory at 0x000000000000
RAX 0x0   RDX 0x0   RBX 0x0
[0] XAudio2_7+18789  XA2ECB_OnProcessingPassStart   (10:13: +186FA XA2ECB_OnProcessingPassEnd)
[1] XAudio2_7+E3A6   FAudio_INTERNAL_GenerateOutput
[2] XAudio2_7+12852  FAudio_INTERNAL_UpdateEngine
[3] XAudio2_7+C09C   FAudio_FillAudioClientBuffer
[4] XAudio2_7+A7F0   FAudio_AudioClientThread
```

**Verdict.** A race in Wine's builtin `xaudio2_7.dll` (FAudio), which Skyrim's start-up order opens. Our plugin is
not involved. Every Proton on the machine has the same race: 9.0, 10.0-105 (the prefixes' build), Hotfix and
Experimental 11.0-20261209. Proton 7 was not read. Nothing is changed for it yet. Whether to install Microsoft's
XAudio2_7 in the test prefixes or to accept the bug is the user's decision.

## Mechanism

Frame names come from the builtin DLL's own symbols (`llvm-objdump -d`). Both prefixes load the same file, Proton
10.0's `lib/wine/x86_64-windows/xaudio2_7.dll`, a "Wine builtin DLL" built on FAudio.

1. `BSXAudio2Audio::Init` (67952) creates the engine, then calls `IXAudio2::CreateMasteringVoice` (vtable +0x50) at
   `0x140cd72c4`. In Wine this starts FAudio's audio client thread, which runs one mixing pass every device period.
2. It then creates the reverb submix voice and, last, calls `IXAudio2::RegisterForCallbacks(off_1420CC7D0)`
   (vtable +0x30) at `0x140cd7439`. By then the mixer is already running.
3. Wine's `IXAudio2Impl_RegisterForCallbacks` (`0x180017ce0`) takes the engine's critical section (+0x8). If no
   free slot is found, it stores the new count before it allocates the array:

   ```text
   180017da3  lea   edx, [rax+1]
   180017db4  mov   [rsi+0x124], eax        ; ncbs = n + 1
   180017dba  call  realloc                 ; cbs still the old array (NULL for the first callback)
   180017dc3  mov   [rsi+0x128], rax        ; cbs = new array
   180017dca  mov   [rax+rdi], rbx          ; cbs[n] = callback
   ```

4. The mixer's `XA2ECB_OnProcessingPassStart` / `OnProcessingPassEnd` get the engine's `FAudioEngineCallback`,
   registered at engine+0x48 (`0x18001c229`). They walk `cbs` without that lock: `[rsi+0xdc]` is the engine's
   `ncbs` (+0x124) and `[rsi+0xe0]` its `cbs` (+0x128).

   ```text
   180018758  mov   eax, [rsi+0xdc]         ; ncbs
   180018762  jne   ...
   18001877f  mov   rdx, [rsi+0xe0]         ; cbs
   180018789  mov   rcx, [rdx+rax*8]        ; cbs[i]: NULL array, i = 0
   ```

A pass that lands between `0x180017db4` and `0x180017dc3`, that is during the 8-byte realloc of the first
registration, reads `cbs[0]` through a NULL array. That gives exactly RDX = 0 and RAX = 0 in both logs.

## What makes it likelier

The race needs the game thread to be preempted inside that malloc while a mixing pass runs. Load at launch (two pairs
starting four games, memory pressure) makes that likelier. At 19:39 pair 1 was probably launching too: its runs ended
at 19:38:17 and 19:40:49. There is no vmstat for either moment. Both crashes are in guests. Both games of a pair run as the pair's
own user and play to ALSA's null device (`runtime.py`, `null_alsa_config`), so host and guest have the same audio
setup and no device is shared. With two crashes, the guest-only pattern may be chance.

## What was done (the user's decision, 2026-12-17)

The test prefixes run Microsoft's XAudio2_7 (`docs/design/testing.md`, Native XAudio). Players are still exposed:
Proton gives them Wine's builtin, with this race. Reporting it to Wine or Proton is left to the user.

- Source: Microsoft's DirectX June 2010 redistributable, fetched once into `build/third_party/directx-jun2010/`.
  - Its SHA-256 (`DIRECTX_REDIST_SHA256`) is of the file Microsoft serves today, re-signed with SHA-256
    Authenticode (Microsoft Code Signing PCA 2011, timestamp 2021-02-18).
  - winetricks 20250102's `helper_directx_Jun2010` pins 8746ee1a…0c0d, a mirror's copy signed before that, so it
    cannot match.
  - The DLL inside is the same either way: `xaudio2_7.dll` 9.29 (DXSDK_JUN10.100602-0421, x64, from
    `Jun2010_XAudio_x64.cab`), Microsoft-signed 2010-06-02, SHA-256 `XAUDIO_SHA256` (f8636ccc…4314).
- `prepare_prefix` puts it in `system32` unless that file already has the hash, runs `regsvr32` as winetricks'
  `xact_x64` does, and `game_env` sets `xaudio2_7=n`. `COOP_BUILTIN_XAUDIO=1` keeps the builtin. A failed download
  stops the launch and names the URL.
- Seen on pair 2 (22:40):
  - Both games map the prefix's `system32\xaudio2_7.dll`; the builtin would map Proton's `lib/wine` copy, as
    `x3daudio1_7.dll` still does.
  - No `FAudio_AudioCli` thread, the builtin's mixer thread from the 19:39 kernel line. Wine's `audio_client_ti`
    and Skyrim's `LibAudioUpdate` threads run.
  - `dialogue-guest-leaves-mid-line` passes, with the host's Lucan and the guest's copy each starting both voice
    files twice. A voice line never starts without working audio.
  - The first launch spends about 4 s a game on the install and `regsvr32`; later launches skip it.
- 40 launches on pair 2 (2026-12-18, `guest-joins-elsewhere` ×20, fresh boots): no crash log and no audio-thread
  crash. 19 passed. One failed on a queued console line during a lock-order inversion in AI package code, not audio.
  The bug was about 1 in 500 launches, so this shows only no harm.
- Start-up time unchanged: launch to the player in the world, 5 boots each interleaved, median 14.8 s with the
  builtin (`COOP_BUILTIN_XAUDIO=1`) and 14.1 s native.

## Options considered

- Microsoft's XAudio2_7 in the test prefixes (chosen).
- Accept it as a Wine bug. Reporting it to Wine or Proton is the user's to send.
- Staggering the launches only makes the race rarer, so it is not a fix.

In IDA: `BSXAudio2Audio::Init` is named, and both calls carry comments.
