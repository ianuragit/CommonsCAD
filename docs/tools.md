# Drafting

Choose a tool from Draw, or focus the command field with Ctrl+L. Enter one value per prompt. A point uses x,y with a decimal point. Length suffixes are mm, cm, m, in and ft. For the second point use @dx,dy or @distance<degrees. Angles increase counterclockwise. Explicit values take precedence over snaps. Esc cancels. F1 shows the current step. On macOS use the native Command equivalent for Ctrl shortcuts.

| Control | Command | Input and result |
|---|---|---|
| P | draw.point | Position x,y. |
| A | draw.arc | Center, start and end direction. The radius comes from the start and the sweep is counterclockwise. |
| L | draw.line | Start and distinct end. Selectable finite segment. |
| C | draw.circle | Center and rim or positive radius. |
| REC | draw.rectangle | Two opposite corners. Axis-aligned closed rectangle with positive width and height. |
| New layer, Visible, Locked | layer.set | A name and visibility and lock flags. Select the active layer before drawing. |
| Move selected | modify.move | Select one primitive, then enter dx,dy in mm. Locked targets reject changes. |

Wheel zooms about the pointer. Middle drag pans. Ctrl+0 fits the drawing. F3 toggles object snapping. Candidates include points, arc endpoints, centers and midpoints, segment endpoints and midpoint, circle center and quadrants, rectangle corners, edge midpoints and center. When drawing a line the second point can snap to tangencies on circles. Intersections use up to 64 nearby edges. The default aperture is eight logical pixels. Snap priority and hysteresis favor discrete features and retain a nearby active target. Hidden layers are excluded from canvas selection and snapping. The Entities list filters by ID, type or layer. The properties view shows canonical geometry.

Use Edit for undo and redo, File for new, open and save as. A circle inside a rectangle remains a separate contour. No holes, material removal or manufacturing intent are inferred.

## Keyboard and accessible controls

Ctrl+K opens the command palette. Search by command ID or label. Enter moves to the first parameter. Tab through the named fields. Coordinate pairs here use JSON arrays such as [80,0]. Validate checks a preview against the captured revision. Ctrl+Enter or Apply commits once. Esc cancels. The field descriptions include instructions. For example, search for draw.slot, enter [80,0] as End, [0,0] as Start and 12 as Width. Inspect its four vertices and two semicircular bulges using Ctrl+Shift+E and the entity ID. Numeric entity IDs match exactly. Other searches use substrings. The list exposes the first 200 matches. Filter to narrow the results.

Use Shift-click to toggle objects or select multiple rows in Entities. Ctrl+A in the canvas selects visible objects. Move selected accepts up to 256 entities in one atomic edit. Mixed types and layers are identified in Properties. Individual command forms accept one primary target. O, TR, EX, CO, RO and MI open offset, trim, extend, copy, rotate and mirror. M opens Move selected. UNDO reverts one edit.

PL starts a polyline. Enter ends it and Close adds the last edge. F8 constrains horizontal or vertical motion, F9 snaps to the adaptive grid and F10 tracks multiples of 45 degrees. Ortho takes precedence over polar tracking. Precision offers separate switches for nearest, perpendicular, tangent, feature and intersection candidates. Explicit typed coordinates bypass pointer snapping. Use layer.style to change freeze, printable state, stroke color, pattern, weight and opacity.

## Command coverage

Use the [command schemas](automation/api.schema.json) for examples, fields, valid ranges and recovery. All API angles are radians. The polar coordinate shortcut uses degrees.

