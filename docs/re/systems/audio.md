# Audio (`BSAudioManager` / `BSXAudio2Audio` / `XAudio2_7`)

Engine audio pipeline, listener/emitter math, and XAudio2 hazard points. Read in IDA on **1.7.104** (`1kgk`), with matching function names and sizes verified in **1.6.1170** (`ib18`: `BSXAudio2Audio::Init` `67952`, `BSXAudio2GameSound::UpdateEmitterPosition` `68005`, `BSXAudio2AudioListener::SetPosition` `67992`).

## Architecture (read in IDA)

1. **Initialization (`BSXAudio2Audio::Init`, `67952`)**:
   - Loads `XAudio2_7.dll`, creates `IXAudio2` (`+0x50`) and `IXAudio2MasteringVoice` (`+0x58`, sample rate clamped to `20000..48000` Hz) using `IXAudio2::GetDeviceDetails` (`+0x20`, `0x42C` bytes), calls `X3DAudioInitialize(63, ..., +0x60)`, and allocates `BSXAudio2AudioListener` (`+0x10`, `67990`).
   - Sets global `g_x3dAudioListener` (`410150`) to `listener + 0x40` (`X3DAUDIO_LISTENER`) and `BSXAudio2GameSound::audioImplementation` (`410149`) to `this`.
   - Creates the reverb XAPO submix voice `g_reverbSubmixVoice` (`410140`) and registers `IXAudio2EngineCallback` (`off_1420CC7D0`).
     It registers the callback after `CreateMasteringVoice` has started the mixer. Under Wine's builtin XAudio2_7 that opens a race ([guest crash at launch](../crashes/2026-12-17-xaudio2-callback-race.md)).
   - Shutdown (`BSXAudio2Audio::Shutdown`, `67953`): calls `IXAudio2::StopEngine`, destroys monitor/mastering voices, unregisters callbacks, releases `IXAudio2`, and frees `XAudio2_7.dll`.

2. **Audio thread loop (`BSAudioManagerThread::Run`, `67746`)**:
   - Loops: `BSAudioManager::ProcessMessages` (`67725`) → `Sleep(0)` → `BSAudioManager::UpdateActiveSounds` (`67727`) → `Sleep(sleepMs)`.
   - `ProcessMessages` (`67725`) swaps `BSAudioManager`'s double-buffered `messageQueues` (`+0x08`/`+0x10`) under its spinlock and drains `BSSoundMessage` entries through the 51-case dispatcher `BSAudioManager::DispatchMessage` (`67726`).
   - `UpdateActiveSounds` (`67727`) ticks `activeSounds` (`0x18`-byte `BSSoundHashEntry` stride, `BSXAudio2GameSound::Update` `68006` → `BSGameSound::Update` `67887`), reaps finished sounds back to the pool, calls `BSAudioManager::UpdateMovingSounds` (`67707`), and calls `IXAudio2::CommitChanges`.
   - `UpdateMovingSounds` (`67707`) iterates `movingSounds` (`BSAudioManager+0x88`): if the target `NiAVObject` is null, it fades the sound out (`4000`, `1000`, `26`); otherwise it passes `NiAVObject::world.translate` (`+0xA0` as float[3]) to `BSXAudio2GameSound::SetEmitterPositionImpl` (`68007`) (or queues `SOUND_MSG::SetPosition` `19`).

3. **Game-thread listener updates (`PlayerCharacter::UpdateCameraSignal`, `40449`)**:
   - At the end of `PlayerCharacter::Update`, reads listener position from `PlayerCamera` (`50785`) and `NiCamera` orientation columns from `gWorldRootNode+0x128`, then queues `SOUND_MSG::SetListenerPosition` (`40`, via `BSAudioManager::SetListenerPosition` `67708`) and `SetListenerFrontOrientation`/`SetListenerTopOrientation` (`41`/`42`, via `BSAudioManager::SetListenerRotation` `67709`).
   - `DispatchMessage` (`67726`) forwards those to `BSXAudio2AudioListener::SetPosition` (`67992`) and `BSXAudio2AudioListener::SetOrientation` (`67993`).

