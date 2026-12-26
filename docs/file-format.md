# Native drawing draft 1

A .cad2d file is a UTF-8 JSON object, limited to 32 MiB. It contains format CommonsCAD, schemaVersion 1, applicationVersion, documentId (UUID), units mm, layers and geometry. Files with omitted layers default to visible unlocked layer 0. Layer keys are names up to 48 printable characters. Each layer has visible and locked flags. A drawing must contain layer 0 and may have up to 128 layers.

Geometry is an ordered array of at most 100,000 objects with ascending stable IDs e1 through e1000000000, a type, a layer name (default 0) and numeric parameters. A point uses a position pair. An arc uses center, radius, startAngle and sweep, with angles in radians and positive sweep less than one turn. A line uses start and end pairs, a circle uses center and radius, and a rectangle uses min and max pairs. Dimensions are in mm. See [tools](tools.md) and [model limits](architecture.md). Native storage keeps doubles separate from display formatting. The loader rejects unknown types, fields, unsupported versions and invalid geometry. Native storage currently omits undo history, session credentials and selections.

Save as uses QSaveFile. Headless output grants pin the chosen directory and require a new file. Publication uses a no-replace hard link on POSIX or a temporary file rename on Windows. Choose a local writable filesystem that supports the required operation. Keep independent copies. The desktop tracks the digest of the last native file opened or saved. A change or deletion blocks replacement. A short-lived write lock serializes cooperating desktop writers. Save a copy and compare externally after a conflict. Uncooperative writers can still race the final replacement. Migration remains open.

The [structural schema](file-format.schema.json) is derived from the drawing commands. The loader also validates ordering, layer references, model bounds and degeneracy. An arc uses startAngle between −2π and 2π. The GUI derives its end angle from the direction of the final pick.

