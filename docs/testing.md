# Local test evidence

The development setup uses Debian 13 x64, GCC 14.2, CMake 3.31.6, Ninja, Qt 6.8.2 and Catch2 3.7.1. Run the commands in [build](build.md) and inspect CTest output. Tests are grouped by executable and harness.

| Group | Representative checks |
|---|---|
| core | Geometry, wrapping arcs, tangent and overlapping intersections, ordered spatial hits, round trips, atomic batches, stale and duplicate requests, layer lock and history limits |
| ui | Numeric drafting, selection, lock errors, UI map, help and approval of a local MCP process followed by revocation |
| protocol | Initialization, resources, schema drift, command examples, actual CLI/MCP binaries, file grants, stale cursors and invalid input |
| context | 100,000-line fixture, projection, paging, verified translation, journal and wire sizes |

The repository screenshot is captured from the offscreen Qt plate test. Set CAD_SCREENSHOT to a writable PNG destination when running the ui test to refresh it. Native OS accessibility, high-DPI behavior, packaging, signing, clean-machine installation, third-party MCP applications and full 1.0 coverage remain unverified. Review [requirements](requirements.md) for outstanding cases.

Use `python3 tests/protocol/interchange.py build/release` for independent DXF and PDF checks. The Linux run used ezdxf 1.4.5 to write both R2000 and R2013 fixtures. Each returned twelve model entities including a ray, an infinite line, a styled notes layer, a rational spline, plain and multiline text and a nested block reference with zero audit errors or fixes. A unitless R12 POLYLINE fixture tests inch conversion. The fixed-seed importer checks exercise 192 cases each for native JSON, DXF and SVG, including a valid seed per format. Rejected inputs must leave the current drawing unchanged and accepted inputs must survive native reload. PyMuPDF 1.26.6 measured a 100 mm segment at 283.464554 PDF points at full scale and 141.732275 at half scale. The digital tolerance is 0.1 point. No printer hardware was involved.

The desktop suite builds a plate including four holes, linked linear and diameter labels, hatch and text. It tests palette error recovery, precision picks, multi-selection movement and one-step undo. A separate Linux keyboard trial created a 12 mm wide slot from [0,0] to [80,0] and inspected its exact vertices through the desktop accessibility tree. The drawings test copies geometry between independent tabs, undoes a paste, saves a Unicode path and verifies template identity and connection revocation.

The transportParity desktop test compares the saved drawing with CLI and MCP query results after a linked dimension, an invalid length, a valid edit and undo. The crashRecovery test terminates a disposable child after its checkpoint and opens the unlocked drawing. The protocol harness replays every workflow resource and invokes every registered preview through both the CLI JSON-RPC server and the MCP process. It compares the structured replies on equivalent fixtures. The [command table](automation/commands.md), offline resources and schemas are checked for drift. Refresh them with `python3 tests/protocol/check.py build/dev --generate` when the registry changes. The Qt accessibility test checks the search role and name, opens the filter with Ctrl+Shift+E and reads e210 beyond the first 200 rows.

## Reproduce the Linux checks

Run from the source root with the toolchain and optional verification dependencies installed. No account, credentials or running desktop session are needed.

```sh
set -e
for preset in dev release sanitize
do
    cmake --preset "$preset"
    cmake --build --preset "$preset" --parallel 4
    ctest --preset "$preset" --output-on-failure
done
cmake --install build/release
stage/release/cadapp --smoke -platform offscreen
python3 tests/protocol/check.py stage/release
python3 tests/protocol/interchange.py stage/release
npm ci --prefix tests/benchmarks --ignore-scripts
python3 tests/benchmarks/context.py stage/release --tokens
```

For an independent stdio client, install the optional Python MCP SDK 1.29.0 and run `python3 tests/protocol/client.py stage/release`. On Linux x64 the SDK negotiated protocol 2025-06-18, listed eight tools, read the guide resource, drew and measured the plate and saved ten entities. This covers one SDK and transport.

## Additional Linux checks