4. **Voice lifecycle & 3D spatialization**:
   - `BSAudioManager::GetSoundHandle` (`67666`) allocates a `BSXAudio2GameSound` (`67947`, increments `g_xaudio2SoundCount` `410147`) and queues `SOUND_MSG::LoadForPlayback` (`25`, incrementing `g_audioLoadTaskCount` `410105` when async-loaded).
   - `BSXAudio2GameSound::Prepare` (`68003`) allocates `dspSettings.pMatrixCoefficients` and calls `BSXAudio2Audio::CreateSourceVoice` (`67955`, `MaxFrequencyRatio = 2.0f`, routed to `masteringVoice` + `g_reverbSubmixVoice`).
   - `BSXAudio2GameSound::UpdateEmitterPosition` (`68005`) calls `X3DAudioCalculate` with flags `0x3D` (`MATRIX | LPF_DIRECT | LPF_REVERB | REVERB | DOPPLER`) and writes the resulting `dspSettings` matrix, `outputModel->GetReverbSend()` (`+0x40`) `* ReverbLevel`, and `2.0f * sinf(LPFDirectCoefficient * 0.52359879f)` directly to the `IXAudio2SourceVoice`.

## Engine Hazards Observed in IDA

These unvalidated paths can feed `NaN`/`Inf` or invalid DSP values into XAudio2 (which in XAudio2_7 / FAudio can latch voice filters and the reverb XAPO, muting the mastering stream and downstream Windows/PipeWire endpoints):

1. **Unvalidated `X3DAudioCalculate` outputs (`68005`)**: `pMatrixCoefficients`, `ReverbLevel`, and `LPFDirectCoefficient` are passed straight to `SetOutputMatrix` and `SetOutputFilterParameters` with no `std::isfinite` or range checks. Bad listener orientation (zero/collinear/`NaN`), non-finite emitter/ragdoll position (`movingSounds` `67707`), or `maxDist == 0` in `SetDistanceRange` (`68009`, dividing by `maxDist`) yields `NaN`.
2. **Uninitialized `X3DAUDIO_LISTENER::Velocity` & same-tick div-by-zero (`67990`, `67992`)**: `BSXAudio2AudioListener::ctor` (`67990`) does not zero `X3DAUDIO_LISTENER` (`+0x40..+0x70`), and `SetVelocity` (`67994`) has no callers in `SkyrimSE.exe`, leaving `Velocity` (`+0x64`) uninitialized while Doppler (`0x20`) is requested in `68005`. `SetPosition` (`67992`) computes `dist * (1.0f / (float)(int)(1000 * (TickCount - lastTick)))`, dividing by zero when two updates occur in the same `GetTickCount()` millisecond.
3. **Unclamped frequency ratio (`67890`, `68011`)**: `BSGameSound::ComputeFrequencyRatio` (`67890`) multiplies `(frequency * 0.01f +- variance) * category->GetCategoryFrequency()` and `DoApplyFrequency` (`68011`) passes it to `SetFrequencyRatio` without clamping to `(0, 2.0f]`.
4. **Unlocked Reverb XAPO interpolation (`67958`, `67944`, `67988`)**: `ApplyReverbType` (`67958`) writes target reverb globals and tick bounds without synchronization while `OnProcessingPassEnd` (`67944`, running on the XAudio2 audio thread) interpolates them and passes them to `ConvertReverbParams` (`67988`, which calls `log10f(DecayHFRatio)` without a `> 0` check and casts `ReverbDelay` without a `>= 0` clamp) → `SetEffectParameters`.
5. **Silent critical errors (`67946`)**: `BSXAudio2EngineCallback::OnCriticalError` (`67946`) is a `nullsub`, so XAudio2 engine/device errors are never logged or recovered.

## Address Library IDs

