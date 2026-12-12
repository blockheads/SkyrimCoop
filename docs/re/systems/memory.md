# Memory

## Game heap hooks (`Code/engine/Memory.cpp`)

| ID | Engine function | Our use |
|---|---|---|
| 400188 | `gMemoryManager` | `GameHeap::Get()` |
| 68115 | `MemoryManager::Allocate` | called by `Memory::Allocate` |
| 68116 | `MemoryManager::Reallocate` | resizes blocks owned by the game |
| 68117 | `MemoryManager::Deallocate` | called by `Memory::Free` |

- Normal play keeps the original allocator and the original sizes of both actor classes. Copy identity lives in
  the published registry. No state is appended to an actor allocation.
- Setting a heap diagnostic at startup installs the three forwarding hooks in `Code/hooks/Intercepts/Memory.cpp`.
  `HeapHistory` owns the recording, quarantine and guard pages. Only a live guard page needs a separate resize,
  since it has no game heap header. The harness command `heap` reads the double-free count.
- `Memory::New<T>(args...)` allocates on the game heap. Use it for any object the engine will
  free (Papyrus native functions, engine-owned containers). It used to allocate twice and leak
  one block; fixed 2026-10-10.
- Upstream (launcher build) also replaces the CRT `malloc`/`free` with mimalloc through IAT hooks
  before the game starts. The SKSE build must **not**: SKSE loads us after CRT startup, so mixing
  allocators would free game memory with the wrong heap (`#ifndef __MINGW32__` in `Memory.cpp`).
- Engine small-block allocator: `BSSmallBlockAllocator` (IDs around 68432) takes a lock and
  serves allocations ≤ 0x200 bytes. A crash with `snprintf`/`strlen` under it in a stack scan is
  usually a stale frame, not the cause (see [crashes/2026-10-10-startup-crash.md](../crashes/2026-10-10-startup-crash.md)).
