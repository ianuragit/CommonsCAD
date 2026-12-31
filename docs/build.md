# Build and validation

Use Ninja, CMake 3.25 or newer, a C++20 compiler, Python 3.10+ and a dynamic Qt 6.8.2 installation with Core, Network, Widgets, Svg, PrintSupport and Test. Set CMAKE_PREFIX_PATH to the kit root if needed. Install Catch2 3.7.1 or permit CMake to fetch its checksum-verified archive during configuration. Python and Catch2 are development dependencies.

Linux development checks use Debian 13, GCC 14 and Qt 6.8.2. The target kits in CI are MSVC 2022 x64 and Apple Clang with Qt clang_64, macOS deployment target 14.0. The Apple build selects the native runner architecture. See [test evidence](testing.md) for hosted results and target-machine checks.

From the source root in the target compiler environment, run

```sh
cmake --preset release
cmake --build --preset release --parallel 4
ctest --preset release
cmake --install build/release
```

Use dev for debug builds. On Linux use sanitize for AddressSanitizer and UndefinedBehaviorSanitizer. On Windows use the x64 Native Tools command prompt. On macOS the GUI is in cadapp.app/Contents/MacOS. Staged executables are under stage/release, inside that bundle on macOS. Linux staging depends on local Qt.

CTest runs Catch2 geometry, persistence and transaction tests, Qt offscreen tests with an actual attached MCP subprocess, CLI and MCP protocol checks, and a deterministic large-drawing [context test](automation/benchmarks.md). Run `ctest --preset dev -V` for counts and wire measurements. Native accessibility, crash recovery, installer and print checks remain separate release gates.

The Windows per-user installer registers CommonsCAD as an Open With option for .cad2d. The Mac bundle declares the drawing type as an alternate editor. Each native packaging job produces a platform manifest listing deployed regular files and hashes with the bundled notices path. Installed-package tests compare these hashes against extracted files. The draft release workflow requires all three inventories alongside the four packages. Inventories support the dependency audit. Licensing and corresponding-source review remain manual release gates.