| ID | 1.7.104 RVA | Name | Role |
|---|---|---|---|
| `67652` | `0xcca610` | `BSAudioManager::GetSingleton` | Singleton accessor |
| `67653` | `0xcca620` | `BSAudioManager::QPlatformInstance` | `BSXAudio2Audio*` (`g_audioPlatform`) |
| `67666` | `0xccb320` | `BSAudioManager::GetSoundHandle` | Sound handle creation |
| `67668` | `0xccb540` | `BSAudioManager::KillAll` | Stop/flush all sounds |
| `67707` | `0xcccb80` | `BSAudioManager::UpdateMovingSounds` | Sync `movingSounds` `NiAVObject` positions |
| `67708` | `0xccce50` | `BSAudioManager::SetListenerPosition` | Queue listener pos msg (`40`) |
| `67709` | `0xcccea0` | `BSAudioManager::SetListenerRotation` | Queue listener orient msgs (`41`, `42`) |
| `67717` | `0xccd1a0` | `BSAudioManager::ComposeMessage` | Enqueue `BSSoundMessage` |
| `67725` | `0xccdab0` | `BSAudioManager::ProcessMessages` | Swap & drain message queues |
| `67726` | `0xccdc90` | `BSAudioManager::DispatchMessage` | 51-case `SOUND_MSG` dispatcher |
| `67727` | `0xccf5a0` | `BSAudioManager::UpdateActiveSounds` | Tick active sounds & `CommitChanges` |
| `67731` | `0xccfe00` | `BSAudioManager::AllocMessage` | `BSSoundMessage` pool allocator |
| `67746` | `0xcd1030` | `BSAudioManagerThread::Run` | Audio thread main loop |
| `67873` | `0xcd5410` | `BSGameSound::ComputeLinearVolume` | Linear gain calculation |
| `67886` | `0xcd5ab0` | `BSGameSound::SetVolume` | Clamp volume & apply |
| `67887` | `0xcd5af0` | `BSGameSound::Update` | Distance decay & callbacks |
| `67890` | `0xcd5cc0` | `BSGameSound::ComputeFrequencyRatio` | Pitch/frequency ratio calc |
| `67944` | `0xcd6c50` | `BSXAudio2EngineCallback::OnProcessingPassEnd` | XAudio2 reverb interpolation |
| `67946` | `0xcd6ef0` | `BSXAudio2EngineCallback::OnCriticalError` | No-op critical error callback |
| `67947` | `0xcd6f00` | `BSXAudio2Audio::GetGameSound` | Allocate `BSXAudio2GameSound` |
| `67948` | `0xcd6fb0` | `BSXAudio2Audio::ReleaseGameSound` | Destroy `BSXAudio2GameSound` |
| `67952` | `0xcd7090` | `BSXAudio2Audio::Init` | XAudio2_7 / X3DAudio init |
| `67953` | `0xcd7470` | `BSXAudio2Audio::Shutdown` | XAudio2 teardown |
| `67955` | `0xcd7630` | `BSXAudio2Audio::CreateSourceVoice` | Create `IXAudio2SourceVoice` |
| `67958` | `0xcd7bb0` | `BSXAudio2Audio::ApplyReverbType` | Start reverb transition |
| `67988` | `0xcd89f0` | `BSXAudio2Audio::ConvertReverbParams` | Fill `XAUDIO2FX_REVERB_PARAMETERS` |
| `67990` | `0xcd8b90` | `BSXAudio2AudioListener::ctor` | Listener constructor |
| `67992` | `0xcd8c90` | `BSXAudio2AudioListener::SetPosition` | Set pos & compute speed |
| `67993` | `0xcd8d40` | `BSXAudio2AudioListener::SetOrientation` | Set orientFront/orientTop |
| `67994` | `0xcd8da0` | `BSXAudio2AudioListener::SetVelocity` | Unused velocity setter |
| `67996` | `0xcd8e00` | `BSXAudio2GameSound::ctor` | Initialize `BSXAudio2GameSound` |
| `68003` | `0xcd9790` | `BSXAudio2GameSound::Prepare` | Create voice & DSP buffer |
| `68005` | `0xcd9b60` | `BSXAudio2GameSound::UpdateEmitterPosition` | `X3DAudioCalculate` & DSP writes |
| `68006` | `0xcda120` | `BSXAudio2GameSound::Update` | Voice polling & XWM streaming |
| `68007` | `0xcda2e0` | `BSXAudio2GameSound::SetEmitterPositionImpl` | Write emitter position |
| `68009` | `0xcda3e0` | `BSXAudio2GameSound::SetDistanceRange` | Min/max dist & attenuation curve |
| `68010` | `0xcda4c0` | `BSXAudio2GameSound::SetAttenuationCurve` | Curve points setter |
| `68011` | `0xcda550` | `BSXAudio2GameSound::DoApplyFrequency` | Apply frequency ratio |
| `68017` | `0xcdab70` | `BSXAudio2GameSound::PlayImpl` | Start `IXAudio2SourceVoice` |
| `68019` | `0xcdac90` | `BSXAudio2GameSound::StopImpl` | Stop/flush `IXAudio2SourceVoice` |
| `68020` | `0xcdad60` | `BSXAudio2GameSound::SetVolumeImpl` | Apply linear gain |
| `68021` | `0xcdadb0` | `BSXAudio2GameSound::OutputModelChangedImpl` | Apply output model DSP |
| `410105` | `0x3273920` | `g_audioLoadTaskCount` | Active async audio load tasks |
| `410109` | `0x3273938` | `g_audioPlatform` | `BSAudio*` (`BSXAudio2Audio*`) |
| `410140` | `0x3273ae0` | `g_reverbSubmixVoice` | Reverb `IXAudio2SubmixVoice*` |
| `410147` | `0x3273b08` | `g_xaudio2SoundCount` | Live `BSXAudio2GameSound` count |
| `410150` | `0x3273b30` | `g_x3dAudioListener` | `X3DAUDIO_LISTENER*` |

