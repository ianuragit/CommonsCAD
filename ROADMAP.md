# Development milestones

See the [acceptance ledger](docs/requirements.md) for test coverage and open gates. All planned engineering and integration requirements remain in scope for 1.0.

| Stage | Status | Remaining work |
|---|---|---|
| M0 | Local shell, CLI/MCP discovery and CI definitions | Minimum OS checks and license decision |
| M1 | Shared analytical model, history, native files, scoped sessions, live edits | Platform verification, IPC hardening, cancellation and conflict handling |
| M2 | Tabbed drawings, separate templates and copies, numeric and chained drawing, named coordinates, precision controls, acquisition and snap cycling, grip edits, window selection, layer order and isolation, visual previews | Full precision and selection matrix, native accessibility and high-DPI validation |
| M3 | Analytical profiles, rational curves, transforms, join, contour checks, align, grip stretching, property matching, interior polyline trim, tangent fillets, polyline offsets, groups, named views, unused definition cleanup, arrays, nested blocks, instance attributes, four symbol templates, clipboard, bracket and plan fixtures | Further arc join cases, expanded symbol library and more topology cases |
| M4 | Multiline text, display formatting, leaders, measured dimensions, center marks, callouts, annotation presets, directed angles, baseline and continued measurements, reference repair, associative section, cross, continuous PAT and solid fills with nested islands and compound line/arc boundaries | Graphical chain and style management, detailed symbol and tolerance options |
| M5 | Scoped file operations, model exports, planar DXF with layer tables, ray and construction line exchange, loss counts and plain MTEXT, stroked SVG including path arcs and clipped hatch segments, named sheets, multi-viewport PDF, Qt print preview | See [interchange](docs/file-format.md) for DXF limits. Additional SVG features, detailed loss review, layout editing controls, plot styles and printer QA remain open |
| M6 | Primitive drivers, coupled line and point dimensions, finite line and arc contacts, constraint labels, length and angle expressions, directed component rank and geometric relations, lock checks and rollback | Simultaneous component solver, additional relations, wider conflict analysis, graphical constraint tools |
| M7 | Snapshot recovery, pinned file grants, named feature and DXF preflight queries, batch progress, precommit cancellation, reconnect receipts, executable guides and local client tests, measured context and raster canvas workloads | IPC and path review, continuous fuzzing, interactive timing, mid-operation responsiveness, native accessibility and additional client tests |
| M8 | Native package jobs, file handler registration, runtime inventories, external accessibility probes and draft workflow | Minimum OS installations, signing decision, source and notice audit and release review |