The bracket and floor-plan fixtures run in independent headless sessions. Tests check the L profile's 3,200 mm² signed area and 360 mm perimeter, the bores, a 24 m² plan, two transformed door lengths and undo. The core suite tests linked length updates, invalid units, division by zero, cycle detection, locked dependencies, concurrent native writers, external deletion and malformed settings. A Qt test opens preview for the plate and cancels without invoking the printer. The 12 Qt cases also ran with QT_SCALE_FACTOR=1.5 using the offscreen platform.

The [shop sheet](../examples/Bracket.cad2d) combines curves, a block reference, notes on a second layer, linked bore diameters, a hatch with two holes and two views at different scales. The integration test regenerates the example from tests/fixtures/shop-sheet.json and compares layers, geometry, settings and block definitions. Editing Bore to 10 mm updates both circles, the callout and the hatch area to 3,200 − 50π mm². Independent PDF text extraction checks that both sheets retain the specified ±0.05 mm deviation.

The multi-sheet fixture serializes two locked viewports, reloads them in the CLI and plots landscape and portrait pages. PyMuPDF measured 283.464600 and 141.732269 points on those pages. The SVG fixture checks physical coordinates, inherited strokes, transforms, curve controls and rejection of active or ambiguous content.

## Canvas workload

Run `build/release/canvas_benchmark -platform offscreen` for the same workload as the release canvas test. It writes native grids of 10,000 and 100,000 unit diagonal segments at 2 mm spacing. Each drawing is loaded from a temporary file and fitted to a 1280 × 800 Qt raster image. After the first render, the test dispatches eight alternating wheel zooms interleaved with sixteen middle-button moves and measures through each synchronous render. Fixture construction is excluded.

One Debian x64 run on a shared AMD EPYC 9V74 host with a four-CPU quota, 32 GiB memory limit, GCC 14.2 and Qt 6.8.2 gave the following figures. Timing varies with system load.

| Lines | Load (ms) | Load through first image (ms) | Median event through render (ms) | p95 (ms) |
|---:|---:|---:|---:|---:|
| 10,000 | 101 | 107 | 3.91 | 4.44 |
| 100,000 | 1,478 | 1,530 | 34.75 | 38.35 |

The test exercises the canvas without the main window docks or a display compositor. Actual input-to-present latency and sustained interactive frame rates on the specified reference hardware remain unverified.

Run `python tests/benchmarks/plots.py stage/release` with PyMuPDF installed for five separate PDF workloads. On macOS pass the directory containing the CLI inside the bundle. Each test writes a 32 × 32 grid, times one CLI process from launch through native load, export and exit, then reads back its PDF. Fixture creation and independent stroke counts, label checks and page checks are outside the interval. Hosted installation jobs run the same probe. Times are observations, with a 60 second safety timeout per process.

| Grid workload | Pages | Debian x64 release (ms) |
|---|---:|---:|
| Circles with associative cross hatches | 1 | 171.28 |
| Weighted cubic B-splines | 1 | 88.44 |
| Distinct text labels | 1 | 74.66 |
| Four-element block instances | 1 | 100.18 |
| Lines on named sheets with overview and detail | 8 | 114.80 |

The accessibleControls test reads Qt accessibility names and uses the editable-text interface to enter a line. It selects the line, checks properties and reads a contour report via the accessible text interface. CI runs this test and the multi-document clipboard test with the native Qt platform plugin at scale factor 1.5. The full offscreen suite runs at default scale and at 1.5. A passing Qt interface check alone does not certify Windows UI Automation, macOS VoiceOver or a particular external computer-use client.

The installed-package job uses Python 3.12 with the MCP SDK and independent DXF and PDF readers. These are verification dependencies only. The native job archives context measurements alongside the CTest logs. Keep required branch checks tied to each architecture, including installed-package checks and the sanitizer job. A staged build alone does not establish that a package will launch on another machine.