## The full mute (2026-12-03/04)

How it latches (read in IDA; the latch measured): one non-finite float on one voice is enough. Every source voice sends
to the mastering voice and to `g_reverbSubmixVoice` (410140; `CreateSourceVoice` 67955 builds both sends). The reverb
XAPO's feedback delay lines keep a NaN forever, so the master mix stays NaN (silence) until the game restarts. Caught
once, on a guest (2026-12-03 15:25:10, `runs/20261203-153004-duo`): two bad values at the engine checks, then NaN at the
mastering bus 0.5 s later, growing for 30 s while voices came and went. It came 3 s after a party travel into
Riverwood, 3 s after one reverb change, with about 12 voices created in one millisecond and xWMA voices (format 353,
44.1 kHz mono: dialogue) among them. That run's watcher did not say which check fired.

### The cause (2026-12-04)

Read in IDA, step by step; the forced load measured on the duo; the natural race inferred from timing (below).

```
a copy's replay step is staged          AnimationSystem: its owner's action, carrying her graph state
its sync point arrives                  the copy is on its owner's stream before its job plays the step
the job plays the action                refused: on the stream it takes its owner's events alone (63591's hook)
ReplayGraph::Recover loads the state    BShkbAnimationGraph::LoadState (63602)
  -> 63584 clears both pose outputs, unsets the countdowns; the engine expects a generate pass next update
our 63587 hook clears +0x246            a copy on the stream generates only where its owner did
63589 -> 63581 -> 63856                 the skeleton posed from cleared outputs: 'NPC Root [Root]' gets a junk
                                        quaternion (1e-39), normalised with an unguarded 1/sqrt: inf/NaN rotation
every bone under the root               world transform NaN, the head included, until the next generate pass
the NPC speaks (Actor::SpeakSound)      its voice follows the head node (AIProcess middleHigh +0x158)
67707 UpdateMovingSounds (audio thread) reads the node's world translate -> 68007 -> 68005
68005: comiss dist, maxDist / jb        unordered sets CF: a NaN distance goes INTO X3DAudioCalculate
SetOutputMatrix NaN                     to the mastering voice (+0xcd9e5d) and the reverb submix (+0xcd9eda)
the reverb keeps it                     the mix is NaN until the game restarts
```

- Hex-Rays shows 68005's test as `dist < maxDist`; the disassembly (0x140cd9dd4, `jb` at 0x140cd9de0) takes NaN in.
- Inferred, not seen whole: an owner's action carries her graph state only while she is not streamed (`ReplayState::CarriesGraphState`: before
  her stream's first frames, in a pair's clip, getting on or off a mount). The copy must stage it one frame before its
  sync point arrives. Only guests have NPC copies that speak. In about 3,000 copy stream starts the log line
  `recovered refused action` came 3 times; the catch's copy spoke 34 ms after one.
- Measured: the load on an on-stream copy gave a NaN head within 8 ms in every run (the harness's `graph_state` on the
  host, then `load_graph_state` on the guest's copy); with voice lines on it, the guest's mix went NaN for good.
- Where the junk comes from (read): 63581's foot IK branch builds a scratch output on the scrap heap (63666,
  not zeroed; its pose track starts with numData = capacity, 59298), copies outputs[0] into it track by track
  only where onFraction > 0 (59284), then copies the scratch's numData bones into poseLocal with no onFraction
  check (0x140bccc5a). So the hazard is exactly: outputs[0]'s pose track off (cleared by 63584), foot IK on (+0x249),
  LOD not 0, and no generate pass that frame. Without foot IK the other branch copies 0 bones and nothing happens.
- 63584's other callers are safe (read, then measured on on-stream copies: 3 knockdowns, 2 deaths, 2 save reloads,
  74 stream starts, no NaN bone). `AddRagdollToWorld` sets the pose track to 0 bones at onFraction 1.0 right after
  clearing, the engine's own guard, and 63589 writes no skeleton while ragdolled. Deactivate (63603: Revert,
  FinishLoadGame) clears the graph's active byte, and 63587/63589 skip an inactive graph. A fresh graph has LOD 0
  until its first update, and the recorder never parts an update from its generate pass (`GraphRecorder::Take`).