A complete layer style adds frozen, printable, color (#RRGGBB), pattern, lineweight and opacity. A polyline uses vertices, closed and bulges. Ellipses store center, radii, rotation and parameter interval. Rational splines store degree, knots, controls and weights. Rays and infinite lines store start and direction point end. Text has a position and height. Dimensions store a source entity ID and label position. A hatch has an outer ID, hole IDs and pattern. The optional boundary array references additional line, arc or open polyline IDs for a compound outer loop. Its oriented outline is derived on load and when any member changes. A repaired link can point to newer geometry. Links to another annotation are invalid. Missing references stay reserved on reload so a future edit cannot accidentally reuse an orphaned ID. The loader recomputes derived annotation values. A constraints object on an entity holds named numeric drivers. The loader checks the geometry against them before accepting the document.

## Desktop recovery

The desktop takes a snapshot of a changed drawing every five minutes by default. Configure 1–60 minutes under File. Snapshots live under recovery in the local application data directory. They contain the drawing and should be protected like the original. A lock excludes active windows. At startup choose to recover a timestamped snapshot, defer or discard. A recovered file opens as unsaved. Save As or explicit discard clears the active snapshot. Recovery is separate from the original drawing and from headless sessions.

## Interchange limits

| Format | Read | Write |
|---|---|---|
| ASCII DXF R2000 and R2013 | Model geometry from ENTITIES and BLOCKS, positive world Z normal, zero elevation and thickness | Millimetres at model scale. R2013 by default, CLI also offers R2000 |
| DXF entities | POINT, LINE, RAY, XLINE, CIRCLE, ARC, ELLIPSE, LWPOLYLINE and classic 2D POLYLINE with signed bulges | Same with POLYLINE normalized to LWPOLYLINE and rectangles as closed LWPOLYLINE |
| SPLINE | Open clamped control splines of degree 1–7 with at most 128 controls and positive weights | Rational control form with explicit knots and weights |
| TEXT and MTEXT | Plain left baseline TEXT and unwrapped top-left MTEXT with paragraph breaks, nominal height and rotation. Fonts use defaults | Single line up to 255 bytes, multiline as MTEXT with continuation groups. Printable ASCII for R2000, UTF-8 for R2013. No rich formatting, fields or custom styles |
| BLOCK and INSERT | Nested definitions with layer 0 members, positive uniform scales and rotations. Plain single-line ATTDEF and matching ATTRIB. No arrays or external references | Same subset with ASCII names |
| R12 ASCII | Basic model import including planar POLYLINE. Tested with an ezdxf fixture | No export |
| Units and layers | Explicit $INSUNITS of 1, 4, 5 or 6 for inch, mm, cm or m. ASCII layer names, visibility, freeze, lock, plot flag, standard weights, ACI 1–9 and true color | Layer and linetype tables. R2000 uses ACI 1–9. R2013 also supports true color. Opaque layers only |
| PDF | No | Vector model view or ordered named sheets with clipped viewports |
| SVG | Restricted stroked profiles with physical dimensions | Vector model view, visible printable layers, automatic bounds with 10 mm margins |
| PNG | No | Same view, 36–1200 dpi, maximum 32 million pixels |

DXF import replaces the drawing after validation. Layer linetypes continuous, dashed, hidden, center, phantom and dotted use built-in patterns by name. ACI 7 maps to the default foreground. MTEXT top-left is one nominal character height above the first baseline. Source IDs, other tables, style overrides, metadata, layouts and unsupported sections are excluded. Review the source independently before conversion. Unsupported entities, non-planar data, and invalid counts fail import. For absent or zero $INSUNITS, choose units on open or run `cadapp-cli convert old.dxf drawing.cad2d --input-units in`. Valid choices are in, mm, cm and m. A declared nonzero unit cannot be overridden. The in-tree adapter is a limited geometry converter. No external reference is fetched. Native files preserve constraints and links. DXF export refuses unsupported content including associative annotations, drivers and unsupported layer styles. The validate query accepts a DXF version for preflight. It reports grouped incompatibilities and up to eight examples. When an unsupported entity stops import, a second pass over well-formed group pairs counts unrecognized record types in BLOCKS and ENTITIES. The error details include up to eight section, type and hexadecimal handle examples. Unknown type names are grouped under OTHER. The report covers record types, not invalid parameter combinations or unsupported properties of recognized types. Import preview and owner-approved conversions remain open.

Attribute exchange uses layer 0 definitions and positive uniform block scale. Tags must be unique without spaces, values must be printable, and text is limited to 255 bytes with ASCII for R2000 and UTF-8 for R2013. The importer checks every insertion against its definition, including scaled height and rotated position. An explicit value equal to the default becomes inherited on import. Moved or restyled instance labels are rejected. Unattached ATTRIB and multiline attribute fields are unsupported.

Run `python3 tests/protocol/interchange.py build/release` after installing the optional verification dependencies listed in the notices. It creates independent fixtures, audits them on return and measures PDF segments at two scales.

The optional drafting object contains a permutation of all layer names in order, isolated (empty for none), active (World by default), and up to 32 named frames with origin and angle. Frame names are unique and sorted in native output. Existing files without drafting settings open with World coordinates and deterministic layer order.

The optional blocks dictionary contains up to 128 named base points and member lists. A block reference stores name, position, positive scale and rotation angle. Resolution limits include 16 levels, 1,024 parts per instance and 100,000 member visits across placed instances. The loader rejects missing and cyclic definitions. Resolved world parts are derived.

The drafting object can also hold up to 16 layouts of up to eight viewports, and a network with parameters, geometric links and expression bindings. See the structural schema for fields. The native loader checks viewport placement, layer names and constraint residuals. The DXF subset cannot represent sheets or expression networks and refuses to export these drawings. A PDF is a presentation copy.

## SVG import

Open a .svg file or use `cadapp-cli convert profiles.svg profiles.cad2d`. Supply an SVG namespace, explicit positive width and height in mm and a four-number viewBox. The reader centers the viewBox using the smaller uniform scale, maps page bottom left to world zero and reverses Y. Geometry outside the viewBox is retained. Groups and elements support translate, rotate and positive uniform scale, with at most 16 operations per transform and 24 levels of nesting.

Use explicit #RRGGBB strokes and fill="none" for profiles. Stroke width is in source user units and maps to a paper lineweight from 0.01 through 10 mm after scaling. The importer creates layers by stroke color and width. It reads line, circle, ellipse, square-cornered rect, polyline and polygon. Paths support absolute or relative M, L, H, V, Q, C, A and Z. Segments become separate lines, polynomial splines, arcs and elliptical arcs. Reflection reverses the traversal direction of positive SVG sweeps. The reader scales undersized radii to reach both endpoints, omits zero-displacement arcs and converts zero-radius arcs into lines. Group hierarchy and source IDs are discarded.

The XML reader rejects document types, processing instructions, scripts, images, CSS, text, references, other attributes, unsupported transforms and unsupported path operators. Review the conversion warning and retain the original SVG. This profile does not cover every feature emitted by the separate Qt SVG exporter.

The optional drafting.groups array holds up to 128 named sets of distinct, existing entity IDs. Drafting views store up to 64 named world centers with display scales in logical pixels per millimetre. DXF export refuses documents containing either collection to prevent silent loss.

Headless plots use the bundled DejaVu Sans Regular as the default. An explicit family in a drawing can override it. Substitution and glyph coverage vary with the installed fonts. Check dimension text, engineering symbols and sheet titles in the destination viewer before fabrication.