| Tool family | Supported input |
|---|---|
| Construction | Rays and infinite lines through two points, clipped to view and omitted from fit and plots |
| Profiles | Rotated rectangles with square, round or chamfered corners, slots, polygons, straight and signed circular bulge polylines |
| Circles and arcs | Diameter, two or three points, external tangency to two circles with side choice, arc through three points or by radius |
| Curves | Rotated ellipses and elliptical arcs, quadratic and cubic Bézier, uniform Catmull–Rom interpolation and clamped rational B-splines |
| Modify | Translation, copies, rotation, uniform scaling, reflection, rectangular and polar arrays on non-annotation geometry. Transformed rectangles become polylines |
| Local edits | Vertex or control position, polyline closure, reverse a line or polyline, line length, circle or arc radius, split line or arc |
| Boundaries | Line pair fillet and chamfer. Trim or extend a supported endpoint to a line or circular boundary. Offset line, rectangle, circle or circular arc |
| Annotation | Multiline labels, leaders, linear and rotated dimensions, angular and arc length labels, point ordinates, circle callouts, hatches with circular holes |
| Driving constraints | Use constraint.set on an isolated primitive. Set value 1 for fixed, anchor, horizontal or vertical. Length, width, height, radius and diameter are positive mm. Line distanceX and distanceY are signed end minus start components in mm. Set angle in radians within one turn. Use View → Show sketch constraints (Ctrl+Shift+K) for driver and link labels. Choose remove to release one driver |

Deleting a constrained entity requires removing its drivers first. Moving a reference refreshes linked annotations. A missing or incompatible reference leaves a visible orphan and blocks plotting until repaired or removed. Review [remaining work](../ROADMAP.md).

Use layer.rename to change a non-default unlocked layer name. Use layer.remove with a different unlocked destination to reassign its geometry. Removal requires the delete permission. Layer 0 is protected. A single transaction can reassign up to 1,024 existing entities through these commands.

Use modify.bulge to change a segment’s signed curvature. Use modify.insertVertex with a segment index and a fraction between zero and one to split a straight or circular segment. On a circular segment the fraction is measured along the sweep. Use modify.removeVertex to replace adjacent straight segments with a chord. Adjacent arcs require explicit straightening before removal.

## Precision and selection

Drag left to right to enclose objects, or right to left to cross their boundaries. Shift toggles membership. F6 cycles objects at the last pick or competing snap points while drafting. Ctrl+1 fits the selection. Select a single unlocked line, rectangle, point, circle, spline or polyline and drag a square grip to edit its geometry. Escape cancels the drag. The grip release checks the original revision. Entity search also matches layer color and line pattern. Edit > Select active layer selects visible entities on that layer.

The Precision menu controls individual snap types and a 2–32 logical pixel aperture. Override next pick restricts the next point to one kind of object snap. Acquire a reference segment by moving over it before using Extension or Parallel. Discrete features have priority over a nearby projected point. A held candidate gets 1.5 pixels of preference and a 2 pixel release margin. The first 64 nearby edges participate in intersection snapping. The canvas names the chosen snap. Display precision does not change the acquired coordinates.

Tools > Define local coordinates activates a named origin and rotation. Tools > Activate local coordinates accepts World to reset. The command input, grid, polar and ortho tracking use this frame. API and palette parameters use world coordinates. REC remains an axis-aligned world rectangle. Validate and preview shows the staged geometry in the palette for supported edits. Applying, cancelling or revising parameters clears the previous preview.

Use layer.order to change the list position and layer.isolate to restrict visibility without overwriting the saved layer flags. Disable isolation to restore. The drafting query lists names, order and coordinate frames.

## Blocks and editing

Use **Block from selection** to capture geometric members and a base point. The originals stay in place. **Insert block** accepts a world point, rotation in radians and a uniform positive scale. Nested members take their insertion layer. Replacing a definition updates its instances and their parents together. Cycles, excessive nesting, locked affected layers and removal of a referenced definition cancel the transaction. Explode resolves the world transforms. Mirroring a block, attributes and mixed member styles are outside this subset.

Select entities in the drawing or list and use Ctrl+C, Ctrl+X and Ctrl+V. Include each linked source and hole with a dimension or hatch. Pasting creates new IDs, redirects associations and resolves name collisions. For automation, request the fragment query with IDs and pass its result to edit.paste with a translation in world mm.

The bracket and plan in tests/fixtures illustrate an L profile with two bores and a pair of rotated door instances. Join requires compatible endpoints. Two-point alignment maps the first point, rotates to the target direction and optionally scales the reference length. The trim and extend commands use a selected end and a finite boundary.