The Python client also reads the published API resource, checks the tool schemas against tools/list, validates every command example as JSON Schema Draft 2020-12 and validates its saved plate against the native schema. Use the jsonschema package installed with the SDK. A second check independently validates the geometry of the plot and drawing files.

### Hosted builds

[Workflow run 51788261094](https://github.com/ianuragit/CommonsCAD/actions/runs/51788261094) passed all seven checks at 8f099f5. The development packages were a Windows x64 installer and portable ZIP plus ad-hoc signed Apple Silicon and Intel Mac DMGs. The separate installed jobs exercised CLI, MCP, SDK, independent DXF and PDF checks. The Windows PDF title test passed after selecting GDI for the bundled DejaVu Sans face. See the current revision's checks for later changes.

Hosted Windows Server 2022 and macOS 15 results leave Windows 11, macOS 14, signing and notarization open. The installed smoke test checks names and command entry through a separate Windows UI Automation or macOS Accessibility client. The Windows probe also requests an inspection-only connection, checks the bundled MCP bridge and stops the session. A macOS host without AX trust reports a notice and skips that external check. The test never requests permission. Full keyboard, assistive technology and external client workflows still require target-machine review.

[The Intel Mac installed check at 02db448](https://github.com/ianuragit/CommonsCAD/actions/runs/51819603622/job/160209096318) passed after moving operating instructions to a separate read-only text area. The Windows installed check at that revision failed when checking the copied configuration. The current test reads the visible configuration through UI Automation and compares executable identities before launching the installed MCP bridge.

### Staged desktop and MCP on Linux

Run `/usr/bin/python3 tests/gui/installed_accessibility.py stage/release` after installing the release build. The optional probe needs Xvfb, xauth, dbus-run-session, Qt xcb, Python GI, the AT-SPI registry and its 2.0 introspection bindings. It creates a temporary home and a private X server and session bus at 150% scale. It looks up only the child process it started. Use a disposable test environment.

The probe reads the visible guide and configuration, starts the installed MCP sibling, approves inspection, negotiates the protocol, checks discovery and denial of an edit, then stops the connection and checks revocation. It invokes Rectangle, enters two numeric corners using accessible text and Return, selects the new entity and verifies the coordinates in Properties.

[Windows x64 at 10b38a5](https://github.com/ianuragit/CommonsCAD/actions/runs/51821777033/job/160212156069) passed the installed configuration and inspection workflow with UI Automation. The Windows probe now also uses the input buttons to cancel a first corner and finish a rectangle, then reads back its geometry through the inspection session. See the latest run for that extension.

### Native workload and accessibility evidence

Run `build/release/canvas_benchmark --interactive --report interactive.jsonl` on a desktop. Each fixture loads from native storage into a new document. The test requests a 1280 × 800 logical pixel canvas, fits the fixture to the actual window size recorded in the JSON and sends 120 deterministic middle-button pan and wheel zoom events. Each timed sample must paint. The interval includes Qt repaint and window-system synchronization. Median FPS is the reciprocal of median elapsed seconds. The p95 uses nearest rank. CI retains both JSON records with the test logs. Offscreen CTest continues to time 24 image renders per fixture.

A17 still requires a documented 16 GB reference machine with SSD and integrated graphics. Record CPU, GPU, driver, storage, OS, display scale and refresh rate. Independently measure input through visible presentation. The 10,000-line targets are median 45 FPS or better and p95 at most 100 ms. The 100,000-line targets are a load within 15 s and median at least 20 FPS. Shared runner timing cannot close this gate.

The installed UI Automation and Accessibility probes run only on disposable desktops. They invoke Rectangle, check copied tool state, induce a numeric error and recover, then filter by ID and use Select first result and Copy properties to inspect the rectangle. The desktop test also checks keyboard submission, F1, focus and clipboard contents on native Qt platforms. A successful installed probe emits a separate notice. Check for this notice on each platform before recording B09. An unauthorized AX client reports a skip.

### Independent curve check

With SciPy installed, run `python3 tests/protocol/splines.py build/release`. A fixed seed produces 140 weighted, clamped B-splines with nonuniform knots and degrees one through seven. A vertical line crosses each monotone profile at a parameter chosen independently, including existing knots. Compare its intersection with the original and both split curves against SciPy's homogeneous B-spline evaluation within 0.0000001 mm. The standard core suite also checks contacts separated by one floating-point step at a shared endpoint.

### Results by revision

At ae31ca6 the installed [Windows x64](https://github.com/ianuragit/CommonsCAD/actions/runs/51916710085/job/160515881717) and [Apple Silicon](https://github.com/ianuragit/CommonsCAD/actions/runs/51916710085/job/160515705291) clients emitted successful accessibility and isolated process notices. On Windows the installed inspection session also verified the exact drawing and denied access after revocation. These results cover the tested native APIs and controls. Compatibility with individual third-party computer-use products requires separate testing.

On Debian 13 x64 at 13b8c71, development, release and sanitizer configurations each passed 4,821 core assertions in 64 cases and 30 desktop tests. A separate SciPy 1.17.0 comparison of the installed CLI measured a maximum deviation of 7.47 × 10⁻¹⁴ mm or less on the fixed spline fixture. The 1280 × 800 Xvfb release run measured 79.57 and 24.43 median frames per second for 10,000 and 100,000 lines. The 10,000-line p95 to Qt sync was 15.52 ms. The larger fixture loaded in 1.226 s. These are shared-host measurements. Physical display latency remains unverified.

[Run 51917437944](https://github.com/ianuragit/CommonsCAD/actions/runs/51917437944) passed all seven checks at 3e2df11. The three separate installed jobs each reported successful native accessibility and isolated process checks. Before viewport caching, median FPS on 10,000 and 100,000 lines was 56.61 and 16.80 on Windows Server 2022 x64, 100.92 and 28.90 on Apple Silicon, and 33.08 and 13.28 on Intel Mac. Shared CPU, desktop size and compositor differences limit comparison. A17 stays open.

### Unsigned QA build

The [seven checks on e1cba0a](https://github.com/ianuragit/CommonsCAD/actions/runs/51919069466) and all eight jobs in the [v0.0.1-qa.1 workflow](https://github.com/ianuragit/CommonsCAD/actions/runs/51920700832) passed. The tag references e1cba0a. Each workflow used separate installed-package runners for Windows Server 2022 x64, macOS 15.8 Apple Silicon and macOS 15.8 Intel. The native accessibility and system-only PATH probes reported success on each. The local development, release and sanitizer builds each passed 4,821 core assertions and 31 desktop tests, including comparisons of cached views with freshly painted frames.

All nine files were downloaded from the unpublished draft. Each size and SHA-256 digest matched the uploaded asset metadata. SHA256SUMS.txt verified the installer, portable ZIP, two DMGs, three runtime inventories and dependency notices. The portable ZIP matched all 78 entries in its inventory. Each Mac inventory contains 68 files. The notes matched CHANGELOG.md and the notices matched THIRD_PARTY_NOTICES.md. Windows packages have no publisher signature. The Mac bundles use ad-hoc signatures. A19 covers the test release workflow only.

Median FPS for 10,000 and 100,000 lines on independent shared machines follows. The last two columns are from the tag run.

| Platform | PR 10k / 100k FPS | QA 10k / 100k FPS | QA 10k p95 to Qt sync | QA 100k load |
|---|---:|---:|---:|---:|
| Windows x64 | 71.20 / 28.95 | 62.87 / 21.39 | 18.39 ms | 2.029 s |
| Mac arm64 | 119.05 / 33.34 | 86.86 / 30.32 | 38.40 ms | 1.235 s |
| Mac x64 | 25.94 / 11.95 | 29.26 / 11.50 | 46.49 ms | 3.384 s |

These measurements use the actual window size reported by the benchmark. They are useful for regression monitoring only. Intel Mac FPS was below both targets. The specified reference machine and input-to-presentation latency are still required for A17.
