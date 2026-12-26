#include "registry.h"
#include "symbols.h"
#include "workflows.h"
namespace cad {
Obj type(QString name) { return {{"type", name}}; }
Obj object(Obj props, Arr required) {
    return {{"type", "object"},
            {"properties", props},
            {"required", required},
            {"additionalProperties", false}};
}
Obj choice(QStringList values) {
    return {{"type", "string"}, {"enum", Arr::fromStringList(values)}};
}
void validate(Value v, Obj rule, QString path) {
    if (rule.contains("oneOf")) {
        auto options = rule["oneOf"].toArray();
        validate(v, options.at(v.isObject() ? 1 : 0).toObject(), path);
        return;
    }
    QString kind = rule["type"].toString();
    if (rule.contains("enum"))
        require(rule["enum"].toArray().contains(v), path);
    if (kind == "object") {
        require(v.isObject(), path);
        auto props = rule["properties"].toObject();
        auto data = v.toObject();
        for (auto key : rule["required"].toArray())
            require(data.contains(key.toString()), path + key.toString(), "MISSING_ARGUMENT");
        for (auto it = data.begin(); it != data.end(); ++it) {
            require(props.contains(it.key()) || rule["additionalProperties"].toBool(true),
                    path + it.key());
            validate(it.value(), props[it.key()].toObject(), path + it.key() + ".");
        }
    } else if (kind == "array") {
        auto a = v.toArray();
        require(v.isArray() && a.size() >= rule["minItems"].toInt() &&
                    a.size() <= rule["maxItems"].toInt(1000),
                path);
        for (int i = 0; i < a.size(); ++i)
            validate(a[i], rule["items"].toObject(), path + QString::number(i) + ".");
    } else if (kind == "string")
        require(v.isString() && v.toString().size() >= rule["minLength"].toInt() &&
                    v.toString().size() <= rule["maxLength"].toInt(1024),
                path);
    else if (kind == "integer" || kind == "number") {
        double n = v.toDouble();
        require(v.isDouble() && (kind != "integer" || n == v.toInt()) &&
                    n >= rule["minimum"].toDouble(-1e12) && n <= rule["maximum"].toDouble(1e12),
                path);
    } else if (kind == "boolean")
        require(v.isBool(), path);
}
static const QMap<QString, QString> remedies = {
    {"PATH_NOT_GRANTED",
     "Choose an unused destination in an existing directory and request a fresh file grant."},
    {"FILE_CONFLICT", "The drawing changed on disk or another writer holds the file. Save a copy "
                      "under a new name and review changes before replacing it."},
    {"UNSUPPORTED_ENTITY", "Check the supported entity types for this operation in cad_describe."},
    {"INVALID_EXPRESSION",
     "Use lengths in mm, cm, m or in, angles in deg or rad and dimensionless "
     "factors. Add only like quantities. Only distanceX and distanceY accept signed lengths."},
    {"DEPENDENCY_CYCLE",
     "Remove the link or expression that depends on itself directly or through other members."},
    {"CONSTRAINT_CONFLICT", "Query constraints on the indicated entity. Change or remove the "
                            "conflicting driver before retrying."},
    {"REDUNDANT_CONSTRAINT",
     "The driver duplicates an existing restriction. Keep only one independent driver."},
    {"INVALID_REGION", "Close one simple loop. Check for gaps, branches, duplicate edges and "
                       "crossings. Include only non-touching interior "
                       "loops. Nested loops alternate void and material."},
    {"HIDDEN_LAYER", "Make the layer visible and thaw it before isolating it."},
    {"DISCONNECTED",
     "Join endpoints within model tolerance. Reverse or trim the source before retrying."},
    {"BLOCK_REFERENCE", "Check the block name. Define referenced blocks first and remove all uses "
                        "before deleting a definition."},
    {"BLOCK_CYCLE", "Remove the nested reference that points back to this definition."},
    {"INCOMPLETE_SELECTION", "Include linked geometry, every boundary member and every hatch hole "
                             "with the selected annotation."},
    {"DXF_UNITS",
     "Choose drawing units or use convert --input-units mm, cm, m or in for unitless DXF."},
    {"LOSSY_EXPORT", "Repair orphaned references or choose a supported lossless format."},
    {"UI_BUSY", "Attach to a desktop drawing to query UI state. Wait for the owner to close any "
                "modal dialog and inspect the revision before editing."},
    {"LOCKED_LAYER", "Choose an unlocked layer. Ask the owner before unlocking."},
    {"FILE_ERROR",
     "Choose a readable drawing or a fresh writable destination. Existing output is protected."},
    {"INVALID_ARGUMENT", "Check the field type, range and spelling against cad_describe."},
    {"MISSING_ARGUMENT", "Supply the required field and retry."},
    {"UNKNOWN_COMMAND", "List commands with cad_describe."},
    {"UNSUPPORTED_VERSION", "Use API 1."},
    {"PERMISSION_DENIED", "Ask the owner for a new session with the required scope."},
    {"DOCUMENT_NOT_FOUND", "Get a current document handle from cad_session."},
    {"DEGENERATE_GEOMETRY", "Use distinct points and positive lengths above tolerance."},
    {"STALE_REVISION", "Query changes since baseRev and review before resubmitting."},
    {"OUTCOME_UNKNOWN", "Connection lost during a write. After fresh approval query receipt with "
                        "the previous session and requestId. Inspect changes before any retry."},
    {"CANCELLED", "No change committed. Inspect current revision before starting a new request."},
    {"RESYNC_REQUIRED", "Refresh summary and start a new query."},
    {"RESOURCE_LIMIT", "Reduce the input size or split the work."},
    {"RESPONSE_TOO_LARGE", "Reduce limit or project fewer fields."},
    {"REQUEST_ID_CONFLICT", "Choose a fresh requestId for a new operation."},
    {"APPROVAL_REQUIRED", "Review the current history entry with the drawing owner."}};
Obj error(Failure f) {
    Obj e{{"code", f.code},
          {"message", QString(f.code).replace('_', ' ').toLower()},
          {"remedy", remedies.value(f.code)},
          {"guide", "cadapp://errors/" + f.code}};
    if (!f.field.isEmpty())
        e["field"] = f.field.left(128);
    if (f.step >= 0)
        e["step"] = f.step;
    return {{"ok", false}, {"error", e}};
}
QString guide() {
    return "CommonsCAD API 1. Model space in mm, X right, Y up, angles CCW radians. Start with "
           "cad_session. List IDs with cad_describe {}. Load needed schemas via cad_describe "
           "{command}. Use cad_query "
           "summary before edits. Owner grants inspect or edit at launch. Use doc, current baseRev "
           "and a fresh requestId for each edit. Preview with mode preview, commit explicitly with "
           "mode commit. cad_batch is one undo step. Verify with changes or entities. For "
           "cad_history undo supply expected undoId. On stale revision inspect changes first. "
           "Follow error.guide via cad_guide. External clients may transmit drawing data to their "
           "provider.";
}
static Obj arrayOf(Obj item, int minimum, int maximum) {
    return {{"type", "array"}, {"items", item}, {"minItems", minimum}, {"maxItems", maximum}};
}
static Obj text() { return {{"type", "string"}, {"minLength", 1}, {"maxLength", 96}}; }
static Obj numeric() { return {{"type", "number"}, {"minimum", -1e9}, {"maximum", 1e9}}; }
static Obj pointRule() { return arrayOf(numeric(), 2, 2); }
static Obj buildCommands() {
    Obj result;
    auto add = [&](QString name, QString instructions, Obj props, Obj example) {
        auto required = Arr::fromStringList(props.keys());
        if (name.startsWith("draw.") || name.startsWith("annotate."))
            props["layer"] = text();
        result[name] =
            Obj{{"name", name},
                {"version", 1},
                {"units", "mm"},
                {"permission", "edit"},
                {"effect", "create one entity"},
                {"instructions", instructions},
                {"preconditions", "Current doc and baseRev; model bounds +/- 1e9 mm"},
                {"inputSchema", object(props, required)},
                {"example", Obj{{"command", name}, {"args", example}}},
                {"outputSchema", object({{"entityId", text()}}, {"entityId"})},
                {"errors", Arr{"INVALID_ARGUMENT", "MISSING_ARGUMENT", "DEGENERATE_GEOMETRY",
                               "STALE_REVISION", "PERMISSION_DENIED", "LOCKED_LAYER"}},
                {"recovery", "Read cadapp://errors/{code}; verify with cad_query entities."}};
    };
    add("draw.point", "Pick a point or enter x,y in mm. Esc cancels.", {{"position", pointRule()}},
        {{"position", Arr{0, 0}}});
    add("draw.arc",
        "Pick center, start and end direction. API uses radius in mm and startAngle within one "
        "turn and positive counterclockwise sweep below one turn, both in radians. Esc cancels.",
        {{"center", pointRule()},
         {"radius", numeric()},
         {"startAngle", numeric()},
         {"sweep", numeric()}},
        {{"center", Arr{0, 0}}, {"radius", 5}, {"startAngle", 0}, {"sweep", 1.5707963267948966}});
    add("draw.line", "Pick start then a distinct end or enter x,y in mm. Esc cancels.",
        {{"start", pointRule()}, {"end", pointRule()}},
        {{"start", Arr{0, 0}}, {"end", Arr{30, 40}}});
    add("draw.rectangle",
        "Pick opposite corners. For API input min must be below and left of max. Esc cancels.",
        {{"min", pointRule()}, {"max", pointRule()}}, {{"min", Arr{0, 0}}, {"max", Arr{100, 50}}});
    add("draw.circle", "Pick center then rim or enter positive radius in mm. Esc cancels.",
        {{"center", pointRule()}, {"radius", numeric()}}, {{"center", Arr{10, 10}}, {"radius", 5}});
    auto form = [&](QString id, QString title, QString guide, Obj props, Obj example,
                    bool native = false) {
        add(id, guide, props, example);
        auto entry = result[id].toObject();
        entry["form"] = title;
        entry["native"] = native;
        result[id] = entry;
    };
    auto p = pointRule(), n = numeric();
    Arr o{0, 0}, a{20, 0}, b{20, 10}, c{0, 10};
    for (bool ray : {true, false})
        form(ray ? "draw.ray" : "draw.xline", ray ? "Construction ray" : "Construction line",
             "Enter start and a second distinct point to define direction. Construction geometry "
             "is excluded from plot and fit.",
             {{"start", p}, {"end", p}}, {{"start", o}, {"end", b}}, true);
    form("draw.tangentCircle", "Tangent circle by radius",
         "Enter centers and positive radii of two reference circles. Specify the new radius and "
         "left or right of the directed center line. Only external tangency is supported.",
         {{"first", p},
          {"second", p},
          {"firstRadius", n},
          {"secondRadius", n},
          {"radius", n},
          {"side", choice({"left", "right"})}},
         {{"first", o},
          {"second", a},
          {"firstRadius", 5},
          {"secondRadius", 5},
          {"radius", 8},
          {"side", "left"}});
    form(
        "block.define", "Define or edit block",
        "Choose a symbol template or read a resource under cadapp://symbols/ such as finish, "
        "filletWeld, datum, parallelism or title. Supply a "
        "base point and 1–128 native geometric members without layer or ID. Nested blocks "
        "must exist. Optional attributes declare tag, default value, position, height and rotation "
        "in radians. Replacing the definition updates all instances. Query blocks for definitions.",
        {{"name", text()}, {"base", p}, {"members", arrayOf(type("object"), 1, 128)}},
        {{"name", "Pin"},
         {"base", o},
         {"attributes", Arr{Obj{{"tag", "ID"},
                                {"position", Arr{0, 7}},
                                {"height", 2},
                                {"rotation", 0},
                                {"value", "P1"}}}},
         {"members", Arr{Obj{{"type", "circle"}, {"center", o}, {"radius", 5}},
                         Obj{{"type", "line"}, {"start", Arr{-6, 0}}, {"end", Arr{6, 0}}}}}});
    form("block.capture", "Block from selection",
         "Enter existing geometry IDs and a base point. Sources stay in place. Members inherit the "
         "insertion layer. Reusing the name replaces the definition.",
         {{"name", text()}, {"base", p}, {"ids", arrayOf(text(), 1, 128)}},
         {{"name", "Pin"}, {"base", o}, {"ids", Arr{"e1"}}});
    form("block.duplicate", "Duplicate definition",
         "Copy an existing block definition under an unused name.",
         {{"name", text()}, {"destination", text()}}, {{"name", "Pin"}, {"destination", "Pin2"}});
    form("block.rename", "Rename block",
         "Choose an unused name. References in nested definitions and on unlocked layers follow "
         "the new name.",
         {{"name", text()}, {"destination", text()}}, {{"name", "Pin"}, {"destination", "Shaft"}});
    form("block.remove", "Remove unused block",
         "Delete an unused definition with a delete grant. Referenced definitions are protected.",
         {{"name", text()}}, {{"name", "Pin"}});
    form("draw.block", "Insert block",
         "Choose an existing block, world insertion point, positive scale and counterclockwise "
         "rotation in radians. Members inherit the insertion layer. Supply tag and value pairs in "
         "attributes to override defaults.",
         {{"name", text()}, {"position", p}, {"angle", n}, {"scale", n}},
         {{"name", "Pin"}, {"position", a}, {"angle", 0}, {"scale", 1}}, true);
    for (QString id : {"block.define", "block.capture", "block.duplicate", "block.rename",
                       "block.remove", "draw.block"}) {
        auto entry = result[id].toObject();
        if (id != "block.define") {
            entry["fixture"] = id == "block.capture" ? "draw.line" : "block.define";
            entry["preconditions"] = "Run the listed fixture first for this example.";
        }
        if (id == "block.remove")
            entry["permission"] = "delete";
        if (id != "draw.block") {
            entry["effect"] = entry["form"];
            entry["outputSchema"] = object({{"name", text()}}, {"name"});
        }
        result[id] = entry;
    }
    form("edit.paste", "Paste geometry",
         "Use a native fragment from the fragment query with its source IDs, layers and blocks. "
         "Supply displacement in world mm. Changed IDs are assigned automatically.",
         {{"fragment", type("object")}, {"delta", p}},
         {{"fragment", Obj{{"geometry", Arr{Obj{{"id", "e1"}, {"type", "point"}, {"position", o}}}},
                           {"layers", Obj{{"0", Obj{{"visible", true}, {"locked", false}}}}},
                           {"blocks", Obj{}}}},
          {"delta", a}});
    form("draw.bezier", "Bézier curve",
         "Enter three quadratic or four cubic control points in order.",
         {{"controls", arrayOf(p, 3, 4)}}, {{"controls", Arr{o, c, b, a}}});
    form("draw.fit", "Fit spline",
         "Enter distinct ordered interpolation points for a uniform Catmull–Rom cubic with "
         "one-sided end tangents.",
         {{"points", arrayOf(p, 2, 40)}}, {{"points", Arr{o, b, Arr{30, 0}}}});
    form("draw.spline", "B-spline or NURBS",
         "Use degree 1–7, one positive weight per control and n+degree+1 sorted knots. Repeat end "
         "knots degree+1 times. Use all ones for polynomial curves.",
         {{"controls", arrayOf(p, 2, 128)},
          {"degree", Obj{{"type", "integer"}, {"minimum", 1}, {"maximum", 7}}},
          {"weights", arrayOf(n, 2, 128)},
          {"knots", arrayOf(n, 4, 136)}},
         {{"controls", Arr{Arr{1, 0}, Arr{1, 1}, Arr{0, 1}}},
          {"degree", 2},
          {"weights", Arr{1, 0.7071067811865476, 1}},
          {"knots", Arr{0, 0, 0, 1, 1, 1}}},
         true);
    form("draw.polyline", "Polyline",
         "Enter ordered [x,y] vertices. Leave bulges empty for straight segments or supply one "
         "signed tan(sweep/4) per segment.",
         {{"vertices", arrayOf(p, 2, 256)},
          {"bulges", arrayOf(n, 0, 256)},
          {"closed", type("boolean")}},
         {{"vertices", Arr{o, a, b}}, {"closed", false}, {"bulges", Arr{}}}, true);
    form("draw.ellipse", "Ellipse or elliptical arc",
         "Enter center, two positive radii and rotation in radians. Start and positive sweep are "
         "parametric angles. A full turn is 6.283185307179586.",
         {{"center", p}, {"rx", n}, {"ry", n}, {"angle", n}, {"startAngle", n}, {"sweep", n}},
         {{"center", o},
          {"rx", 20},
          {"ry", 10},
          {"angle", 0},
          {"startAngle", 0},
          {"sweep", 6.283185307179586}},
         true);
    form("draw.polygon", "Regular polygon",
         "Radius reaches a vertex or a side midpoint. Rotation is the direction to the first "
         "vertex in radians.",
         {{"center", p},
          {"radius", n},
          {"sides", Obj{{"type", "integer"}, {"minimum", 3}, {"maximum", 256}}},
          {"angle", n},
          {"radiusTo", choice({"vertex", "side"})}},
         {{"center", o}, {"radius", 10}, {"sides", 6}, {"angle", 0}, {"radiusTo", "vertex"}});
    form("draw.slot", "Slot",
         "Specify distinct end centers and positive overall width. End caps are semicircles.",
         {{"start", p}, {"end", p}, {"width", n}}, {{"start", o}, {"end", a}, {"width", 6}});
    form("draw.profile", "Rectangle by size",
         "Use lower left origin, positive width and height, rotation in radians and corner size "
         "less than half the shorter side.",
         {{"origin", p},
          {"width", n},
          {"height", n},
          {"angle", n},
          {"corner", choice({"square", "round", "chamfer"})},
          {"size", n}},
         {{"origin", o},
          {"width", 100},
          {"height", 50},
          {"angle", 0},
          {"corner", "round"},
          {"size", 5}});
    form("draw.diameter", "Circle by diameter", "Specify center and a positive diameter.",
         {{"center", p}, {"diameter", n}}, {{"center", o}, {"diameter", 20}});
    form("draw.twoPoint", "Circle by two points", "Enter opposite endpoints of the diameter.",
         {{"start", p}, {"end", p}}, {{"start", o}, {"end", a}});
    for (auto id : {"draw.threePoint", "draw.threePointArc"})
        form(id, QString(id).endsWith("Arc") ? "Three-point arc" : "Three-point circle",
             "Enter three distinct non-collinear points. Arc goes through the middle point.",
             {{"start", p}, {"through", p}, {"end", p}},
             {{"start", o}, {"through", a}, {"end", b}});
    form("draw.radiusArc", "Arc by radius",
         "Provide endpoints and radius at least half the chord. Choose which side of the directed "
         "chord contains the center.",
         {{"start", p}, {"end", p}, {"radius", n}, {"centerSide", choice({"left", "right"})}},
         {{"start", o}, {"end", a}, {"radius", 15}, {"centerSide", "left"}});
    form("draw.polarLine", "Line by length and angle",
         "Use positive length and angle in radians. Zero is horizontal and pi/2 is vertical.",
         {{"start", p}, {"length", n}, {"angle", n}}, {{"start", o}, {"length", 10}, {"angle", 0}});
    form("draw.directed", "Parallel or perpendicular line",
         "Specify the two reference points, origin and signed length along the chosen direction.",
         {{"start", p},
          {"from", p},
          {"to", p},
          {"length", n},
          {"direction", choice({"parallel", "perpendicular"})}},
         {{"start", c}, {"from", o}, {"to", a}, {"length", 20}, {"direction", "parallel"}});
    form("draw.tangent", "Tangent line to circle",
         "Specify a start outside the circle and select the side relative to the center-to-start "
         "vector.",
         {{"start", p}, {"center", p}, {"radius", n}, {"side", choice({"left", "right"})}},
         {{"start", a}, {"center", o}, {"radius", 5}, {"side", "left"}});
    add("layer.set",
        "Create or update a layer by name. Set visibility and lock explicitly. Only the desktop "
        "can unlock.",
        {{"name", text()}, {"visible", type("boolean")}, {"locked", type("boolean")}},
        {{"name", "Detail"}, {"visible", true}, {"locked", false}});
    form("document.purge", "Purge unused definitions",
         "Preview the names before applying. Keep locked, isolated, viewport and occupied layers, "
         "nested blocks in use and presets matching an annotation. Requires delete access. Undo "
         "restores all definitions.",
         {{"category", choice({"layers", "blocks", "styles", "all"})}}, {{"category", "layers"}});
    {
        auto rule = result["document.purge"].toObject();
        rule["fixture"] = "layer.set";
        rule["permission"] = "delete";
        rule["preconditions"] = "Delete access. Example assumes an empty Detail layer.";
        rule["effect"] = "Remove unused definitions and return their names grouped by category.";
        auto names = arrayOf(text(), 0, 128);
        rule["outputSchema"] = object({{"layers", names}, {"styles", names}, {"blocks", names}},
                                      {"layers", "styles", "blocks"});
        result["document.purge"] = rule;
    }
    auto layer = result["layer.set"].toObject();
    layer["effect"] = "set layer flags";
    layer["outputSchema"] = object({{"layer", text()}}, {"layer"});
    result["layer.set"] = layer;
    for (bool remove : {false, true}) {
        QString id = remove ? "layer.remove" : "layer.rename";
        QString instructions = remove ? "Reassign all entities to the destination and remove the "
                                        "old layer. Requires a delete grant. Layer 0 is protected."
                                      : "Rename an unlocked layer other than 0, updating its "
                                        "entities. The destination name must be unused.";
        form(id, remove ? "Remove layer" : "Rename layer", instructions,
             {{"name", text()}, {"destination", text()}},
             {{"name", "Detail"}, {"destination", remove ? "0" : "Notes"}});
        auto entry = result[id].toObject();
        entry["effect"] = instructions;
        entry["fixture"] = "layer.set";
        entry["preconditions"] =
            "Unlocked source layer. Example uses Detail created with layer.set.";
        entry["outputSchema"] = layer["outputSchema"];
        if (remove)
            entry["permission"] = "delete";
        result[id] = entry;
    }
    form(
        "layer.order", "Reorder layer",
        "Move an existing layer in the layer list to a zero-based index. Query drafting for order.",
        {{"name", text()}, {"index", Obj{{"type", "integer"}, {"minimum", 0}, {"maximum", 127}}}},
        {{"name", "0"}, {"index", 0}});
    form("layer.isolate", "Isolate or restore layers",
         "Enable to show only one visible unfrozen layer. Disable to restore the existing "
         "visibility flags.",
         {{"name", text()}, {"enabled", type("boolean")}}, {{"name", "0"}, {"enabled", true}});
    Obj viewport = object({{"corner", p},
                           {"size", p},
                           {"center", p},
                           {"scale", Obj{{"type", "number"}, {"minimum", .001}, {"maximum", 100}}},
                           {"hidden", arrayOf(text(), 0, 128)},
                           {"locked", type("boolean")}},
                          {"corner", "size", "center", "scale", "hidden", "locked"});
    form("layout.define", "Paper layout",
         "Enter paper [width,height] and margin in mm. Each viewport takes paper top-left corner, "
         "size, world center, paper/model scale, hidden layer names and a scale lock. Unlock "
         "before rescaling. Reserve 10 mm for a title.",
         {{"name", text()},
          {"paper", p},
          {"margin", n},
          {"title", Obj{{"type", "string"}, {"maxLength", 96}}},
          {"border", type("boolean")},
          {"mono", type("boolean")},
          {"views", arrayOf(viewport, 1, 8)}},
         {{"name", "A4"},
          {"paper", Arr{297, 210}},
          {"margin", 10},
          {"title", "DETAIL A"},
          {"border", true},
          {"mono", false},
          {"views", Arr{Obj{{"corner", Arr{12, 12}},
                            {"size", Arr{273, 176}},
                            {"center", Arr{50, 25}},
                            {"scale", 1},
                            {"hidden", Arr{}},
                            {"locked", true}}}}});
    form("group.set", "Group or ungroup",
         "Store selected IDs under a name or replace the membership. Use an empty array to "
         "ungroup. Member geometry and IDs are unchanged.",
         {{"name", text()}, {"ids", arrayOf(text(), 0, 100)}},
         {{"name", "Frame"}, {"ids", Arr{"e1"}}});
    form("view.define", "Save named view",
         "Save the world center and logical pixels per mm. Recall from View. Reuse a name to "
         "replace a view.",
         {{"name", text()},
          {"center", p},
          {"pixelsPerMm", Obj{{"type", "number"}, {"minimum", 1e-7}, {"maximum", 1e7}}}},
         {{"name", "Detail"}, {"center", o}, {"pixelsPerMm", 10}});
    form("parameter.define", "Named parameter",
         "Set a scalar, length or angle formula using identifiers, decimal literals, mm, cm, m, "
         "in, deg, rad, "
         "parentheses and + - * /. Use an ASCII identifier of at most 32 characters.",
         {{"name", text()}, {"expression", text()}},
         {{"name", "Pitch"}, {"expression", "1 in + 4.6 mm"}});
    form("ucs.define", "Define local coordinates",
         "Create or replace a named frame and activate it. Use a world origin in mm and CCW angle "
         "in radians within one turn. Command-line point input uses local coordinates. API and "
         "palette use world coordinates.",
         {{"name", text()}, {"origin", p}, {"angle", n}},
         {{"name", "Fixture"}, {"origin", Arr{10, 20}}, {"angle", 1.5707963267948966}});
    form("ucs.activate", "Activate local coordinates",
         "Enter an existing frame name. Use World to reset. Query drafting to inspect available "
         "names.",
         {{"name", text()}}, {{"name", "World"}});
    for (QString id : {"group.set", "view.define", "parameter.define", "layout.define",
                       "layer.order", "layer.isolate", "ucs.define", "ucs.activate"}) {
        auto entry = result[id].toObject();
        if (id == "group.set")
            entry["fixture"] = "draw.line";
        entry["effect"] = entry.value("form");
        entry["outputSchema"] = object({{"name", text()}}, {"name"});
        result[id] = entry;
    }
    form("layer.style", "Layer properties",
         "Enter an existing layer name, #RRGGBB color, lineweight in paper mm and opacity 0–1. "
         "Frozen layers are hidden and excluded from snaps.",
         {{"name", text()},
          {"color", text()},
          {"pattern", choice({"continuous", "dashed", "dotted", "center", "phantom", "hidden"})},
          {"frozen", type("boolean")},
          {"printable", type("boolean")},
          {"lineweight", Obj{{"type", "number"}, {"minimum", 0.01}, {"maximum", 10}}},
          {"opacity", Obj{{"type", "number"}, {"minimum", 0}, {"maximum", 1}}}},
         {{"name", "0"},
          {"color", "#419eda"},
          {"pattern", "continuous"},
          {"frozen", false},
          {"printable", true},
          {"lineweight", .35},
          {"opacity", 1}});
    auto layerStyle = result["layer.style"].toObject();
    layerStyle["effect"] = "change layer properties";
    layerStyle["outputSchema"] = layer["outputSchema"];
    result["layer.style"] = layerStyle;
    add("modify.move",
        "Select an entity then enter a translation vector dx,dy in mm. Use an existing ID or an "
        "earlier batch result.",
        {{"entity", Obj{{"oneOf", Arr{text(), object({{"ref", text()}}, {"ref"})}}}},
         {"delta", pointRule()}},
        {{"entity", "e1"}, {"delta", Arr{5, 0}}});
    auto move = result["modify.move"].toObject();
    move["effect"] = "translate one existing entity";
    move["preconditions"] = "Current doc and baseRev, unlocked target. Example requires e1.";
    move["fixture"] = "draw.line";
    result["modify.move"] = move;
    auto target = move["inputSchema"].toObject()["properties"].toObject()["entity"].toObject();
    auto sizeRule = Obj{{"type", "number"}, {"minimum", .001}, {"maximum", 10000}};
    auto style = object({{"family", text()},
                         {"align", choice({"left", "center", "right"})},
                         {"rotation", n},
                         {"mask", type("boolean")},
                         {"precision", Obj{{"type", "integer"}, {"minimum", 0}, {"maximum", 8}}},
                         {"alternate", type("boolean")},
                         {"prefix", text()},
                         {"suffix", text()},
                         {"override", text()},
                         {"plus", Obj{{"type", "number"}, {"minimum", 0}, {"maximum", 1e6}}},
                         {"minus", Obj{{"type", "number"}, {"minimum", 0}, {"maximum", 1e6}}},
                         {"arrowType", choice({"open", "filled", "tick"})},
                         {"decimalSeparator", choice({"period", "comma"})},
                         {"tolerance", choice({"deviation", "limits"})},
                         {"arrow", sizeRule},
                         {"height", sizeRule}});
    auto options = [&](QString id, Obj extras) {
        auto rule = result[id].toObject(), input = rule["inputSchema"].toObject(),
             props = input["properties"].toObject();
        for (auto key : extras.keys())
            props[key] = extras.value(key);
        input["properties"] = props;
        rule["inputSchema"] = input;
        result[id] = rule;
    };
    auto attr = Obj{{"tag", text()}, {"value", text()}};
    options("draw.block", {{"attributes", arrayOf(object(attr, {"tag", "value"}), 1, 32)}});
    attr["position"] = p;
    attr["height"] = sizeRule;
    attr["rotation"] = n;
    options("block.define",
            {{"attributes",
              arrayOf(object(attr, {"tag", "value", "height", "position", "rotation"}), 1, 32)}});
    form("style.define", "Save annotation style",
         "Name an annotation style. Limits show upper and lower sizes from plus and minus. Decimal "
         "separators affect display only. Choose this "
         "preset on a new label or dimension. Later edits to the preset leave existing labels "
         "unchanged.",
         {{"name", text()}, {"style", style}},
         {{"name", "Workshop"}, {"style", Obj{{"height", 3.5}, {"precision", 2}, {"arrow", 2}}}});
    {
        auto rule = result["style.define"].toObject();
        rule["outputSchema"] = object({{"name", text()}}, {"name"});
        rule["effect"] = "Save a reusable annotation preset";
        result["style.define"] = rule;
    }
    auto message = Obj{{"type", "string"}, {"minLength", 1}, {"maxLength", 1024}};
    form("draw.leader", "Leader and symbols",
         "Enter label position, text and one or more arrow tips. Select a symbol. Heights and "
         "arrow sizes use drawing mm.",
         {{"position", p},
          {"text", message},
          {"tips", arrayOf(p, 1, 16)},
          {"height", sizeRule},
          {"symbol", choice({"none", "datum", "frame", "finish", "filletWeld"})}},
         {{"position", b},
          {"text", "A"},
          {"tips", Arr{Value(o)}},
          {"height", 3},
          {"symbol", "datum"}},
         true);
    options("draw.leader", {{"style", style}});
    form("draw.text", "Text",
         "Enter literal text and its insertion point. Height is in drawing mm.",
         {{"text", Obj{{"type", "string"}, {"minLength", 1}, {"maxLength", 1024}}},
          {"position", p},
          {"height", n}},
         {{"text", "PLATE 100 × 60"}, {"position", c}, {"height", 3}}, true);
    options("draw.text", {{"style", style}});
    for (auto kind : QStringList{"angular", "arcLength", "ordinateX", "ordinateY", "rotated",
                                 "holeCallout", "centerMark", "diameter", "radius", "horizontal",
                                 "vertical", "aligned", "hatch"}) {
        bool hatch = kind == "hatch", round = kind == "diameter" || kind == "radius";
        bool arc = kind == "arcLength" || kind == "angular", node = kind.startsWith("ordinate"),
             center = kind == "centerMark", hole = kind == "holeCallout";
        round |= center || hole;
        auto id = (center || hole) ? "draw." + kind
                  : hatch          ? QString("draw.hatch")
                                   : "annotate.dimension." + kind;
        Obj inputs{{"entity", target}}, example{{"entity", "e1"}};
        if (hatch) {
            inputs["holes"] = arrayOf(target, 0, 64);
            inputs["pattern"] = choice({"solid", "section", "cross", "custom"});
            example["holes"] = Arr{};
            example["pattern"] = "section";
        } else {
            if (kind == "rotated") {
                inputs["axis"] = n;
                example["axis"] = .25;
            }
            if (!center) {
                inputs["position"] = p;
                example["position"] = Arr{30, 30};
            }
        }
        form(id,
             center  ? "Center mark"
             : hole  ? "Hole callout"
             : hatch ? "Hatch"
                     : kind + " dimension",
             arc ? "Select a circular arc for its included angle or arc length. Position the label."
             : node              ? "Choose a point. Ordinate is measured from the World origin."
             : center            ? "Choose a circle for an associative center cross."
             : kind == "rotated" ? "Choose a line or rectangle. Specify the measurement axis in "
                                   "radians from world X."
             : hatch ? "Select a circle, rectangle or closed polyline. For a compound loop select "
                       "one line, arc or open polyline and list the remaining members in boundary "
                       "in any order. Use at most 256 segments. "
                       "Interior loops must not touch. Nested islands use even-odd fill. Angles in "
                       "radians. Cross adds a perpendicular family. Custom requires pat, up to "
                       "eight continuous PAT rows (degrees,x,y,shift,spacing). Spacing scales the "
                       "first family."
             : round ? "Select a circle and position its measured label."
                     : "Select a line or rectangle and position its measured label.",
             inputs, example, true);
        auto rule = result[id].toObject();
        rule["fixture"] = arc     ? "draw.arc"
                          : node  ? "draw.point"
                          : round ? "draw.circle"
                          : hatch ? "draw.rectangle"
                                  : "draw.line";
        rule["preconditions"] =
            "Select compatible geometry. Input accepts an earlier batch reference.";
        result[id] = rule;
        if (hatch)
            options(id, {{"boundary", arrayOf(target, 1, 255)},
                         {"pat", message},
                         {"spacing", sizeRule},
                         {"angle", n},
                         {"origin", p}});
        else if (!center)
            options(id, {{"style", style}});
    }
    for (QString kind : {"continued", "baseline", "angle"}) {
        bool angle = kind == "angle";
        auto id = "annotate.dimension." + kind;
        Obj attrs{{"entity", target}, {"position", p}},
            example{{"entity", "e1"}, {"position", Arr{10, -5}}};
        if (angle) {
            attrs["other"] = target;
            example["other"] = "e2";
        } else {
            attrs["vertex"] = Obj{{"type", "integer"}, {"minimum", 1}, {"maximum", 255}};
            attrs["axis"] = n;
            example["vertex"] = 1;
            example["axis"] = 0;
        }
        form(id, angle ? "Angle between lines" : kind + " dimension",
             angle ? "Select two nonparallel lines. Their directed vectors define the included "
                     "angle from zero to 180 degrees. The API returns radians."
             : kind == "baseline"
                 ? "Select a polyline. Measure from vertex zero to vertex N projected along axis "
                   "in radians. Stagger label positions for successive dimensions."
                 : "Select a polyline. Measure vertex N-1 to vertex N projected on axis in "
                   "radians. Reuse position for the next dimension.",
             attrs, example, true);
        auto rule = result[id].toObject();
        rule["fixture"] = angle ? "draw.line" : "draw.polyline";
        result[id] = rule;
        options(id, {{"style", style}});
    }
    for (auto id : result.keys())
        if (id.startsWith("annotate.dimension.") || id == "draw.text" || id == "draw.leader" ||
            id == "draw.holeCallout")
            options(id, {{"preset", text()}});
    auto edit = [&](QString name, QString title, QString guide, Obj attributes, Obj example,
                    QString exampleTool = "draw.line") {
        attributes["entity"] = target;
        example["entity"] = "e1";
        form(name, title, guide, attributes, example);
        auto definition = result[name].toObject();
        definition["effect"] = guide;
        definition["fixture"] = exampleTool;
        definition["preconditions"] =
            "Use an unlocked entity ID or earlier batch reference. Example assumes " + exampleTool +
            " e1.";
        result[name] = definition;
    };
    edit("modify.attribute", "Block attribute",
         "Choose a block reference and a tag declared on its definition. Set its text for this "
         "instance only. Reset restores the default and ignores value.",
         {{"action", choice({"set", "reset"})}, {"tag", text()}, {"value", text()}},
         {{"action", "set"}, {"tag", "ID"}, {"value", "P2"}}, "draw.block");
    edit("modify.reassociate", "Repair annotation reference",
         "Query validate for orphan IDs, then entities for their links. On a dimension, center "
         "mark or hatch, replace previous with a compatible replacement ID. Repair all broken "
         "links in one batch. Preview first.",
         {{"previous", text()}, {"replacement", target}},
         {{"previous", "e1"}, {"replacement", "e3"}}, "draw.hatch");
    {
        auto rule = result["modify.reassociate"].toObject(), example = rule["example"].toObject(),
             args = example["args"].toObject();
        args["entity"] = "e2";
        example["args"] = args;
        rule["example"] = example;
        rule["preconditions"] = "Unlocked annotation. Example uses hatch e2 on rectangle e1 and "
                                "replacement rectangle e3.";
        result["modify.reassociate"] = rule;
    }
    edit("modify.hatch", "Edit hatch",
         "Select an associative hatch. Set the solid or section pattern, world origin, angle in "
         "radians and spacing in mm. Cross adds a perpendicular family. For custom supply pat with "
         "up to eight continuous PAT rows (degrees,x,y,shift,spacing). Existing links remain.",
         {{"pattern", choice({"section", "solid", "cross", "custom"})},
          {"angle", n},
          {"spacing", sizeRule},
          {"origin", p}},
         {{"pattern", "section"}, {"angle", .5}, {"spacing", 4}, {"origin", o}}, "draw.hatch");
    options("modify.hatch", {{"pat", message}});
    {
        auto rule = result["modify.hatch"].toObject(), example = rule["example"].toObject(),
             args = example["args"].toObject();
        args["entity"] = "e2";
        example["args"] = args;
        rule["example"] = example;
        rule["preconditions"] = "Unlocked hatch. Example uses e2 hatched from rectangle e1.";
        result["modify.hatch"] = rule;
    }
    edit("modify.text", "Edit text",
         "Replace literal text or a leader label. Newlines are preserved.", {{"text", message}},
         {{"text", "FINISH BOTH FACES"}}, "draw.text");
    edit("modify.annotation", "Format annotation",
         "Replace format on text, leaders and dimensions. Use height, family, rotation in radians, "
         "align and mask for text. Dimension precision, plus/minus deviations, prefix, suffix, "
         "override, arrow and alternate inches affect display only.",
         {{"style", style}}, {{"style", Obj{{"height", 4}, {"mask", true}}}}, "draw.text");
    edit("constraint.bind", "Expression driver",
         "Bind a dimension to a length such as Pitch * 2, or a line angle within one turn to a "
         "signed formula such as 45 deg or -0.5 rad. Only distanceX and distanceY "
         "accept signed lengths. Remove frees "
         "the driver and leaves geometry in place.",
         {{"kind", choice({"width", "height", "radius", "diameter", "length", "distanceX",
                           "distanceY", "angle"})},
          {"expression", text()},
          {"action", choice({"set", "remove"})}},
         {{"kind", "length"}, {"expression", "2 * (1 in + 4.6 mm)"}, {"action", "set"}});
    edit(
        "constraint.link", "Link geometry",
        "Entity follows other. One incoming link per target. Coincident aligns anchors to the "
        "source line end or source anchor. Midpoint uses a source line. PointOn and external "
        "tangent require contact on the actual segment, circle or arc. Offset between points needs "
        "dimensions with length, signed distanceX, distanceY in mm or angle in radians from other "
        "to entity. Independent point offsets may close a loop of up to 32 points. Start near the "
        "solution and on the positive side of angular rays. Remove needs the matching relation and "
        "dimensions.",
        {{"other", target},
         {"kind", choice({"parallel", "perpendicular", "coincident", "equal", "concentric",
                          "midpoint", "pointOn", "tangent", "offset"})},
         {"action", choice({"set", "remove"})}},
        {{"other", "e2"}, {"kind", "parallel"}, {"action", "set"}});
    options("constraint.link",
            {{"dimensions",
              object({{"length", n}, {"distanceX", n}, {"distanceY", n}, {"angle", n}})}});
    edit("constraint.set", "Driving constraint",
         "Lines accept length, signed distanceX or distanceY (end minus start in mm), and angle in "
         "radians from -2π to 2π. Use positive width or height on a rectangle, or radius or "
         "diameter on a circle or arc. Use 1 for horizontal or vertical lines, fixed geometry or "
         "anchor (start, center, lower corner or point). Remove ignores value. Query constraints "
         "to check degrees of freedom.",
         {{"action", choice({"set", "remove"})},
          {"kind", choice({"width", "height", "length", "radius", "diameter", "horizontal",
                           "vertical", "fixed", "anchor", "distanceX", "distanceY", "angle"})},
          {"value", n}},
         {{"action", "set"}, {"kind", "length"}, {"value", 42}});
    edit("modify.copy", "Copy", "Create a translated copy. Enter a nonzero displacement [dx,dy].",
         {{"delta", p}}, {{"delta", Arr{0, 5}}});
    edit("modify.rotate", "Rotate", "Rotate around the given center counterclockwise, in radians.",
         {{"center", p}, {"angle", n}}, {{"center", o}, {"angle", 1.5707963267948966}});
    edit("modify.scale", "Scale", "Scale uniformly around center with a positive factor.",
         {{"center", p}, {"factor", n}}, {{"center", o}, {"factor", 2}});
    edit("modify.mirror", "Mirror",
         "Reflect in the infinite axis through two distinct points. Keep original creates a copy.",
         {{"from", p}, {"to", p}, {"keepOriginal", type("boolean")}},
         {{"from", o}, {"to", c}, {"keepOriginal", true}});
    edit("modify.offset", "Offset",
         "Create a parallel copy. Positive is left for lines, outward for circles, arcs and "
         "rectangles. For a polyline positive is left along travel. Use miter, round or bevel on "
         "exterior turns. Invalid or collapsed offsets fail.",
         {{"distance", n}}, {{"distance", 5}});
    options("modify.offset", {{"join", choice({"miter", "round", "bevel"})}});
    edit("modify.polyCorner", "Polyline fillet or chamfer",
         "Select an interior vertex between straight segments. Use radius for a fillet or equal "
         "setbacks for a chamfer. Reject crossings and excessive sizes.",
         {{"index", Obj{{"type", "integer"}, {"minimum", 0}, {"maximum", 255}}},
          {"operation", choice({"fillet", "chamfer"})},
          {"size", n}},
         {{"index", 1}, {"operation", "fillet"}, {"size", 2}}, "draw.polyline");
    edit("modify.tangentFillet", "Tangent fillet",
         "Create a minor tangent arc between two segments, arcs or circles. Query fillets with "
         "both IDs and radius, then choose a zero-based solution. Source geometry remains.",
         {{"other", target},
          {"radius", n},
          {"solution", Obj{{"type", "integer"}, {"minimum", 0}, {"maximum", 7}}}},
         {{"other", "e2"}, {"radius", 3}, {"solution", 0}});
    edit("modify.length", "Set length",
         "Change a line from its start or an arc from its initial angle. Length in mm.",
         {{"length", n}}, {{"length", 50}});
    edit("modify.reverse", "Reverse",
         "Reverse a segment, polyline or spline. Preserve signed arcs and reflect the spline knot "
         "sequence.",
         {}, {});
    edit("modify.split", "Split",
         "Split a line, arc, ellipse or spline at a parameter fraction strictly between 0 and 1. "
         "Use a sweep fraction for arcs and ellipses or a normalized knot for splines. Keep the "
         "first piece under "
         "the original ID.",
         {{"fraction", n}}, {{"fraction", .5}});
    edit("modify.layer", "Change layer", "Move an entity to another existing unlocked layer.",
         {{"layer", text()}}, {{"layer", "0"}});
    edit("modify.array", "Rectangular array",
         "Create equally spaced unrotated copies. Count includes original. Limit 256 cells.",
         {{"columns", Obj{{"type", "integer"}, {"minimum", 1}, {"maximum", 256}}},
          {"rows", Obj{{"type", "integer"}, {"minimum", 1}, {"maximum", 256}}},
          {"spacing", p}},
         {{"columns", 3}, {"rows", 2}, {"spacing", Arr{50, 50}}});
    edit("modify.polarArray", "Polar array",
         "Create rotated copies about center. Count includes original. Enter signed angular step "
         "in radians.",
         {{"center", p},
          {"count", Obj{{"type", "integer"}, {"minimum", 2}, {"maximum", 256}}},
          {"step", n}},
         {{"center", o}, {"count", 4}, {"step", 1.5707963267948966}});
    edit("modify.vertex", "Edit vertex",
         "Change a zero-based polyline vertex, spline control, line endpoint, point, rectangle "
         "min/max or circle center/rim.",
         {{"index", Obj{{"type", "integer"}, {"minimum", 0}, {"maximum", 255}}}, {"position", p}},
         {{"index", 0}, {"position", Arr{5, 10}}});
    Obj index{{"type", "integer"}, {"minimum", 0}, {"maximum", 255}};
    edit("modify.stretch", "Stretch selected grips",
         "Move unique zero-based grip indices together by delta in mm. Use line endpoints, point, "
         "rectangle min/max, circle center/rim, polyline vertices or spline controls. Bulges keep "
         "their sweep.",
         {{"indices", arrayOf(index, 1, 256)}, {"delta", p}},
         {{"indices", Arr{1}}, {"delta", Arr{5, 0}}});
    edit("modify.match", "Match properties",
         "Copy the layer from other to entity for ByLayer appearance. Choose format for same-kind "
         "text or dimension formatting without copying content, measurement overrides or links. "
         "Both does both.",
         {{"other", target}, {"fields", choice({"layer", "format", "both"})}},
         {{"other", "e2"}, {"fields", "layer"}});
    edit("modify.bulge", "Edit circular segment",
         "Enter a zero-based segment index and signed tan(sweep/4). Use zero for a straight "
         "segment.",
         {{"index", index}, {"bulge", n}}, {{"index", 0}, {"bulge", 1}}, "draw.polyline");
    edit("modify.insertVertex", "Insert polyline vertex",
         "Split a segment at a fraction strictly between 0 and 1. The circular sweep is preserved.",
         {{"index", index}, {"fraction", n}}, {{"index", 0}, {"fraction", .5}}, "draw.polyline");
    edit("modify.removeVertex", "Remove polyline vertex",
         "Remove a vertex by zero-based index and join its neighbors with a straight segment. "
         "Adjacent curves must first be straightened.",
         {{"index", index}}, {{"index", 1}}, "draw.polyline");
    edit("modify.explode", "Explode geometry",
         "Split a block, rectangle or polyline into world primitives on the current entity layer. "
         "First part retains the original ID.",
         {}, {}, "draw.polyline");
    edit("modify.radius", "Set radius",
         "Change the radius of a circle or arc, preserving center and angles.", {{"radius", n}},
         {{"radius", 8}}, "draw.circle");
    edit("modify.close", "Open or close polyline",
         "Close with a straight segment or remove the closing segment.",
         {{"closed", type("boolean")}}, {{"closed", true}}, "draw.polyline");
    edit("modify.delete", "Delete",
         "Remove the selected entity. Requires a destructive editing grant.", {}, {});

    auto endpoint = choice({"start", "end"});
    edit("modify.fillet", "Fillet",
         "Choose two nonparallel lines, endpoints to trim and a positive radius. Keep the opposite "
         "endpoints.",
         {{"other", target}, {"firstEnd", endpoint}, {"secondEnd", endpoint}, {"radius", n}},
         {{"other", "e2"}, {"firstEnd", "start"}, {"secondEnd", "start"}, {"radius", 10}});
    edit(
        "modify.chamfer", "Chamfer",
        "Select two lines. Set setbacks measured from their intersection along the retained sides.",
        {{"other", target},
         {"firstEnd", endpoint},
         {"secondEnd", endpoint},
         {"firstDistance", n},
         {"secondDistance", n}},
        {{"other", "e2"},
         {"firstEnd", "start"},
         {"secondEnd", "start"},
         {"firstDistance", 5},
         {"secondDistance", 8}});
    edit("modify.join", "Join to new polyline",
         "Choose two open lines, arcs or polylines sharing an endpoint. The new joined path "
         "retains signed bulges. Both sources remain.",
         {{"other", target}}, {{"other", "e2"}});
    edit("modify.align", "Align by reference",
         "Move sourceStart to targetStart and rotate the reference segment to face targetEnd. "
         "Enable resize to scale uniformly to its length.",
         {{"sourceStart", p},
          {"sourceEnd", p},
          {"targetStart", p},
          {"targetEnd", p},
          {"resize", type("boolean")}},
         {{"sourceStart", o},
          {"sourceEnd", a},
          {"targetStart", c},
          {"targetEnd", Arr{0, 50}},
          {"resize", true}});
    edit("modify.trim", "Trim to boundary",
         "Trim a line, arc or simple open polyline from firstEnd to the first crossing. For "
         "circles pick inside the sector to discard. For a simple polyline, pick on the portion to "
         "discard between crossings, away from cuts. Closed paths require pick. An interior cut "
         "can leave two paths. With pick on a polyline or circle firstEnd is ignored.",
         {{"other", target}, {"firstEnd", endpoint}}, {{"other", "e2"}, {"firstEnd", "end"}});
    options("modify.trim", {{"pick", p}});
    edit("modify.extend", "Extend line",
         "Extend a line, circular arc or open polyline endpoint to the first line or circular "
         "boundary.",
         {{"other", target}, {"firstEnd", endpoint}}, {{"other", "e2"}, {"firstEnd", "end"}});
    auto removal = result["modify.delete"].toObject();
    removal["permission"] = "delete";
    result["modify.delete"] = removal;
    for (auto key : result.keys()) {
        auto entry = result.value(key).toObject();
        auto errors = entry.value("errors").toArray();
        errors.append("CANCELLED");
        errors.append("OUTCOME_UNKNOWN");
        errors.append("UNSUPPORTED_ENTITY");
        errors.append("RESOURCE_LIMIT");
        if (key == "draw.hatch" || key == "modify.reassociate")
            errors.append("INVALID_REGION");
        if (key == "modify.join")
            errors.append("DISCONNECTED");
        if (key == "edit.paste")
            errors.append("INCOMPLETE_SELECTION");
        if (key.startsWith("block.") || key == "draw.block" || key == "modify.attribute") {
            errors.append("BLOCK_REFERENCE");
            errors.append("BLOCK_CYCLE");
        }
        if (key == "layer.isolate")
            errors.append("HIDDEN_LAYER");
        if (key.startsWith("modify.") || key == "constraint.set")
            errors.append("CONSTRAINT_CONFLICT");
        if (key == "parameter.define" || key == "constraint.link" || key == "constraint.bind") {
            errors.append("DEPENDENCY_CYCLE");
            errors.append("INVALID_EXPRESSION");
            errors.append("CONSTRAINT_CONFLICT");
            errors.append("REDUNDANT_CONSTRAINT");
        }
        if (key == "constraint.set")
            errors.append("REDUNDANT_CONSTRAINT");
        entry["errors"] = errors;
        result[key] = entry;
    }
    return result;
}
Obj commands() {
    static const Obj registry = buildCommands();
    return registry;
}
static Obj buildTools() {
    Obj out;
    auto add = [&](QString name, QString desc, Obj input, bool read = true) {
        out[name] = Obj{
            {"name", name},
            {"description", desc},
            {"inputSchema", input},
            {"outputSchema", Obj{{"type", "object"},
                                 {"required", Arr{"ok"}},
                                 {"properties", Obj{{"ok", type("boolean")}}}}},
            {"annotations",
             Obj{{"readOnlyHint", read}, {"destructiveHint", !read}, {"openWorldHint", false}}}};
    };
    add("cad_session", "Session scope and capabilities", object());
    add("cad_guide", "Read one cadapp:// resource, default guide/start",
        object({{"uri", type("string")}}));
    add("cad_describe", "List commands or describe one", object({{"command", type("string")}}));
    Obj revision{{"type", "integer"}, {"minimum", 0}, {"maximum", 2147483647}};
    Obj api{{"type", "integer"}, {"enum", Arr{1}}};
    Obj write{{"api", api},
              {"doc", text()},
              {"baseRev", revision},
              {"requestId", text()},
              {"mode", choice({"validate", "preview", "commit"})}};
    Arr keys{"api", "doc", "baseRev", "requestId", "mode"};
    auto mutation = [&](QString name, QString description, Obj props) {
        auto required = keys;
        auto fields = write;
        for (auto key : props.keys()) {
            fields[key] = props[key];
            required.append(key);
        }
        add(name, description, object(fields, required), false);
    };
    Obj step{{"command", text()}, {"args", type("object")}};
    mutation("cad_execute", "Run one command. See cad_describe for args.", step);
    step["as"] = text();
    mutation("cad_batch", "Atomic ordered commands with optional unique result names.",
             {{"commands", arrayOf(object(step, {"command", "args"}), 1, 256)}});
    auto fileFields = write;
    fileFields["action"] = choice({"save", "export"});
    fileFields["scale"] = Obj{{"type", "number"}, {"minimum", .001}, {"maximum", 100}};
    fileFields["version"] = choice({"2000", "2013"});
    fileFields["layouts"] = arrayOf(text(), 1, 16);
    fileFields["dpi"] = Obj{{"type", "integer"}, {"minimum", 36}, {"maximum", 1200}};
    auto fileKeys = keys;
    fileKeys.append("action");
    add("cad_files",
        "Save or plot to a fresh path granted at launch. PDF/SVG/PNG scale defaults to 1. PNG "
        "defaults to 150 dpi. Supply layouts in PDF sheet order with no scale argument. DXF "
        "geometry uses version 2013 or 2000 and scale 1.",
        object(fileFields, fileKeys), false);
    mutation("cad_history", "Replay the expected top history entry.",
             {{"action", choice({"undo", "redo"})}, {"undoId", text()}});
    add("cad_query",
        "Inspect summary, projected entities, measurements, history or incremental changes. "
        "Topology uses explicit ids, gapMm defaults to 0.1. Use features or entity with one ID for "
        "named points. Validate reports orphans, optional topology for ids and DXF preflight for "
        "version. Use component with one ID for linked sketch rank and freedom. Use selected on "
        "entity pages for the current desktop selection. Use receipt with "
        "previous session and requestId to confirm a commit after reconnect. Unknown does not "
        "establish rollback.",
        object(
            {{"api", api},
             {"doc", text()},
             {"query", choice({"summary",  "entities",    "measure",   "changes",       "history",
                               "layers",   "ui_state",    "selection", "intersections", "topology",
                               "fillets",  "constraints", "region",    "drafting",      "blocks",
                               "fragment", "features",    "entity",    "validate",      "receipt",
                               "component"})},
             {"session", text()},
             {"requestId", text()},
             {"baseRev", revision},
             {"version", choice({"2000", "2013"})},
             {"selected", type("boolean")},
             {"since", revision},
             {"gapMm", Obj{{"type", "number"}, {"minimum", 0}, {"maximum", 1e6}}},
             {"layer", text()},
             {"block", text()},
             {"group", text()},
             {"color", text()},
             {"pattern", text()},
             {"visible", type("boolean")},
             {"window", choice({"contain", "cross"})},
             {"radius", Obj{{"type", "number"}, {"minimum", 1e-8}, {"maximum", 1e9}}},
             {"ids", arrayOf(text(), 1, 100)},
             {"type", choice({"block",
                              "ray",
                              "xline",
                              "line",
                              "circle",
                              "rectangle",
                              "point",
                              "arc",
                              "polyline",
                              "ellipse",
                              "spline",
                              "text",
                              "hatch",
                              "dimension.horizontal",
                              "dimension.vertical",
                              "dimension.aligned",
                              "dimension.radius",
                              "dimension.diameter",
                              "leader",
                              "centerMark",
                              "holeCallout",
                              "dimension.baseline",
                              "dimension.continued",
                              "dimension.angle",
                              "dimension.rotated",
                              "dimension.ordinateX",
                              "dimension.ordinateY",
                              "dimension.angular",
                              "dimension.arcLength"})},
             {"bounds", arrayOf(pointRule(), 2, 2)},
             {"fields",
              arrayOf(choice({"id",       "type",        "layer",    "start",      "end",
                              "center",   "radius",      "bounds",   "midpoint",   "min",
                              "max",      "features",    "position", "sweep",      "startAngle",
                              "vertices", "bulges",      "controls", "attributes", "weights",
                              "knots",    "constraints", "degree",   "closed",     "rx",
                              "ry",       "angle",       "name",     "scale",      "parts",
                              "text",     "style",       "height",   "tips",       "symbol",
                              "entity",   "other",       "pat",      "holes",      "boundary",
                              "pattern",  "origin",      "spacing",  "axis",       "vertex"}),
                      1, 15)},
             {"cursor", text()},
             {"limit", Obj{{"type", "integer"}, {"minimum", 1}, {"maximum", 1000}}},
             {"bytes", Obj{{"type", "integer"}, {"minimum", 128}, {"maximum", 8192}}}},
            {"api", "doc", "query"}));
    return out;
}
Obj tools() {
    static const Obj registry = buildTools();
    return registry;
}
Obj schema(QString name) {
    auto all = commands();
    require(all.contains(name), "command", "UNKNOWN_COMMAND");
    return all[name].toObject();
}
static Obj buildResources() {
    Obj r;
    auto library = symbols();
    for (auto key : library.keys())
        r["cadapp://symbols/" + key] = library.value(key);
    r["cadapp://guide/start"] = Obj{{"instructions", guide()}};
    r["cadapp://guide/capabilities"] =
        Obj{{"api", 1},
            {"version", CAD_VERSION},
            {"commands", Arr::fromStringList(commands().keys())},
            {"schema", "cadapp://schema/api"},
            {"limits",
             Obj{{"entities", 100000}, {"batchSteps", 256}, {"layerCount", 128}, {"undo", 128}}},
            {"exclusions", Arr{"3D geometry", "simultaneous cyclic constraint networks", "DWG",
                               "unrestricted file access"}},
            {"workflows", "cadapp://workflow/"}};
    r["cadapp://schema/api"] = Obj{{"api", 1}, {"tools", tools()}, {"commands", commands()}};
    auto all = commands();
    for (auto k : all.keys())
        r["cadapp://command/" + k] = all[k];
    for (auto k : remedies.keys())
        r["cadapp://errors/" + k] = error({k, {}})["error"];
    addWorkflows(r);
    r["cadapp://ui/map"] =
        Obj{{"automation.open", "Help > Automation & integration"},
            {"file.new", "New drawing tab (Ctrl+N)"},
            {"file.open", "Open native drawing, DXF or SVG (Ctrl+O)"},
            {"file.recent", "Open recent drawings"},
            {"file.template", "New drawing with separate identity from a template"},
            {"file.import", "Import geometry into a new drawing"},
            {"file.save", "Save and check for external changes (Ctrl+S)"},
            {"file.saveAs", "Save drawing as a new file"},
            {"file.copy", "Save a copy without changing the current path"},
            {"file.close", "Close drawing (Ctrl+W)"},
            {"file.closeAll", "Close all drawings (Ctrl+Shift+W)"},
            {"help.context", "F1"},
            {"canvas",
             "Focus Model space. Arrows pan and +/- zoom. Two-finger scroll pans, pinch zooms."},
            {"command.input", "Ctrl+L"},
            {"entities.list", "Entities"},
            {"properties", "Exact geometry"},
            {"view.fit", "Ctrl+0"},
            {"layer.set", "New layer"},
            {"modify.move", "Move selected"},
            {"draw.rectangle", "REC"},
            {"draw.line", "L"},
            {"draw.point", "P"},
            {"draw.arc", "A"},
            {"draw.circle", "C"},
            {"snap.toggle", "F3"},
            {"connection.start", "Connect external tools"},
            {"inspect.topology", "Check selected contours, Ctrl+Shift+J"},
            {"library.open", "Symbol library, Ctrl+Shift+B, choose palette.symbol"},
            {"connection.export", "Allow one new export"},
            {"connection.activity", "Review local activity"},
            {"connection.clear", "Clear local activity"},
            {"connection.copy", "Copy connection configuration"},
            {"connection.inspect", "Approve inspection"},
            {"connection.edit", "Approve inspection and drawing edits"},
            {"view.constraints", "Show sketch constraints"},
            {"connection.stop", "Stop automation"}};
    auto map = r["cadapp://ui/map"].toObject();
    map["selection.group"] = "Edit > Select group";
    map["view.recall"] = "View > Recall named view";
    map["view.zoomWindow"] = "Ctrl+2";

    map["command.enter"] = "Submit command input or press Enter";
    map["command.cancel"] = "Cancel active tool or press Esc";
    map["view.weights"] = "View > Appearance > True lineweights";
    map["view.background"] = "View > Appearance > Canvas color";
    map["view.previous"] = "Ctrl+3";
    map["view.construction"] = "View > Show construction geometry";
    map["view.coordinates"] = "Local coordinates and scale";
    map["inspect.component"] =
        "View > Inspect linked sketch. Select one point, line, circle or arc.";
    map["inspect.measure"] = "DI";
    map["file.print"] = "Ctrl+P";
    map["file.export"] = "Ctrl+Shift+P";
    map["polyline.chain"] = "PL";
    map["snap.cycle"] = "F6 cycles candidates or overlapping entities";
    map["snap.aperture"] = "Precision > Pick aperture";
    map["view.fitSelection"] = "Ctrl+1";
    map["selection.layer"] = "Edit > Select active layer";
    map["edit.copy"] = "Ctrl+C in canvas or entity list";
    map["edit.cut"] = "Ctrl+X in canvas or entity list";
    map["edit.pasteAt"] = "Ctrl+V in canvas or entity list";
    map["edit.pasteOriginal"] = "Ctrl+Shift+V in canvas or entity list";
    map["snap.grid"] = "F9";
    map["snap.ortho"] = "F8";
    map["snap.polar"] = "F10";
    map["palette.open"] = "Ctrl+K";
    map["entities.filter"] = "Ctrl+Shift+E";
    for (auto key : all.keys())
        if (all[key].toObject().contains("form"))
            map[key] = "Tools > " + all[key].toObject()["form"].toString();
    map["connection.configuration"] =
        "Automation & integration > Copy connection configuration > Local MCP configuration";
    map["guide.browse"] = "Help > Local command and workflow reference";
    map["workflow.show"] = "Automation & integration > Example workflow";
    r["cadapp://ui/map"] = map;
    return r;
}
Obj resources() {
    static const auto catalogue = buildResources();
    return catalogue;
}
} // namespace cad