- The fix: `ReplayGraph::Recover` loads no state on a copy on its stream (its graph is the stream's, as a spawn's
  state already was: `AnimationSystem`, `LoadGraphStateFlags`). Flow: `GameTests`, "A replay step staged before its
  copy is back on its stream loads no graph state there"; the fake's `LoadActorGraphState` clears the pose outputs.
- The rule at its root: after a copy's replay (`GraphStreams::Replay`, every way out), a graph whose newer output holds no pose keeps its skeleton that frame
  (`IGraphTarget::KeepSkeleton`: LOD +0x240 = 0, so 63589 writes no bone; its next update sets
  the LOD again). Measured: 150 direct state loads on on-stream copies under voice stress, no NaN bone (every run
  before gave one within 8 ms). Flow: "A saved graph state loaded on a copy on its stream never poses its skeleton
  from cleared outputs"; unit test in `[graph-stream]`.
- The guard: `FrameGuards::PositionEmitter` (68007) copies the position once (67707 passes the node's live translate), refuses it if
  not finite, whatever bone it came from, and passes the copy.
  Measured with forced NaN heads: 31 positions refused, nothing at the voice calls, the mix clean.

Not the cause (read in IDA or measured on the duo, 2026-12-04):

- Emitter velocity: zeroed by the sound's ctor (67996) and never written (read). FAudio's Doppler guards distance 0
  (`F3DAudio.c`, `eToLDistance > FLT_EPSILON`; its parameter checks are asserts, off in release).
- The sounds themselves: 30 laps of all 3,297 sound descriptors (about 96,000 plays a game) and 8,000
  stopped-and-restarted xWMA voice lines on a copy and its owner stayed clean (`audio_stress`); so did deaths, PvP,
  party travel chains and Slow Time.
- Modified audio files: the duo's and the player's `Skyrim - Sounds.bsa` match Steam's depot manifest; no loose
  overrides; the catch ran without the pack.

Other hazards read, not seen: the reverb transition race (67944 reads `(now - start) / (end - start)` while
`ApplyReverbType` 67958 writes start, then end, unlocked: 0/0 when two changes overlap); a degenerate listener basis
(both games log one `listener_orient` anomaly at boot, top = 0,0,0, and the mix survives it). `RewindBuffers` (68015),
run on every stop, copies a streamed sound's first two packets back into its two 64 KiB buffers and resubmits them; a
packet over 0x10000 bytes is zeroed and still submitted.

The watcher that caught it (test builds: a monitor on the mastering voice, taps on every source voice, checks on the
voice calls that take floats, a scan of head nodes for NaN; MCP `audio_watch`, `audio_state`, `audio_stress`) is kept
on the tag `archive/audio-watch`, out of the tree: bring it back if another mute shows up.

| ID | 1.7.104 RVA | Name | Role |
|---|---|---|---|
| `67616` | `0xcc95d0` | `BSSoundHandle::Play` | |
| `67619` | `0xcc96a0` | `BSSoundHandle::Stop` | |
| `67631` | `0xcc99c0` | `BSSoundHandle::SetPosition` | (this, x, y, z) |
| `68005` | `0xcd9b60` | `BSXAudio2GameSound::UpdateEmitterPosition` | X3DAudioCalculate, then the voice's volumes; takes a NaN distance |
| `68007` | `0xcda2e0` | `BSXAudio2GameSound::SetEmitterPositionImpl` | vfunc 0x0F, void (this, NiPoint3*); hooked: `FrameGuards::PositionEmitter` |
| `63856` | `0xbdfa20` | (ours: `coop_PoseLocalToBoneNodes`) | Writes poseLocal to the bone nodes; normalises with an unguarded 1/sqrt |
| `63584` | `0xbcd150` | `BShkbAnimationGraph::ClearPoseOutputs` (our name) | Clears both pose outputs and unsets the countdowns; from `LoadState` (63602) |
| `68015` | `0xcda740` | `BSXAudio2GameSound::RewindBuffers` | Re-fills and resubmits a stopped sound's buffers |
| `410141` | `0x3273ae8` | `g_reverbTransitionEndTick` | 0 when no transition runs |
| `410142` | `0x3273aec` | `g_reverbTransitionStartTick` | |
| `388363` | `0x20cc330` | `g_reverbCurrentParams` | The lerp's start |
| `388375` | `0x20cc368` | `g_reverbTargetParams` | |