## Annotation

Choose an entity first, then use Ctrl+K to select an annotation command. Rotated linear measurements take an axis in radians. Angular dimensions measure a circular arc sweep. Ordinate labels give a point's X or Y in world coordinates. A center mark follows the selected circle. Leader tips are explicit model points. Symbol options are graphical aids for drafting.

Use **Format annotation** to replace display settings. For example, enter `{"precision":2,"plus":0.1,"minus":0.05,"alternate":true}` in the style field for two decimal places, unequal deviations and an inch equivalent. An override carries an [OVR] label and leaves the measurement unchanged. Text accepts multiple lines, font family, height, rotation in radians, alignment and a mask. Fonts depend on local availability.

Solid and section hatches support an outer circle, rectangle or simple closed polyline. Interior contours must be strictly inside the outer boundary without touching. The section pattern takes an origin, spacing in mm and angle in radians. The renderer increases the spacing when necessary to bound each fill to 4,097 strokes.

## Sheets and printing

Choose **Paper layout** in Ctrl+K to create or replace a named sheet. Enter paper width then height in millimetres. Examples include portrait A4 [210,297], landscape A3 [420,297] and Letter [215.9,279.4]. Set the margin, optional title, border and monochrome flag. Each view has a corner measured from paper top left, paper size, model center, scale, locked flag and hidden layer names. A scale of 0.5 plots at 1:2. To change a locked scale, first submit the same view with locked set to false. Leave a 10 mm band above the bottom margin when using a title.

Ctrl+P opens preview. The model option fits to A4 landscape and labels the result as unscaled. A named sheet uses its viewport scales. Check clipping in the preview and the printer's paper settings. Ctrl+Shift+P exports model geometry, one PDF sheet or all sheets in name order. Use repeated CLI layout options for a custom order.

```sh
cadapp-cli convert shop.cad2d shop.pdf --layout Overview --layout Detail
```

## Linked geometry

Create a named parameter such as Pitch with the formula `1 in + 4.6 mm`. Bind a line's length to `Pitch * 2` to make it 60 mm long. Set an equal link on another line with the first as **other**. Changing Pitch to `2 cm` makes both 40 mm. Edit the parameter to change a bound length. Remove the binding to free the driver before setting a direct numeric value.

Geometric links are directional. A follower can take its line direction or length from another line, take its center or radius from another circle or arc, or move its anchor onto a source anchor, line end or midpoint. A point can project onto a segment or circle. Tangency moves a circle to a segment or the outside of another circle. Ambiguous coincident centers and segment contacts beyond an endpoint fail. Remove a relation before deleting a participant. Copying a linked follower through the clipboard is rejected.

## View and command controls

Drag a zoom rectangle after Ctrl+2. Ctrl+3 recalls the previous pan, zoom or fit. The 32-entry view stack is local to the canvas. Under Tools, **Save named view** records the world center and logical pixels per mm in the drawing. Use View → Recall named view to return there. The status bar reports the cursor in the active local coordinates. Hide construction geometry under View to exclude guides from display, picks and snaps.

Use Up and Down in the command field to navigate the last 100 entries. Empty Enter in selection mode repeats a point, line, arc, circle, rectangle or chain alias. DI reports the selection's measurements in the integration panel. Select the output text to copy it.

## Groups, offsets and blends

**Group or ungroup** saves a named selection of up to 100 existing IDs. Choose Edit → Select group to select its visible members. Reuse the name to change membership or pass an empty list to remove the group. Deletion removes the ID from groups, and undo restores membership.

For a signed polyline offset, positive distance means left of travel. Inside turns intersect the shifted supports. Choose miter, round or bevel on exterior turns. Arc offsets remain circular. The command rejects collapsed or intersecting paths. Use **Polyline fillet or chamfer** on a vertex between two straight edges. Circle trim removes the sector containing the specified pick. Keep the pick clear of the center and intersections.

