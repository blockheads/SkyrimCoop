# SkyrimCoop

Co-op multiplayer for Skyrim Special Edition. One player hosts, friends join through a Steam invite, no server.
A fork of [Tilted Online](https://github.com/tiltedphoques/TiltedEvolution) (Skyrim Together Reborn).

Work in progress.

## Play

See [docs/install.md](docs/install.md).

## Build

The plugin is a Windows DLL. You can build it on Linux (cross-compiled) or on Windows.

### On Linux

You need xmake, clang 18 and libstdc++ 13.

```bash
scripts/xmake-linux.sh f                 # configure the native tests (once)
scripts/xmake-msvc.sh f -m dev           # configure the plugin; downloads LLVM and the Windows SDK (once)
scripts/xmake-msvc.sh build -j8 SkyrimCoopPlugin
scripts/check.sh                         # builds and runs the tests; run it before a pull request
```

### On Windows

Everything works on Windows too: the plugin, the fast tests (`scripts/check.sh`) and two games side by side (the
duo). Run these in Git Bash, and use `python`, not `python3` (on Windows that opens the Microsoft Store). Install
the scripts' Python packages once: `python -m pip install "mcp<2" lz4 Pillow psutil ruff`.

```bash
# Once: LLVM's clang-cl, unpacked into build/toolchains/LLVM
mkdir -p build/toolchains && cd build/toolchains
curl -fL -o llvm.tar.xz https://github.com/llvm/llvm-project/releases/download/llvmorg-23.1.3/clang+llvm-23.1.3-x86_64-pc-windows-msvc.tar.xz
tar xJf llvm.tar.xz && mv clang+llvm-23.1.3-x86_64-pc-windows-msvc LLVM && rm llvm.tar.xz && cd ../..

scripts/xmake-msvc.sh f -m dev -y        # configure (once)
scripts/xmake-msvc.sh build -j8 SkyrimCoopPlugin
scripts/xmake-msvc.sh build -j8 SkyrimCoopLoader
scripts/check.sh                         # builds and runs the tests; run it before a pull request
```

On Windows the tests build with the plugin's clang-cl in their own configuration (`COOP_MSVC_TESTS=1
scripts/xmake-msvc.sh`, into `build/windows/x64/debug`); `check.sh` sets that up the first time.

Running the games needs more (SKSE, Address Library, Steam): see
[Running the duo on Windows](docs/design/testing.md#on-windows).

### Where your game is

If Skyrim is not in Steam's default folder, tell the scripts where your Steam library is, in an environment
variable or in `~/.config/skyrimcoop/paths.env` ([docs/design/testing.md](docs/design/testing.md) lists the others):

```
SKYRIM_STEAM_LIBRARY=D:\SteamLibrary\steamapps\common
```

## Docs

- [CONTRIBUTING.md](CONTRIBUTING.md): how to make a change, and the rules the code follows
- [docs/architecture.md](docs/architecture.md): how the code is organised, on one page
- [docs/progress.md](docs/progress.md): where things stand
- [docs/design/](docs/design/): how it works, starting with [the glossary](docs/design/glossary.md)
- [docs/design/testing.md](docs/design/testing.md): the tests, and running two games side by side (the duo)

## License

GPLv3, see [LICENSE](LICENSE) and [NOTICE](NOTICE).
