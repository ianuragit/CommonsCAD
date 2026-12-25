# Requirements and verification

The 1.0 gates remain open. Local checks use Linux x64, Qt 6.8.2 and an offscreen Qt platform. The [native CI run for dab75ed](https://github.com/ianuragit/CommonsCAD/actions/runs/51784049424) provides per-platform build and test results for that revision. Hosted CI alone does not establish Windows 11 or macOS 14 compatibility. The evidence column also lists outstanding acceptance criteria. Partial means some behavior has test coverage and the full acceptance case remains outstanding.

| ID | Scope | Implementation | Evidence or next test | Status |
|---|---|---|---|---|
| A01 | Draw 100 x 50 mm rectangle by numeric input | render, ui | tests/gui/ui.cpp snapScales enters @10cm,50mm through Canvas and asserts both corners, area and perimeter. | Verified locally |
| A02 | Add centered Ø20 mm circular hole | geometry, document, commands | tests/gui/ui.cpp sectionRendering verifies solid fill on both sides of the bore boundary and net area for a rectangle and four lines. tests/unit/core.cpp checks nested islands, refresh and undo. | Verified locally |
| A03 | Snap to line midpoint, circle center, tangent, intersection | render, ui | tests/gui/ui.cpp snapScales checks committed midpoint, intersection, circle and off-arc centers, tangent and disabled snapping at 2, 8 and 64 px/mm. precisionPicks covers running snaps and grid. | Verified locally |
| A04 | Fillet right-angle lines with radius 10 mm | commands/corners | tests/unit/core.cpp targeted examples checks both endpoints and tangencies, reload, undo and redo. | Verified locally |
| A05 | Offset a line by 10 mm, then mirror/copy/rotate profiles | geometry, document, commands | tests/unit/core.cpp. Correct distances, orientation, preserved geometry and stable undo | Partial |
| A06 | Trim/extend with near-parallel and overlapping cases | commands/corners | tests/unit/core.cpp parallel and overlapping limits, interior trim and endpoint choice cover safe rejection, curved paths and circle intersections. | Verified locally |
| A07 | Constrain 100 x 50 rectangular sketch, then set width to 120 | constraints/solver | tests/unit/core.cpp anchored rectangular sketch verifies 4, 2 and 0 remaining freedoms, a driven 120 mm label, conflict rollback and invalid native state rejection. | Verified locally |
| A08 | Edit dimensioned line; undo/redo; delete referenced entity | document/association | tests/unit/core.cpp. Association updates and undo, orphan status, two-line angle dependencies and chained measurements | Partial |
| A09 | Insert nested block twice and edit definition | commands/blocks | tests/unit/core.cpp covers nested transforms, updates, locked layers and cycle rejection. Additional cases cover instance values, reset, transformed labels, explode and missing tag rollback. DXF attribute mapping remains open. | Partial |
| A10 | Hide/freeze/lock/non-print layers and exercise editing/snapping | geometry, document, commands | tests/unit/core.cpp. Document policy enforced consistently including indirect mutation; non-print omitted from plots | Partial |
| A11 | Save/reopen native file including curves, blocks, constraints and sheets | io, automation | tests/unit/core.cpp, tests/protocol/check.py and tests/protocol/interchange.py cover individual feature round trips. The mixed shop sheet test reopens a block, spline, associative hatch, linked parameter and two viewports | Partial |
| A12 | Round-trip representative R2000/R2013 DXF in independent reader | io/dxf | tests/protocol/interchange.py checks ten model entities in R2000 and R2013 with ezdxf, including nested blocks, signed bulges, rational curves, TEXT, MTEXT and styled layers. Both audited with zero fixes. See file-format.md for limits. | Verified locally |
| A13 | Plot 100 mm line at 1:1 and 1:2 in PDF | io/export | tests/protocol/interchange.py measures 283.46455 and 141.73228 PDF points with PyMuPDF at model scales 1 and 0.5 and verifies separate layout pages. | Verified locally |
| A14 | Export SVG and PNG from known drawing | io/export | tests/protocol/check.py. Correct orientation, bounds, units/DPI, strokes, Unicode and hatch holes | Partial |
| A15 | Simulate failed save, malformed files, crash and recovery | io, automation | tests/unit/core.cpp and tests/protocol/check.py. Original intact; safe error; recovery offered; no arbitrary execution | Partial |
| A16 | 100+ undo/redo operations across entity and layer edits | geometry, document, commands | tests/unit/core.cpp. Correct state and save-dirty behavior; branching history correct | Partial |
| A17 | Large drawing performance workload | geometry, automation | tests/benchmarks/context.py. See tests/benchmarks/canvas.cpp for offscreen timings. Reference hardware and display latency gates remain open | Partial |
| A18 | Run fresh Windows installation and macOS DMG on target architectures | workflows, packaging | native Actions run required. GUI launches, create/save/reopen/export works, CLI and MCP run from packaged binaries, no external Qt install | Partial |
| A19 | Build from clean checkout on each platform; tag test release | workflows, packaging | native Actions run required. Required CI green; complete package artifacts, checksums, accurate notes | Partial |
| A20 | Clipboard multi-document, Unicode paths and high-DPI keyboard workflows | ui/palette | tests/gui/ui.cpp. IDs/resources resolve, no lost edits, usable native interactions | Partial |
| B01 | Start installed MCP bridge, initialize, discover tools and guide, connect to authorized GUI document | render, ui | tests/gui/ui.cpp. Valid negotiated protocol, no stdout contamination, correct scope and document ID | Partial |
| B02 | New headless document, create 100 x 60 plate and four holes, add dimensions, validate, save and export | automation, mcp, cli | tests/protocol/check.py. Accurate geometry and annotations; same semantics as GUI, meets Section 9.9 budgets | Partial |
| B03 | Execute same typed command from GUI, CLI and MCP on equivalent fixture | automation, mcp, cli | tests/protocol/check.py. Equivalent normalized geometry, associations, error handling and undo semantics | Partial |
| B04 | Submit a batch with invalid middle step; then valid batch; retry committed request | geometry, document, commands | tests/unit/core.cpp. No partial changes, one undo step, no duplicate entities, conflicting request ID rejected | Partial |
| B05 | Human edits while automation holds old revision; client requests changes | geometry, document, commands | tests/unit/core.cpp. Stale edit rejected, compact correct delta; expired delta requires explicit resync | Partial |
| B06 | Query 100,000 entities by spatial window/type/projection and paginate | geometry, automation | tests/benchmarks/context.py. Exact scoped data, stable snapshot order, no unnecessary full state, budget enforced | Partial |
| B07 | Read-only, expired and revoked sessions attempt mutation/export | render, ui | tests/gui/ui.cpp. Attached client tests cover stop, one-use export and preview. Timed expiry requires further testing. Denied without side effects, correct safe recovery, no scope self-escalation | Partial |
| B08 | Attempt path traversal, symlink/reparse escape, shell string, oversized message, malicious imported text | io, automation | tests/unit/core.cpp and tests/protocol/check.py and tests/fuzz/import.cpp. Also checks existing destinations and POSIX directory alias replacement. Concurrent path substitution during a write needs further review. Safe rejection or inert data, no unauthorized file access or instruction execution | Partial |
| B09 | Native Windows and macOS accessibility client navigates tool palette, properties, entity list and contextual help | render, ui | tests/gui/ui.cpp. Real accessible controls, keyboard paths, live next-action/error state and copy functions work | Partial |
| B10 | Fresh client with only compact guide and demand-loaded schemas completes drawing and modification | automation, mcp, cli | tests/protocol/check.py. No prior undocumented knowledge; recorded reproducible semantic workflow; no images required | Partial |
| B11 | Constraint conflict / locked layer / lossy export / open contour errors | geometry, document, commands | tests/unit/core.cpp. Typed diagnostics, no silent mutation, guide recovery works, user approval boundary honored | Partial |
| B12 | Preview, cancel, commit, undo/redo, disconnect during edit | render, ui | tests/gui/ui.cpp. Preview nonmutating, cancellation atomic, commit status truthful, unrelated undo protected | Partial |
| B13 | Generate guide and validate every documented command/workflow/schema/example | automation, mcp, cli | tests/protocol/check.py. No stale or missing guide references; complete catalogue-to-interface parity | Partial |
| B14 | Run packaged CLI and MCP without developer environment, cloud service or external model | workflows, packaging | native Actions run required. Local integration works on all target platforms, install paths documented | Partial |
| B15 | Token/byte/call benchmark and full-state comparison | geometry, automation | tests/benchmarks/context.py. Reproducible cold/warm totals and budget results per Section 9.9, geometry verified | Partial |
| B16 | Agent requests exact measurement/contour topology/constraint status on nontrivial drawing | geometry, document, commands | tests/unit/core.cpp and tests/protocol/check.py. Coverage includes connected line chains, gap thresholds, crossing polylines, overlaps and nested circles. no reliance on screenshot estimates | Partial |

## Drafting catalogue

All groups are required. Current command coverage is listed in [tools](tools.md).

| Group | Required scope |
|---|---|
| Points and lines | Point, line segment, chained lines, horizontal/vertical line, line by length/angle, parallel/perpendicular line, tangent line to supported circles, construction infinite line and ray |
| Polylines | Open/closed polyline with straight and circular-arc segments, edit vertices/bulges, insert/remove vertex, reverse, close/open, join compatible segments |
| Standard profiles | Rectangle by corners or width/height, rotated rectangle, rounded/chamfered rectangle, regular polygon inscribed/circumscribed, slot by endpoints and width |
| Circles and arcs | Center-radius, center-diameter, 2-point, 3-point circle, tangent-tangent-radius circle; center-start-end arc, 3-point arc, start-end-radius with explicit solution choice |
| Ellipses and curves | Ellipse and elliptical arc by axes, quadratic/cubic Bézier, B-spline/NURBS with degree, knots, weights and control point validation, control-point editing; fit-point spline with documented interpolation |
| Transform | Move, copy, rotate, mirror with keep/delete original, uniform scale, stretch selected grips, align by reference points, rectangular and polar arrays |
| Modify | Delete, trim, extend, offset, fillet, chamfer, split/break, join, explode, reverse, lengthen/shorten supported lines/arcs, edit properties, match properties, change layer |
| Annotation | Single-line and multiline text, text styles, leaders/multileaders, arrowheads, center marks/centerlines, hole callouts, surface finish and weld symbol blocks, datum and basic feature-control-frame annotation |
| Dimensions | Horizontal, vertical, aligned, rotated linear, angular, radial, diameter, arc length, ordinate, baseline and continued dimensions; tolerance and alternate unit display |
| Fill | Associative hatch, solid fill, pattern selection, angle/scale/origin, boundary selection, islands/holes, hatch editing and regeneration |
| Inspection | Distance, delta X/Y, angle, radius/diameter, curve length, perimeter, closed area including holes, centroid and bounding box; read-only entity inspector and copy result |
| Organization | Layers, blocks, groups, style libraries, named views, construction geometry, draw order, reusable drawing templates |
| Clipboard | Cut/copy/paste within and between documents, paste at point/original coordinates/as block, duplicate; preserve styles and resolve ID/name collisions |