Query fillets with two ordered IDs and a positive radius. Solutions are tangent minor arcs sorted by center X then Y. Use the zero-based index with modify.tangentFillet to add an arc while retaining the source segments, circles or circular arcs. The separate two-line fillet command trims both selected ends.

**Angle between lines** reports the unsigned included angle of the two directed segments. Its leader points to the intersection of their supporting lines. Parallel lines have no unique intersection. **Baseline** and **Continued** use a polyline, a vertex index N starting at 1 and a measurement axis in radians. Baseline starts at vertex zero. Continued starts at N−1. Reuse the position to align successive labels. These references follow vertex indices. Review chains after inserting, removing or reversing vertices.

**Save annotation style** stores a named set of settings for reuse. Set preset on a creation command to apply a snapshot, then supply style to override individual settings. Redefining a preset affects future labels. Plain text and leaders use only the applicable text options.

Use **Edit hatch** to change an existing fill without breaking its references. Boundary loops may include bulged arcs. Nested, mutually disjoint loops toggle between holes and islands by containment depth. Up to 64 interior loops and 1,024 total boundary edges are allowed.

### Symbols and instance labels

Open Draw → Symbol library with Ctrl+Shift+B or choose `block.define` in Commands. The Symbol library offers an earth ground, a 900 mm door swing, a 10 mm across-flats hex head and an editable 150 × 30 mm drawing title. Four additional schematic blocks represent surface finish, fillet weld, a datum marker and a parallelism frame. Set the roughness, weld size and length, datum identifiers or tolerance using instance attributes. Their insertion points are the surface contact, arrow tip, datum contact and left edge of the frame respectively. Selecting a template fills the fields and shows a preview. Change the name before applying if you want to keep an existing definition. Use `draw.block` to insert it, setting position, scale and rotation. These examples are schematic and carry no manufacturing or standards certification.

Each definition can have up to 32 named text attributes. The title template uses Title, Number, Scale and Revision. Select an insertion, choose `modify.attribute` and set a tag and value. Reset removes an override so the instance follows the definition again. Removing a tag that still has overrides fails. Reset those values first. Exploding a block turns its current labels into independent text. Keep the native drawing for editable attributes. The DXF writer rejects attributed definitions.

Center snaps include arc centers outside the visible curve, including signed polyline arcs. This does not expand window selection. Ellipses support nearest, perpendicular and tangent snaps within their parameter sweep. With a line in progress, use Precision to choose a one-point override, then F6 to move between nearby candidates.

For modify.trim on a simple polyline, firstEnd can trim across several segments. Alternatively give pick on the exact portion to discard, away from the intersections. Use pick for a closed path. An interior cut in an open path keeps the original ID on the leading part and adds the trailing part on the same layer. Overlapping boundaries and ambiguous cuts fail before commit.

Use modify.stretch with unique grip indices and a displacement. Rectangle indices are min and max. Circle index 0 translates the center, index 1 alone resizes from the positive X rim. Selecting both translates the circle. For multiple objects, batch the commands. Use modify.match with fields layer to inherit the other entity's layer stroke, format to copy formatting between annotations of the same type, or both. Content and measurement overrides stay with the target.

## Hatch from separate edges

In draw.hatch, select a first edge as entity. Set boundary to an array of the remaining IDs, for example ["e4","e3","e2"]. The order and directions can differ. Use lines, circular arcs and open polylines forming one loop with up to 256 segments. Omit boundary for a circle, rectangle or closed polyline. Use holes for individual closed interior profiles. An open chain, ambiguous branch, touching hole or self-intersection fails validation. Inspect the edges with Ctrl+Shift+J. Each member stays linked, so later edits refresh the area or mark the hatch orphaned. Copy every member with the hatch.

For point-to-point driving dimensions, use constraint.link with kind offset and a dimensions object such as {"length":10,"distanceX":6}. The other point is the origin. Signed distanceX and distanceY and positive length are in mm. Angle is in radians. At most two independent restrictions can determine the displacement. A single length keeps the current direction. Supply a direction for coincident starting points. Use coincident to maintain a zero offset. To remove the link, repeat its dimensions with action remove.

