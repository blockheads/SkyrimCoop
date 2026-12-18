# 2026-12-17: start-up crash at 77397+0x31, no game window (Wine's explorer died)

**Symptom.** Twice a game died about 3.6 s after launch, in renderer init, with our InitRenderer hook's
trampoline call (`Ui.cpp:44`) on the stack:

- 00:45:08, pair-1 host. Same frames. It predates the err channel (6addf831d), so its proton.log cannot say why.
- 20:51:52, pair-1 guest, save-load-gate-suite. Logs in suite-two's `build/crash-evidence/`:
  `crash-2026-12-17-20-51-52.log` and `proton-client-205146.log` (from suite-one's run 20261217-205146).

```text
Unhandled exception "EXCEPTION_ACCESS_VIOLATION" at SkyrimSE.exe+10124B1  mov rax, [rcx]   rcx = 0
[0] 77397+0x31  Renderer__CreateSwapChainRenderTarget
[1] 77226+0x287 Renderer::Init
[2] SkyrimCoop-client.dll (InitRenderer detour: Real(...))
[3] 36547+0xC4E (main init)
Crash thread 244 (0xF4), uptime 3645 ms
```

**The null object.** 77397 (1410124AC) reads `renderWindows[idx].swapChain`: Renderer +48h is window 0, its swap
chain at +18h, so Renderer +60h. At +0x31 it calls the swap chain's `GetBuffer` (vfunc +48h, IID_ID3D11Texture2D).
The swap chain is null.

**Who sets it.** 77396 (`Renderer__CreateDeviceAndSwapChain`, 141012060), called by 77226 at 141007DE5 just before,
calls `D3D11CreateDeviceAndSwapChain` with `OutputWindow` = Renderer +48h and stores the swap chain at +60h, the device
at +38h and the context at +40h. It never checks the HRESULT. 77226 gets that window from the OS data or from
`CreateWindowExA` at 141007D41, and never checks it either. With no window, DXVK makes no swap chain and 77397 reads null.

**Why there was no window.** The err channel shows it:

```text
0024:err:win:get_desktop_window failed to start explorer 1
00d8:err:winediag:nodrv_CreateWindow Application tried to create a window, but no driver could be loaded.
00f4:err:winediag:nodrv_CreateWindow Application tried to create a window, but no driver could be loaded.
00f4:err:winediag:nodrv_CreateWindow L"The explorer process failed to start."
```

00F4 is the crash thread: the game's own `CreateWindowExA` got no window. In Proton 10.0-4b's `win32u.so`
(`get_desktop_window`, 107CBC to 107E33), the message is printed only when `NtCreateUserProcess` for `explorer.exe
/desktop` returns nonzero, and `%x` is that status. Wine returns the new process's exit code there when the child
dies before its start-up finishes. So explorer.exe exited with code 1 during its start-up. Without explorer the
prefix has no desktop and no display driver, and every window creation fails. Thread 0024 is in the prefix's first
process, before SkyrimSE.exe and our DLL exist.

**Our hook.** Its timing cannot matter. `Prepare` sets `hIcon = null` and our window class name, synchronously
and on the same thread, then calls the original. The failure was already there before the game process started.

**Same cause as the 18:03 launch death.** The 18:03:02 host launch (faendal-letter-suite, pair 2) ended in
`Launching SkyrimSE.exe failed (731)`: NTSTATUS 1, the same "a Wine child exited with code 1 during its start-up",
there for SkyrimSE.exe itself. Treated as one cause until shown otherwise.

**How often.** 1 of 60 launch logs with the err channel had the explorer failure (all worktrees, 2026-12-17).

**How a child dies with exit code 1 (Wine's source, `ValveSoftware/wine` branch `proton_10.0`).**

- The parent's `NtCreateUserProcess` (`dlls/ntdll/unix/process.c`) waits on the startup info. If the child never
  sent `init_process_done`, it returns the child's exit code as its status. Status 1 is STATUS_WAIT_1, whose Win32
  error is 731 (ERROR_WAIT_1): skse64_loader's `failed (731)`.
- The child sends `init_process_done` at the end of its Unix start-up (`start_main_thread` in `unix/loader.c`,
  `server_init_process_done` in `unix/server.c`). That is after connecting to the server and before any Windows
  code, DllMain or the exe's entry. Wine's signal handlers are installed only inside that call.
- The server sets exit code 1 in two places (`server/process.c`):
  - `kill_all_processes`, at server shutdown (stage 2, or `wineserver -k`);
  - `process_poll_event`: the child's pipe hangs up before the process terminated normally, which is
    `kill_process(process, 1)`. That is any Unix death without a Windows exit.
  - A third way: another Wine process calls `NtTerminateProcess(child, 1)`.
- Each `fatal_error` in that start-up prints a `wine:` line to stderr, which is proton.log. The 22:01 host's log has
  none, and today's kernel log has no segfault or OOM kill. That leaves a signal with no handler yet (SIGTERM or
  SIGKILL), or a terminate from another Wine process.

**Not our stop racing the next launch (measured 2026-12-17).** `stop_game` signals every process whose environment
names the prefix, the wineserver included, and waits until none is left.
- A read-only monitor (every 0.1 s, coop2's processes and `/tmp/.wine-1002/server-*/socket`) watched three
  stop-then-launch transitions on pair 2. Each old prefix was empty, its server socket gone, before the next
  `pressure-vessel-wrap` started. The last old processes (a `winedevice.exe` and `pv-adverb`) went 1.5 to 3.5 s
  before it.
- The three pair-2 deaths (12:54:42, 18:03:02, 22:01:07) began 0.5 to 0.7 s after the previous run's last write.
  So did 294 of the day's 394 good launches.
- The harness signals Wine processes nowhere else, apart from a scenario's SIGSTOP/SIGCONT stall of a running game.
  The Steam `pkill` is for the Steam client only.

**Next occurrence.** The launch's WINEDEBUG has `+process`, except in SkyrimSE.exe:
`err+all,fixme-all,+process,SkyrimSE.exe:-process`.
- It logs every `NtCreateUserProcess` and `NtTerminateProcess` with its handle and exit code, in the process that
  calls it.
- SkyrimSE.exe is left out because its Steam API reads `SteamAppId` and `IgnoreChildProcesses` about 20 times a
  second for the game's whole life: 4,000 lines in a 47 s run, growing.
- Without SkyrimSE.exe a launch adds about 590 lines (63 KB) a game, all at start-up. Start-up time is unchanged:
  13.9 s to the world, against 13.7 to 18.7 s for that evening's boots of the same save.
- What it shows next time: a terminate with exit code 1 in the log names the process that killed the child. No such
  line means a Unix-side death.
