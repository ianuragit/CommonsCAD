# Command access

Each command is available through Ctrl+K using its ID. The desktop column lists another entry point. The CLI and MCP columns use the same API 1 method. Inspect the input with cad_describe. The examples in the registry assume the indicated fixture.

| Command | Desktop | CLI | MCP | Permission | Fixture |
|---|---|---|---|---|---|
| annotate.dimension.aligned | Tools > aligned dimension | cad_execute | cad_execute | edit | draw.line |
| annotate.dimension.angle | Tools > Angle between lines | cad_execute | cad_execute | edit | corner |
| annotate.dimension.angular | Tools > angular dimension | cad_execute | cad_execute | edit | draw.arc |
| annotate.dimension.arcLength | Tools > arcLength dimension | cad_execute | cad_execute | edit | draw.arc |
| annotate.dimension.baseline | Tools > baseline dimension | cad_execute | cad_execute | edit | draw.polyline |
| annotate.dimension.continued | Tools > continued dimension | cad_execute | cad_execute | edit | draw.polyline |
| annotate.dimension.diameter | Tools > diameter dimension | cad_execute | cad_execute | edit | draw.circle |
| annotate.dimension.horizontal | Tools > horizontal dimension | cad_execute | cad_execute | edit | draw.line |
| annotate.dimension.ordinateX | Tools > ordinateX dimension | cad_execute | cad_execute | edit | draw.point |
| annotate.dimension.ordinateY | Tools > ordinateY dimension | cad_execute | cad_execute | edit | draw.point |
| annotate.dimension.radius | Tools > radius dimension | cad_execute | cad_execute | edit | draw.circle |
| annotate.dimension.rotated | Tools > rotated dimension | cad_execute | cad_execute | edit | draw.line |
| annotate.dimension.vertical | Tools > vertical dimension | cad_execute | cad_execute | edit | draw.line |
| block.capture | Tools > Block from selection | cad_execute | cad_execute | edit | draw.line |
| block.define | Tools > Define or edit block | cad_execute | cad_execute | edit | blank |
| block.duplicate | Tools > Duplicate definition | cad_execute | cad_execute | edit | block.define |
| block.remove | Tools > Remove unused block | cad_execute | cad_execute | delete | block.define |
| block.rename | Tools > Rename block | cad_execute | cad_execute | edit | block.define |
| constraint.bind | Tools > Expression driver | cad_execute | cad_execute | edit | draw.line |
| constraint.link | Tools > Link geometry | cad_execute | cad_execute | edit | corner |
| constraint.set | Tools > Driving constraint | cad_execute | cad_execute | edit | draw.line |
| document.purge | Tools > Purge unused definitions | cad_execute | cad_execute | delete | layer.set |
| draw.arc | A | cad_execute | cad_execute | edit | blank |
| draw.bezier | Tools > Bézier curve | cad_execute | cad_execute | edit | blank |
| draw.block | Tools > Insert block | cad_execute | cad_execute | edit | block.define |
| draw.centerMark | Tools > Center mark | cad_execute | cad_execute | edit | draw.circle |
| draw.circle | C | cad_execute | cad_execute | edit | blank |
| draw.diameter | Tools > Circle by diameter | cad_execute | cad_execute | edit | blank |
| draw.directed | Tools > Parallel or perpendicular line | cad_execute | cad_execute | edit | blank |
| draw.ellipse | Tools > Ellipse or elliptical arc | cad_execute | cad_execute | edit | blank |
| draw.fit | Tools > Fit spline | cad_execute | cad_execute | edit | blank |
| draw.hatch | Tools > Hatch | cad_execute | cad_execute | edit | draw.rectangle |
| draw.holeCallout | Tools > Hole callout | cad_execute | cad_execute | edit | draw.circle |
| draw.leader | Tools > Leader and symbols | cad_execute | cad_execute | edit | blank |
| draw.line | L | cad_execute | cad_execute | edit | blank |
| draw.point | P | cad_execute | cad_execute | edit | blank |
| draw.polarLine | Tools > Line by length and angle | cad_execute | cad_execute | edit | blank |
| draw.polygon | Tools > Regular polygon | cad_execute | cad_execute | edit | blank |
| draw.polyline | Tools > Polyline | cad_execute | cad_execute | edit | blank |
| draw.profile | Tools > Rectangle by size | cad_execute | cad_execute | edit | blank |
| draw.radiusArc | Tools > Arc by radius | cad_execute | cad_execute | edit | blank |
| draw.ray | Tools > Construction ray | cad_execute | cad_execute | edit | blank |
| draw.rectangle | REC | cad_execute | cad_execute | edit | blank |
| draw.slot | Tools > Slot | cad_execute | cad_execute | edit | blank |
| draw.spline | Tools > B-spline or NURBS | cad_execute | cad_execute | edit | blank |
| draw.tangent | Tools > Tangent line to circle | cad_execute | cad_execute | edit | blank |
| draw.tangentCircle | Tools > Tangent circle by radius | cad_execute | cad_execute | edit | blank |
| draw.text | Tools > Text | cad_execute | cad_execute | edit | blank |
| draw.threePoint | Tools > Three-point circle | cad_execute | cad_execute | edit | blank |
| draw.threePointArc | Tools > Three-point arc | cad_execute | cad_execute | edit | blank |
| draw.twoPoint | Tools > Circle by two points | cad_execute | cad_execute | edit | blank |
| draw.xline | Tools > Construction line | cad_execute | cad_execute | edit | blank |
| edit.paste | Tools > Paste geometry | cad_execute | cad_execute | edit | blank |
| group.set | Tools > Group or ungroup | cad_execute | cad_execute | edit | draw.line |
| layer.isolate | Tools > Isolate or restore layers | cad_execute | cad_execute | edit | blank |
| layer.order | Tools > Reorder layer | cad_execute | cad_execute | edit | blank |
| layer.remove | Tools > Remove layer | cad_execute | cad_execute | delete | layer.set |
| layer.rename | Tools > Rename layer | cad_execute | cad_execute | edit | layer.set |
| layer.set | New layer | cad_execute | cad_execute | edit | blank |
| layer.style | Tools > Layer properties | cad_execute | cad_execute | edit | blank |
| layout.define | Tools > Paper layout | cad_execute | cad_execute | edit | blank |
| modify.align | Tools > Align by reference | cad_execute | cad_execute | edit | draw.line |
| modify.annotation | Tools > Format annotation | cad_execute | cad_execute | edit | draw.text |
| modify.array | Tools > Rectangular array | cad_execute | cad_execute | edit | draw.line |
| modify.attribute | Tools > Block attribute | cad_execute | cad_execute | edit | draw.block |
| modify.bulge | Tools > Edit circular segment | cad_execute | cad_execute | edit | draw.polyline |
| modify.chamfer | Tools > Chamfer | cad_execute | cad_execute | edit | corner |
| modify.close | Tools > Open or close polyline | cad_execute | cad_execute | edit | draw.polyline |
| modify.copy | Tools > Copy | cad_execute | cad_execute | edit | draw.line |
| modify.delete | Tools > Delete | cad_execute | cad_execute | delete | draw.line |
| modify.explode | Tools > Explode geometry | cad_execute | cad_execute | edit | draw.polyline |
| modify.extend | Tools > Extend line | cad_execute | cad_execute | edit | modify.extend |
| modify.fillet | Tools > Fillet | cad_execute | cad_execute | edit | corner |
| modify.hatch | Tools > Edit hatch | cad_execute | cad_execute | edit | draw.hatch |
| modify.insertVertex | Tools > Insert polyline vertex | cad_execute | cad_execute | edit | draw.polyline |
| modify.join | Tools > Join to new polyline | cad_execute | cad_execute | edit | modify.join |
| modify.layer | Tools > Change layer | cad_execute | cad_execute | edit | draw.line |
| modify.length | Tools > Set length | cad_execute | cad_execute | edit | draw.line |
| modify.match | Tools > Match properties | cad_execute | cad_execute | edit | corner |
| modify.mirror | Tools > Mirror | cad_execute | cad_execute | edit | draw.line |
| modify.move | Move selected | cad_execute | cad_execute | edit | draw.line |
| modify.offset | Tools > Offset | cad_execute | cad_execute | edit | draw.line |
| modify.polarArray | Tools > Polar array | cad_execute | cad_execute | edit | draw.line |
| modify.polyCorner | Tools > Polyline fillet or chamfer | cad_execute | cad_execute | edit | draw.polyline |
| modify.radius | Tools > Set radius | cad_execute | cad_execute | edit | draw.circle |
| modify.reassociate | Tools > Repair annotation reference | cad_execute | cad_execute | edit | draw.hatch |
| modify.removeVertex | Tools > Remove polyline vertex | cad_execute | cad_execute | edit | draw.polyline |
| modify.reverse | Tools > Reverse | cad_execute | cad_execute | edit | draw.line |
| modify.rotate | Tools > Rotate | cad_execute | cad_execute | edit | draw.line |
| modify.scale | Tools > Scale | cad_execute | cad_execute | edit | draw.line |
| modify.split | Tools > Split | cad_execute | cad_execute | edit | draw.line |
| modify.stretch | Tools > Stretch selected grips | cad_execute | cad_execute | edit | draw.line |
| modify.tangentFillet | Tools > Tangent fillet | cad_execute | cad_execute | edit | corner |
| modify.text | Tools > Edit text | cad_execute | cad_execute | edit | draw.text |
| modify.trim | Tools > Trim to boundary | cad_execute | cad_execute | edit | modify.trim |
| modify.vertex | Tools > Edit vertex | cad_execute | cad_execute | edit | draw.line |
| parameter.define | Tools > Named parameter | cad_execute | cad_execute | edit | blank |
| style.define | Tools > Save annotation style | cad_execute | cad_execute | edit | blank |
| ucs.activate | Tools > Activate local coordinates | cad_execute | cad_execute | edit | blank |
| ucs.define | Tools > Define local coordinates | cad_execute | cad_execute | edit | blank |
| view.define | Tools > Save named view | cad_execute | cad_execute | edit | blank |