Tangent supports a line following a circle or circular arc and a circle or arc following a segment, circle or arc. Lines translate perpendicular to their existing direction. Round pairs use external contact on the line of centers. The normal projection must land on the finite segment and each participating arc. For pointOn, an arc must include the radial projection. Move the follower near the desired solution before linking.

## Drawing tabs

Ctrl+N creates an independent drawing. Open, local file drops and startup paths open drawings in separate tabs. Switch with Ctrl+Tab and close the current drawing with Ctrl+W. Switching tabs disconnects the previous tab's automation session. Start a new connection from the active drawing when needed. Use Ctrl+C on a canvas selection, switch tabs and press Ctrl+Shift+V for original coordinates or Ctrl+V for a displacement.

Ctrl+S saves to the tracked native path and checks for external changes. Save As changes that path. Save a Copy leaves the active file and dirty status unchanged. New from Template assigns a new drawing identity. Imported SVG and DXF drawings have no native path and prompt on close. Open Recent stores up to ten local paths in application settings.

## Audit and repair

A red warning marks an orphaned annotation. Inspect its entity, other, boundary or holes fields. Select the annotation and search Ctrl+K for **Repair annotation reference**. Enter the previous geometry ID and a compatible replacement. Validate and preview the change before applying. The annotation keeps its ID. When several links in one hatch need repair, group the replacements into one cad_batch so the final boundary can be checked as a whole.

Use **Purge unused definitions** to review empty layers, unreferenced blocks and unused style presets. Choose a category or all, then Validate and preview. Review the names before applying. A single Undo restores the definitions. Locked and isolated layers, layer 0, layer names used in viewports and reachable nested blocks are protected. Styles are snapshots. A preset matching a current label is retained, while an overridden label may no longer match its original preset. Automation requires delete permission.

## Section patterns

Choose section for parallel lines or cross for perpendicular families. Choose custom to paste continuous rows in the PAT field. Each row supplies the angle in degrees, local X and Y, shift along the line and perpendicular spacing in millimetres. The shift leaves a continuous line unchanged. An optional header starts with an asterisk. Up to eight families and 1,024 characters are accepted. Dash sequences are unsupported.

```text
*Grid, Detail section
0,0,0,0,5
90,0,0,0,10
```

The example produces a 5 by 10 mm grid. The hatch angle rotates the grid in radians. The hatch origin translates it. Setting spacing to 2.5 scales the example to half size. Native drawings store the PAT text and recalculate the pattern on load. SVG export intersects rows with line and circular edges and alternates spans across holes and islands. It rejects excessive density above a budget of 4,096 rows divided among the families or 131,072 crossings per family. Increase the spacing and preview again. The screen and raster output cap line density at display scale.

## Linked sketch inspection

A line can use a formula for its angle. Set a named parameter such as Slope to `-45 deg`. Select the line and use Expression driver with kind angle and expression `Slope * 2`. A 40 mm line starting at the origin now ends at [0, -40]. Mixing lengths and angles in a sum or supplying a bare scalar as an angle fails validation. Direct numeric drivers still use radians.

Select a point, line, circle or arc and use View → Inspect linked sketch. The Automation panel lists the root and members, independent driver and relation counts, and remaining degrees of freedom. The calculation applies to the directed components described in [architecture](architecture.md). In the API call `cad_query` with query `component` and one seed in `ids`.

## Canvas controls

Focus Model space and use the arrow keys to pan in 48-pixel steps or + and − to zoom about the center. Wheel zoom keeps the point under the cursor fixed. Trackpads that deliver pixel scrolling pan in both directions. A native pinch zooms about its reported position. Use Previous view to undo a navigation gesture without changing drawing history. The Enter and Cancel buttons beside the command field offer the same operations as Return and Escape. Accessible clients can use Submit command input and Cancel active tool.

