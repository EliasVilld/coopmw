# Building CoopMW

You get two programs that matter: `tes3mp` (the game) and `tes3mp-server`. You need a C++20 compiler, CMake 3.16 or
newer, Qt 6 for the launcher, and the same libraries as OpenMW 0.52. The network library (CrabNet) is already in this
repo and is built with the rest.

To host a server once it's built, see [HOSTING.md](HOSTING.md).

## Windows

This is where CoopMW is built and tested every day. You need:

* **Visual Studio 2022** with "Desktop development with C++" (it brings CMake and Ninja).
* **OpenMW's prebuilt libraries**: [openmw-deps](https://gitlab.com/OpenMW/openmw-deps), `windows` folder. Take the
  `vcpkg-x64-windows-2022-2026-02-24` archive its manifest points to, and unpack it.
* **Qt 6.6.3** for MSVC, 64-bit.

Then, in an "x64 Native Tools Command Prompt for VS 2022" (change the two paths; on one line each):

```bat
cmake -S . -B build -G Ninja -D CMAKE_BUILD_TYPE=RelWithDebInfo -D CMAKE_TOOLCHAIN_FILE=C:\deps\openmw-deps\scripts\buildsystems\vcpkg.cmake -D CMAKE_PREFIX_PATH=C:\Qt\6.6.3\msvc2019_64 -D LuaJit_INCLUDE_DIR=C:\deps\openmw-deps\installed\x64-windows\include\luajit -D LuaJit_LIBRARY=C:\deps\openmw-deps\installed\x64-windows\lib\lua51.lib -D BUILD_OPENCS=OFF -D OPENMW_USE_SYSTEM_SQLITE3=OFF -D OPENMW_USE_SYSTEM_YAML_CPP=OFF

cmake --build build --target tes3mp tes3mp-server tes3mp-host-cli openmw-launcher
```

The first build takes a while. If your PC runs out of memory, add `--parallel 4`.

## Linux

We don't test Linux ourselves yet, so expect a bump or two, and please tell us about it.

On Ubuntu 24.04 or Debian, the script installs the libraries and builds everything:

```bash
./tes3mp-merged-build.sh --install      # the first time
./tes3mp-merged-build.sh --rebuild      # after a change
```

Or with Docker, without installing anything on your system:

```bash
docker build -f Dockerfile.tes3mp -t coopmw-build .
docker run --rm -v "$(pwd)":/tes3mp:Z -e NPROC=4 coopmw-build
```

Either way, the result is in `build/`.

## Useful CMake options

| Option | Default | What it's for |
|---|---|---|
| `BUILD_OPENMW` | ON | the game |
| `BUILD_OPENMW_MP` | ON | the server |
| `BUILD_LAUNCHER` | ON | the launcher |
| `BUILD_OPENCS` | ON | OpenMW's editor: turn it off, you don't need it to play |
| `BUILD_TES3MP_TESTS` | OFF | the tests of the network code (`tes3mp-tests`) |

## Something went wrong?

* **Out of memory**: build with fewer jobs (`--parallel 4`, or `--cores 4` with the script).
* **A library isn't found**: OpenMW's own
  [build guide](https://wiki.openmw.org/index.php?title=Development_Environment_Setup) covers them all.
* Anything else: [open an issue](https://github.com/EliasVilld/coopmw/issues) with the end of the build output.
