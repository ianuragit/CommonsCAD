#include "automation/service.h"
#include "commands/blocks.h"
#include "commands/constraints.h"
#include "commands/drafting.h"
#include "document/association.h"
#include "grant.h"
namespace cad {
Obj DocumentService::native() const {
    Arr geometry;
    for (auto &e : drawing.entities())
        geometry.append(describe(e));
    return {{"layers", layerData(drawing.layers())},
            {"drafting", settings(drawing.drafting())},
            {"blocks", blockData(drawing.drafting().blocks)},
            {"format", "CommonsCAD"},
            {"schemaVersion", 1},
            {"applicationVersion", CAD_VERSION},
            {"documentId", persistent},
            {"units", "mm"},
            {"geometry", geometry}};
}
Obj DocumentService::load(Obj file) {
    try {
        require(file["format"] == "CommonsCAD" && file["schemaVersion"] == 1, "schemaVersion",
                "UNSUPPORTED_VERSION");
        Layers layers{{"0", {}}};
        if (file.contains("layers")) {
            auto table = file.take("layers").toObject();
            require(table.contains("0") && table.size() <= 128, "layers");
            for (auto key : table.keys()) {
                checkLayer(key);
                auto row = table[key].toObject();
                require(row["visible"].isBool() && row["locked"].isBool(), "layers");
                Layer layer{row.take("visible").toBool(), row.take("locked").toBool()};
                if (!row.empty()) {
                    require(!row.contains("name"), "layers");
                    row["name"] = key;
                    validate(row, schema("layer.style")["inputSchema"].toObject(), "layers.");
                    style(layer, row);
                }
                layers[key.toStdString()] = layer;
            }
        }
        Drafting drafting;
        if (file.contains("drafting"))
            drafting = readSettings(file.take("drafting").toObject(), layers);
        size_t blockBudget = 100000;
        if (file.contains("blocks")) {
            auto entries = file.take("blocks");
            require(entries.isObject(), "blocks");
            for (auto name : entries.toObject().keys()) {
                auto args = entries.toObject()[name].toObject();
                require(!args.contains("name"), "blocks");
                args["name"] = name;
                defineBlock(drafting.blocks, args);
            }
            validateBlocks(drafting.blocks);
        }
        require(file.size() == 6 && file["units"] == "mm" &&
                    file["applicationVersion"].isString() && file["geometry"].isArray() &&
                    !QUuid(file["documentId"].toString()).isNull(),
                "file");
        auto geometry = file["geometry"].toArray();
        require(geometry.size() <= 100000, "geometry", "RESOURCE_LIMIT");
        std::vector<Entity> loaded;
        int last = 0;
        for (auto item : geometry) {
            auto args = item.toObject();
            auto name = args.take("type").toString();
            require(schema(creationCommand(name))["native"].toBool(true), "type",
                    "UNSUPPORTED_ENTITY");
            auto token = args.take("id").toString();
            int id = token.mid(1).toInt();
            require(id > last && id <= 1000000000 && identifier(id) == token, "id");
            if (args.contains("layer"))
                require(args["layer"].isString(), "layer");
            auto layer = args.take("layer").toString("0").toStdString();
            require(layers.contains(layer), "layer");
            Drivers drivers;
            if (args.contains("constraints")) {
                auto values = args.take("constraints").toObject();
                require(!values.empty() && values.size() <= 4, "constraints");
                for (auto k : values.keys()) {
                    require(values[k].isDouble(), "constraints");
                    drivers[k.toStdString()] = values[k].toDouble();
                }
            }
            require(!args.contains("preset"), "preset");
            loaded.push_back({id, construct(creationCommand(name), args), layer, drivers});
            checkDrivers(loaded.back());
            resolveBlock(loaded.back(), drafting.blocks, blockBudget);
            last = id;
        }
        for (auto &[_, ids] : drafting.groups)
            for (auto key : ids)
                require(byId(loaded, key), "groups");
        solveNetwork(
            drafting.network, [&](int id) { return byId(loaded, id); },
            [](Entity e) { throw Failure{"CONSTRAINT_CONFLICT", identifier(e.id)}; });
        for (auto &e : loaded)
            if (auto a = std::get_if<Annotation>(&e.shape)) {
                // A repaired annotation may refer to geometry created later. Never
                // follow a chain of annotations or allow IDs outside the native range.
                auto check = [&](int id) {
                    require(id <= 1000000000, "entity");
                    auto target = byId(loaded, id);
                    require(!target || !std::holds_alternative<Annotation>(target->shape),
                            "entity");
                };
                check(a->source);
                check(a->reference);
                for (auto id : a->boundary)
                    check(id);
                for (auto id : a->holes)
                    check(id);
                updateAnnotation(*a, [&](int id) { return byId(loaded, id); });
            }
        drawing = Document(std::move(loaded), std::move(layers), std::move(drafting));
        persistent = file["documentId"].toString();
        handle = uuid();
        return {{"ok", true}, {"doc", handle}, {"rev", 0}};
    } catch (Failure f) {
        return error(f);
    }
}
} // namespace cad
#include "dxf.h"
#include "native.h"
#include "svg.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QSaveFile>
#include <QTemporaryFile>
namespace cad {
static QByteArray digest(const QByteArray &bytes) {
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
}
Obj readDrawing(DocumentService &target, const QString &source, FileRevision *track,
                const QString &inputUnits) {
    QFile f(source);
    constexpr auto limit = 32 * 1024 * 1024;
    if (!QFileInfo(source).isFile() || !f.open(QIODevice::ReadOnly))
        return error({"FILE_ERROR", "source"});
    auto bytes = f.read(limit + 1);
    if (f.error() != QFileDevice::NoError)
        return error({"FILE_ERROR", "source"});
    if (bytes.size() > limit)
        return error({"RESOURCE_LIMIT", "source"});
    if (QFileInfo(source).suffix().toLower() == "svg") {
        try {
            auto result = target.load(parseSvg(bytes, DocumentService{}.native()));
            if (result["ok"].toBool()) {
                if (track)
                    *track = {};
                result["warning"] =
                    "SVG stroke geometry in mm. Groups flattened and stroke widths mapped to paper "
                    "lineweights. Paths split into segments. Review clipping and styles.";
            }
            return result;
        } catch (Failure f) {
            return error(f);
        }
    }
    if (QFileInfo(source).suffix().toLower() == "dxf") {
        try {
            auto result = target.load(parseDxf(bytes, DocumentService{}.native(), inputUnits));
            if (track && result["ok"].toBool())
                *track = {};
            if (result["ok"].toBool())
                result["warning"] =
                    "DXF model geometry and supported layer properties only. Review line patterns, "
                    "text placement and color mapping. Layouts and metadata excluded.";
            return result;
        } catch (Failure reason) {
            auto result = error(reason);
            if (reason.code == "UNSUPPORTED_ENTITY") {
                auto rejected = dxfUnsupported(bytes);
                if (!rejected.empty()) {
                    auto failure = result["error"].toObject();
                    failure["details"] = rejected;
                    failure["remedy"] = "No records imported. Review the listed handles in the "
                                        "source drawing and export a supported planar copy.";
                    result["error"] = failure;
                    result["untrusted"] = Arr{"error.details"};
                }
            }
            return result;
        }
    }
    auto result = target.load(QJsonDocument::fromJson(bytes).object());
    if (track && result["ok"].toBool())
        *track = {QFileInfo(source).canonicalFilePath(), digest(bytes)};
    return result;
}
Obj saveTracked(const DocumentService &source, const QString &destination, FileRevision &track) {
    QFileInfo info(destination);
    if (info.isSymLink() || (info.exists() && !info.isFile()))
        return error({"FILE_ERROR", "destination"});
    if (info.absoluteDir().canonicalPath().isEmpty())
        return error({"FILE_ERROR", "directory"});
    auto path = info.absoluteDir().canonicalPath() + "/" + info.fileName();
    QLockFile guard(path + ".write-lock");
    guard.setStaleLockTime(0);
    if (!guard.tryLock())
        return error({"FILE_CONFLICT", "busy"});
    if (!track.path.isEmpty() && QFileInfo(track.path) == QFileInfo(path)) {
        QFile current(path);
        if (!current.open(QIODevice::ReadOnly) || current.size() > 32 * 1024 * 1024 ||
            digest(current.readAll()) != track.digest || current.error() != QFileDevice::NoError)
            return error({"FILE_CONFLICT", "changed"});
    }
    auto response = saveDrawing(source, path, true);
    if (response["ok"].toBool())
        track = {QFileInfo(path).canonicalFilePath(), digest(compact(source.native()))};
    return response;
}
Obj saveDrawing(const DocumentService &source, const FileTarget &target, bool replace) {
    auto bytes = compact(source.native());
    if (bytes.size() > 32 * 1024 * 1024)
        return error({"RESOURCE_LIMIT", "drawing"});
    if (replace) {
        QSaveFile f(target.path);
        if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit())
            return error({"FILE_ERROR", "destination"});
    } else {
        if (!validGrant(target))
            return error({"PATH_NOT_GRANTED", "destination"});
        FreshOutput fresh(target);
        auto file = fresh.open();
        if (!file || file->write(bytes) != bytes.size() || !fresh.commit())
            return error({"FILE_ERROR", "destination"});
    }
    return {{"ok", true}};
}
} // namespace cad