View → Appearance offers a platform theme preference and a separate light, dark or custom canvas color. Platform support for theme overrides varies. True lineweights scales the layer width in millimetres by the current pixels per millimetre, bounded to 1–4,096 logical pixels. The display uses a contrasting foreground when layer and background lightness are close. Canvas preferences apply to this tab and become defaults for future drawings. Plotted colors and paper widths are independent of these settings.

## Curve selection and editing

Intersection snaps, crossing windows and `cad_query` intersections accept a finite line against rotated full or partial ellipses and positive-weight clamped splines. Straight polyline edges and exploded rectangle sides use the same calculation. Ellipse contacts solve the normal projection analytically. Spline contacts use the signed distance numerator on each rational Bézier span, partition at derivative roots and bisect sign changes for up to 64 iterations. The distance check uses the model point tolerance in millimetres. Unsupported curve pairs return UNSUPPORTED_ENTITY in a query. Reduce the selection if its curve work exceeds 16,384 control points across edge pairs.

Split takes a fraction strictly between zero and one. For ellipses it divides the parameter sweep. For splines it divides the knot interval and inserts the knot in homogeneous coordinates. Both pieces keep their rational weights and degree. The first piece retains its ID. Use Reverse on a spline to reverse traversal without changing its locus. Undo restores the original curve.

## Dimension chains and presentation

For a continued or baseline dimension select one polyline first. In the command palette choose Dimension endpoints to preview a pair of indexed vertices, then set the axis and label position. Edit style fields opens a form for font, height, angle, arrows and the applicable precision, tolerance, prefix, suffix and override fields. Blank fields inherit defaults. Saved styles can be selected for new annotations or copied into an existing annotation. The style form changes the pending request only. Validate and preview before applying. Cancel closes the form without modifying the drawing.

## Point loops

Use Link geometry with kind offset between points. For a 3–4–5 triangle, create points near (0,0), (5,1) and (5,4). Fix the first point. In one batch constrain the second relative to the first with length 4 and distanceY 0, the third relative to the second with length 3, and the first relative to the third with length 5. The positive branch converges near (4,0) and (4,3). Query component from any member to check the remaining freedoms. A closed point component reports cyclic true and uses its lowest loop ID as the representative. Avoid near-collinear starting positions. To recover from a singular solve, remove a dependent driver or adjust the initial points before closing the loop.

## Desktop tool access

Use View → Toolbars to show Profiles, Modify, Annotation or Constraints. Set a key under Edit → Drafting shortcuts. Choose an unused F2–F12 or Ctrl+Shift with a letter (Command+Shift on Mac). Existing workspace bindings and standard editing shortcuts are reserved. Clear the field to remove a binding. The application saves these preferences across sessions.

In the entity filter use exact matches such as `layer=0`, `type=line`, `color=#e6f3ff` or `linetype=continuous`. Enter selects the first visible match. Copy properties copies its displayed data.

## Dimension display and paper editing

In Edit style fields choose open, filled or tick arrowheads. The limits tolerance option prints nominal plus the upper deviation and nominal minus the lower deviation. Deviations are nonnegative. Decimal commas affect displayed numbers only. Measured geometry, JSON numbers and coordinate input remain unchanged. Angular deviations are in degrees. Manual overrides retain the OVR marker.

In Paper layout, load a saved sheet or name a new one. The size picker covers portrait and landscape A0–A5, Letter and Legal. Custom paper dimensions remain editable. Edit viewports sets each rectangle's paper corner, size, model center, scale, scale lock and hidden layers. Overlapping viewports are permitted. To rescale a locked view, first commit the sheet with that view unlocked and its scale unchanged. The editor validates the new sheet in preview. Apply commits it as one undoable operation.

In Link geometry, choose two points and check the Entity and Other IDs. Edit point offsets accepts signed X and Y distances, length and angle in radians. Leave an unconstrained field blank. The direction is from Other to Entity. Check the preview for redundant or incompatible dimensions before applying.

Save annotation style offers ISO-inspired metric and ANSI-inspired dual-unit starting points. Both are editable examples. Check values, drawing scale and project conventions before use. Neither template carries standards certification.
