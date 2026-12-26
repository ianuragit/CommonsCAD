#include "service.h"
#include "commands/blocks.h"
#include "commands/clipboard.h"
#include "commands/constraints.h"
#include "commands/drafting.h"
#include "commands/edit.h"
#include "commands/maintenance.h"
#include "document/association.h"
#include "io/export.h"
#include "io/grant.h"
#include "io/native.h"
#include <QCryptographicHash>
namespace cad {
Obj DocumentService::call(Session &session, QString tool, Obj input) {
    try {
        if (session.expiry.hasExpired())
            session.revoke();
        session.preview.clear();
        if (session.cancellation && session.cancellation->load())
            throw Failure{"CANCELLED", "request"};
        auto registry = tools();
        if (input.contains("api"))
            require(input["api"] == 1, "api", "UNSUPPORTED_VERSION");
        require(registry.contains(tool), "tool", "UNKNOWN_COMMAND");
        validate(input, registry[tool].toObject()["inputSchema"].toObject());
        Obj data;
        if (tool == "cad_session")
            data = {{"version", CAD_VERSION},
                    {"api", 1},
                    {"inspect", session.inspect},
                    {"edit", session.edit},
                    {"delete", session.desktop || session.destructive},
                    {"saveNew", !session.destination.isEmpty()},
                    {"exportNew", !session.exportPath.isEmpty()}};
        else if (tool == "cad_guide") {
            auto uri = input["uri"].toString("cadapp://guide/start");
            auto r = resources();
            require(r.contains(uri), "uri");
            data = r[uri].toObject();
        } else if (tool == "cad_describe") {
            data = input.contains("command")
                       ? schema(input["command"].toString())
                       : resources()["cadapp://guide/capabilities"].toObject();
        } else {
            require(session.inspect, "inspect", "PERMISSION_DENIED");
            require(input["doc"] == handle, "doc", "DOCUMENT_NOT_FOUND");
            if (tool == "cad_query") {
                data = query(input);
                session.checkpoint();
                if (input["query"] == "summary") {
                    Arr grants{"inspect"};
                    if (session.edit)
                        grants.append("edit");
                    if (session.desktop || session.destructive)
                        grants.append("delete");
                    if (!session.destination.isEmpty())
                        grants.append("saveNew");
                    if (!session.exportPath.isEmpty())
                        grants.append("exportNew");
                    data["permissions"] = grants;
                    require(compact(data).size() <= input.value("bytes").toInt(8192), "bytes",
                            "RESPONSE_TOO_LARGE");
                }
            } else
                return mutate(session, tool, input);
        }
        Obj response{{"ok", true}, {"data", data}};
        if (tool == "cad_query")
            response["untrusted"] = Arr{"data"};
        if (session.inspect) {
            if (tool == "cad_session") {
                data["session"] = session.id;
                response["data"] = data;
            }
            response["doc"] = handle;
            response["rev"] = drawing.revision();
        }
        return response;
    } catch (Failure f) {
        if (tool == "cad_files" && session.cancellation && session.cancellation->load())
            f = {"CANCELLED", "request"};
        auto response = error(f);
        if (session.inspect && f.code == "STALE_REVISION" && input.contains("baseRev")) {
            auto reason = response["error"].toObject();
            reason["details"] =
                Obj{{"expected", input.value("baseRev")}, {"actual", drawing.revision()}};
            reason["retryable"] = true;
            reason["next"] = Obj{{"query", "changes"}, {"since", input.value("baseRev")}};
            response["error"] = reason;
        }
        if (session.inspect) {
            response["doc"] = handle;
            response["rev"] = drawing.revision();
        }
        return response;
    }
}
Obj DocumentService::mutate(Session &session, QString tool, Obj input) {
    if (tool != "cad_files")
        require(session.edit, "edit", "PERMISSION_DENIED");
    auto key = handle + "/" + input["requestId"].toString();
    bool commit = input["mode"] == "commit";
    auto hash =
        QCryptographicHash::hash(tool.toUtf8() + compact(input), QCryptographicHash::Sha256);
    if (commit && session.receipts.contains(key)) {
        auto &receipt = session.receipts[key];
        require(receipt.hash == hash, "requestId", "REQUEST_ID_CONFLICT");
        return receipt.outcome;
    }
    require(input["baseRev"] == drawing.revision(), "baseRev", "STALE_REVISION");
    Obj data{{"mode", input["mode"]}};
    if (tool == "cad_files") {
        session.destination.confirmCommit = session.exportPath.confirmCommit =
            session.confirmCommit;
        session.destination.cancellation = session.exportPath.cancellation = session.cancellation;
        if (session.expiry < session.destination.expiry)
            session.destination.expiry = session.expiry;
        if (session.expiry < session.exportPath.expiry)
            session.exportPath.expiry = session.expiry;
    }
    if (tool == "cad_files" && input["action"] == "export") {
        require(!session.exportPath.isEmpty(), "exportNew", "PERMISSION_DENIED");
        require(validGrant(session.exportPath), "destination", "PATH_NOT_GRANTED");
        require(!input.contains("layouts") || (!input.contains("scale") && !input.contains("dpi") &&
                                               !input.contains("version")),
                "layouts");
        data["plot"] =
            plot(drawing, session.exportPath, input["scale"].toDouble(1), input["dpi"].toInt(150),
                 false, !commit, input.value("version").toString("2013").toInt(),
                 input.value("layouts").toArray());
        if (commit)
            session.exportPath.clear();
    } else if (tool == "cad_files") {
        require(!input.contains("layouts") && !input.contains("scale") && !input.contains("dpi") &&
                    !input.contains("version"),
                "save");
        require(!session.destination.isEmpty(), "saveNew", "PERMISSION_DENIED");
        require(validGrant(session.destination), "destination", "PATH_NOT_GRANTED");
        if (commit) {
            auto saved = saveDrawing(*this, session.destination, false);
            require(saved["ok"].toBool(), "destination", "FILE_ERROR");
            drawing.markSaved();
            session.destination.clear();
        }
    } else if (tool == "cad_history") {
        bool redo = input["action"] == "redo";
        auto entry = drawing.top(redo);
        require(entry && input["undoId"] == "u" + QString::number(entry->id), "undoId",
                "STALE_REVISION");
        require(session.desktop || entry->origin == session.id, "undoId", "APPROVAL_REQUIRED");
        data["undoId"] = input["undoId"];
        if (commit) {
            session.beforeCommit();
            drawing.replay(redo);
        }
    } else {
        Arr steps = tool == "cad_execute" ? Arr{input} : input["commands"].toArray();
        Patch patch;
        patch.before = patch.after = drawing.layers();
        patch.oldSettings = patch.newSettings = drawing.drafting();
        Arr created, modified;
        size_t blockBudget = 100000;
        Obj results, output;
        QMap<QString, int> aliases;
        std::map<int, int> repairs;
        for (int i = 0; i < steps.size(); ++i) {
            if (session.progress && i % 16 == 0)
                session.progress(i, int(steps.size()));
            session.checkpoint();
            auto step = steps.at(i).toObject();
            try {
                auto name = step["command"].toString();
                auto args = step["args"].toObject();
                validate(args, schema(name)["inputSchema"].toObject(), "args.");
                int id = 0;
                if (name == "document.purge") {
                    require(session.desktop || session.destructive, "delete", "PERMISSION_DENIED");
                    output = purgeUnused(drawing, patch, args["category"].toString());
                    data["purged"] = output;
                } else if (name == "style.define") {
                    definePreset(patch.newSettings, args);
                    output = {{"name", args["name"]}};
                } else if (name == "parameter.define") {
                    auto key = args["name"].toString().toStdString();
                    require(sketch::identifierValid(key), "name");
                    patch.newSettings.network.parameters[key] =
                        args["expression"].toString().toStdString();
                    output = {{"name", args["name"]}};
                } else if (name == "edit.paste") {
                    id = drawing.nextId() + int(patch.added.size());
                    pasteFragment(drawing, patch, args, created, commit, blockBudget);
                } else if (name.startsWith("block.")) {
                    if (name == "block.remove")
                        require(session.desktop || session.destructive, "delete",
                                "PERMISSION_DENIED");
                    changeBlocks(drawing, patch, name, args, modified, blockBudget);
                    output = {{"name", args.value("destination").isString()
                                           ? args.value("destination")
                                           : args.value("name")}};
                } else if (name == "group.set" || name == "view.define" ||
                           name == "layout.define" || name.startsWith("ucs.") ||
                           name == "layer.order" || name == "layer.isolate")
                    output = organize(patch, name, args);
                else if (name == "layer.set") {
                    auto label = args["name"].toString();
                    checkLayer(label);
                    auto key = label.toStdString();
                    require(patch.after.contains(key) || patch.after.size() < 128, "name",
                            "RESOURCE_LIMIT");
                    if (!patch.after.contains(key))
                        patch.newSettings.order.push_back(key);
                    Layer layer{args["visible"].toBool(), args["locked"].toBool()};
                    require(session.desktop || !patch.after[key].locked || layer.locked, "locked",
                            "LOCKED_LAYER");
                    patch.after[key].visible = layer.visible;
                    patch.after[key].locked = layer.locked;
                    output = {{"layer", label}};
                } else if (name == "layer.rename" || name == "layer.remove") {
                    auto key = args["name"].toString().toStdString();
                    auto label = args["destination"].toString();
                    checkLayer(label);
                    auto dest = label.toStdString();
                    require(key != "0" && key != dest && patch.after.contains(key), "name");
                    require(!patch.after.at(key).locked, "name", "LOCKED_LAYER");
                    if (name == "layer.remove") {
                        require(session.desktop || session.destructive, "delete",
                                "PERMISSION_DENIED");
                        require(patch.after.contains(dest), "destination");
                        require(!patch.after.at(dest).locked, "destination", "LOCKED_LAYER");
                    } else {
                        require(!patch.after.contains(dest), "destination");
                        patch.after.emplace(dest, patch.after.at(key));
                    }
                    for (auto &item : patch.added)
                        if (item.layer == key)
                            item.layer = dest;
                    const auto &items = drawing.entities();
                    for (size_t offset = 0; offset < items.size(); ++offset) {
                        if (patch.erased.contains(offset))
                            continue;
                        const auto &old = items[offset];
                        auto staged = patch.changed.find(offset);
                        auto &source = staged == patch.changed.end() ? old : staged->second.second;
                        if (source.layer != key)
                            continue;
                        require(patch.changed.size() < 1024 || staged != patch.changed.end(),
                                "entities", "RESOURCE_LIMIT");
                        patch.changed.try_emplace(offset, old, old).first->second.second.layer =
                            dest;
                        if (!modified.contains(identifier(old.id)))
                            modified.append(identifier(old.id));
                    }
                    auto &d = patch.newSettings;
                    if (name == "layer.remove")
                        std::erase(d.order, key);
                    else
                        std::replace(d.order.begin(), d.order.end(), key, dest);
                    if (d.isolate == key)
                        d.isolate = name == "layer.remove" ? "" : dest;
                    for (auto &[sheetName, ptr] : d.sheets) {
                        auto updated = std::make_shared<Sheet>(*ptr);
                        for (auto &view : updated->views)
                            if (name == "layer.remove")
                                std::erase(view.hidden, key);
                            else
                                std::replace(view.hidden.begin(), view.hidden.end(), key, dest);
                        ptr = updated;
                    }
                    patch.after.erase(key);
                    output = {{"layer", label}};
                } else if (name == "layer.style") {
                    auto label = args["name"].toString();
                    auto k = label.toStdString();
                    require(patch.after.contains(k), "name");
                    auto &target = patch.after.at(k);
                    require(!target.locked, "name", "LOCKED_LAYER");
                    style(target, args);
                    output = {{"layer", label}};
                } else if (name.startsWith("modify.") || name.startsWith("constraint.")) {
                    auto target = args["entity"];
                    if (target.isString()) {
                        id = target.toString().mid(1).toInt();
                        require(id > 0 && identifier(id) == target && id < drawing.nextId(),
                                "entity");
                    } else {
                        auto reference = target.toObject()["ref"].toString();
                        require(aliases.contains(reference), "entity.ref");
                        id = aliases[reference];
                    }
                    Entity *entity;
                    size_t index = 0;
                    bool staged = false;
                    if (id >= drawing.nextId())
                        entity = &patch.added.at(id - drawing.nextId());
                    else {
                        auto &items = drawing.entities();
                        auto it = std::lower_bound(items.begin(), items.end(), id,
                                                   [](auto &e, int id) { return e.id < id; });
                        require(it != items.end() && it->id == id, "entity");
                        index = it - items.begin();
                        require(!patch.erased.contains(index), "entity");
                        auto [row, inserted] =
                            patch.changed.try_emplace(it - items.begin(), *it, *it);
                        staged = inserted;
                        entity = &row->second.second;
                    }
                    require(!patch.after.at(entity->layer).locked, "entity", "LOCKED_LAYER");
                    if (name == "modify.delete") {
                        require(session.desktop || session.destructive, "delete",
                                "PERMISSION_DENIED");
                        require(id < drawing.nextId(), "entity");
                        require(entity->drivers.empty(), "entity", "CONSTRAINT_CONFLICT");
                        auto &groups = patch.newSettings.groups;
                        for (auto &[_, ids] : groups)
                            std::erase(ids, id);
                        std::erase_if(groups, [](auto &g) { return g.second.empty(); });
                        patch.erased.emplace(index, patch.changed.at(index).first);
                        patch.changed.erase(index);
                        if (modified.contains(identifier(id))) {
                            for (int j = 0; j < modified.size(); ++j)
                                if (modified.at(j) == identifier(id)) {
                                    modified.removeAt(j);
                                    break;
                                }
                        }
                    } else {
                        EditResult change;
                        auto previous = entity->shape;
                        auto &net = patch.newSettings.network;
                        if (name == "constraint.bind" || name == "constraint.set") {
                            auto kind = args.value("kind").toString().toStdString();
                            auto key = std::make_pair(id, kind);
                            if (name == "constraint.set") {
                                require(!net.bindings.contains(key), "expression",
                                        "CONSTRAINT_CONFLICT");
                                setDriver(*entity, args);
                            } else if (args["action"] == "remove") {
                                require(net.bindings.erase(key) == 1, "kind");
                                entity->drivers.erase(kind);
                            } else {
                                require(net.bindings.contains(key) ||
                                            !entity->drivers.contains(kind),
                                        "kind", "CONSTRAINT_CONFLICT");
                                net.bindings[key] = args["expression"].toString().toStdString();
                            }
                        } else if (name == "modify.reassociate") {
                            auto replacement = args["replacement"];
                            int to = replacement.isString()
                                         ? entityNumber(replacement)
                                         : aliases.value(replacement.toObject()["ref"].toString());
                            require(to > 0 && (!replacement.isString() || to < drawing.nextId()),
                                    "replacement");
                            reconnect(*entity, entityNumber(args["previous"]), to);
                            repairs[id] = i;
                        } else if (args.contains("other")) {
                            auto ref = args["other"];
                            int other = 0;
                            if (ref.isString()) {
                                other = ref.toString().mid(1).toInt();
                                require(other > 0 && identifier(other) == ref &&
                                            other < drawing.nextId(),
                                        "other");
                            } else
                                other = aliases.value(ref.toObject()["ref"].toString());
                            require(other && other != id, "other");
                            bool editBoth = name == "modify.fillet" || name == "modify.chamfer";
                            Entity *second = nullptr;
                            Entity boundary;
                            if (other >= drawing.nextId())
                                second = &patch.added.at(other - drawing.nextId());
                            else {
                                const auto &items = drawing.entities();
                                auto it = std::lower_bound(
                                    items.begin(), items.end(), other,
                                    [](const Entity &e, int id) { return e.id < id; });
                                size_t offset = it - items.begin();
                                require(it != items.end() && it->id == other &&
                                            !patch.erased.contains(offset),
                                        "other");
                                if (editBoth)
                                    second = &patch.changed.try_emplace(offset, *it, *it)
                                                  .first->second.second;
                                else {
                                    boundary = patch.changed.contains(offset)
                                                   ? patch.changed.at(offset).second
                                                   : *it;
                                    second = &boundary;
                                }
                            }
                            if (editBoth) {
                                require(!patch.after.at(second->layer).locked, "other",
                                        "LOCKED_LAYER");
                                if (other < drawing.nextId() &&
                                    !modified.contains(identifier(other)))
                                    modified.append(identifier(other));
                            }
                            auto boundaryBefore = second->shape;
                            if (name == "constraint.link") {
                                auto next = relation(other, args);
                                if (args["action"] == "remove") {
                                    require(net.links.contains(id) && net.links.at(id) == next,
                                            "kind");
                                    net.links.erase(id);
                                } else {
                                    require(!net.links.contains(id) || net.links.at(id) != next,
                                            "kind", "REDUNDANT_CONSTRAINT");
                                    net.links[id] = next;
                                }
                            } else if (name == "modify.match") {
                                if (args["fields"] != "format")
                                    editEntity(*entity, "modify.layer",
                                               {{"layer", QString::fromStdString(second->layer)}},
                                               patch.after);
                                if (args["fields"] != "layer") {
                                    auto dst = std::get_if<Annotation>(&entity->shape);
                                    auto src = std::get_if<Annotation>(&second->shape);
                                    require(dst && src && src->type == dst->type, "other",
                                            "UNSUPPORTED_ENTITY");
                                    auto style = annotationData(*src)["style"].toObject();
                                    style.remove("override");
                                    style["height"] = src->height;
                                    auto keep = dst->overrideText;
                                    applyStyle(*dst, style);
                                    dst->overrideText = keep;
                                }
                            } else
                                change = corner(*entity, *second, name, args);
                            if (editBoth)
                                verifyEdit(*second, boundaryBefore);
                        } else
                            change = editEntity(*entity, name, args, patch.after);

                        if (name != "constraint.set")
                            verifyEdit(*entity, previous);
                        if (change.modified)
                            resolveBlock(*entity, patch.newSettings.blocks, blockBudget);
                        if (!change.modified && staged)
                            patch.changed.erase(index);
                        if (change.modified && id < drawing.nextId() &&
                            !modified.contains(identifier(id)))
                            modified.append(identifier(id));
                        require(drawing.entities().size() + patch.added.size() +
                                            change.copies.size() <=
                                        100000 &&
                                    patch.added.size() + change.copies.size() <= 1024,
                                "commands", "RESOURCE_LIMIT");
                        bool first = true;
                        for (auto &item : change.copies) {
                            resolveBlock(item, patch.newSettings.blocks, blockBudget);
                            item.id = drawing.nextId() + int(patch.added.size());
                            if (first) {
                                id = item.id;
                                first = false;
                            }
                            created.append(commit ? identifier(item.id)
                                                  : "preview:" + QString::number(item.id));
                            patch.added.push_back(std::move(item));
                        }
                    }
                } else {
                    require(drawing.entities().size() + patch.added.size() < 100000, "commands",
                            "RESOURCE_LIMIT");
                    auto layer = args.value("layer").toString("0").toStdString();
                    if (args.contains("entity")) {
                        auto resolve = [&](Value v) -> Value {
                            if (v.isString()) {
                                require(entityNumber(v) < drawing.nextId(), "entity");
                                return v;
                            }
                            auto ref = v.toObject()["ref"].toString();
                            require(aliases.contains(ref), "entity.ref");
                            return identifier(aliases[ref]);
                        };
                        args["entity"] = resolve(args["entity"]);
                        if (args.contains("other"))
                            args["other"] = resolve(args["other"]);
                        for (auto field : {"holes", "boundary"})
                            if (args.contains(field)) {
                                Arr ids;
                                for (auto v : args[field].toArray())
                                    ids.append(resolve(v));
                                args[field] = ids;
                            }
                    }
                    require(patch.after.contains(layer), "layer");
                    require(!patch.after.at(layer).locked, "layer", "LOCKED_LAYER");
                    id = drawing.nextId() + int(patch.added.size());
                    if (args.contains("preset")) {
                        auto key = args.take("preset").toString().toStdString();
                        auto &table = patch.newSettings.presets;
                        require(table.contains(key), "preset");
                        auto style = presetStyle(*table.at(key));
                        if (name == "draw.text" || name == "draw.leader") {
                            for (auto k : {"tolerance", "decimalSeparator", "precision",
                                           "alternate", "prefix", "suffix", "plus", "minus"})
                                style.remove(k);
                        }
                        auto overrides = args.value("style").toObject();
                        for (auto k : overrides.keys())
                            style[k] = overrides.value(k);
                        args["style"] = style;
                    }
                    patch.added.push_back({id, construct(name, args), layer});
                    resolveBlock(patch.added.back(), patch.newSettings.blocks, blockBudget);
                    created.append(commit ? identifier(id) : "preview:" + QString::number(id));
                }
                if (id)
                    output = {{"entityId", commit || id < drawing.nextId()
                                               ? identifier(id)
                                               : "preview:" + QString::number(id)}};
                if (step.contains("as")) {
                    auto alias = step["as"].toString();
                    require(!results.contains(alias), "as");
                    results[alias] = output;
                    if (id)
                        aliases[alias + ".entityId"] = id;
                }
            } catch (Failure f) {
                f.step = i;
                throw f;
            }
        }
        // Enforce the native reader's expansion limit across successive commits.
        if (!patch.newSettings.blocks.empty()) {
            size_t total = 0;
            auto count = [&](const Entity &e) {
                if (auto b = std::get_if<Block>(&e.shape); b && b->resolved)
                    total += b->resolved->expansionCost;
            };
            for (auto &e : patch.added)
                count(e);
            for (size_t i = 0; i < drawing.entities().size(); ++i)
                if (!patch.erased.contains(i))
                    count(patch.changed.contains(i) ? patch.changed.at(i).second
                                                    : drawing.entities()[i]);
            require(total <= 100000, "blocks", "RESOURCE_LIMIT");
        }
        // Re-evaluate linked dimensions against the staged state, including earlier batch edits.
        Lookup lookup = [&](int key) -> const Entity * {
            if (key >= drawing.nextId()) {
                size_t i = key - drawing.nextId();
                return i < patch.added.size() ? &patch.added[i] : nullptr;
            }
            auto &items = drawing.entities();
            auto e = byId(items, key);
            if (!e)
                return nullptr;
            size_t index = e - items.data();
            if (patch.erased.contains(index))
                return nullptr;
            return patch.changed.contains(index) ? &patch.changed.at(index).second : e;
        };
        if (patch.newSettings.groups != patch.oldSettings.groups)
            for (auto &[_, ids] : patch.newSettings.groups)
                for (auto id : ids)
                    require(id < drawing.nextId() && lookup(id), "ids");
        solveNetwork(patch.newSettings.network, lookup, [&](Entity e) {
            require(!patch.after.at(e.layer).locked, identifier(e.id), "LOCKED_LAYER");
            if (e.id >= drawing.nextId())
                patch.added.at(e.id - drawing.nextId()) = std::move(e);
            else {
                auto old = byId(drawing.entities(), e.id);
                size_t index = old - drawing.entities().data();
                if (!modified.contains(identifier(e.id)))
                    modified.append(identifier(e.id));
                patch.changed[index] = {*old, std::move(e)};
            }
        });
        for (auto &item : patch.added)
            if (auto mark = std::get_if<Annotation>(&item.shape)) {
                require(updateAnnotation(*mark, lookup), "entity",
                        mark->type == "hatch" ? "INVALID_REGION" : "UNSUPPORTED_ENTITY");
            }
        if (!patch.changed.empty() || !patch.erased.empty()) {
            for (size_t i = 0; i < drawing.entities().size(); i++) {
                auto &old = drawing.entities()[i];
                if (!std::holds_alternative<Annotation>(old.shape) || patch.erased.contains(i))
                    continue;
                auto next = *lookup(old.id);
                auto &mark = std::get<Annotation>(next.shape);
                if (!mark.source)
                    continue;
                auto affected = [&](int key) {
                    return modified.contains(identifier(key)) || !lookup(key);
                };
                if (!affected(mark.source) && (!mark.reference || !affected(mark.reference)) &&
                    !std::any_of(mark.boundary.begin(), mark.boundary.end(), affected) &&
                    !std::any_of(mark.holes.begin(), mark.holes.end(), affected) &&
                    !patch.changed.contains(i))
                    continue;
                require(!patch.after.at(next.layer).locked, "layer", "LOCKED_LAYER");
                if (!updateAnnotation(mark, lookup) && repairs.contains(old.id)) {
                    Failure failure{mark.type == "hatch" ? "INVALID_REGION" : "UNSUPPORTED_ENTITY",
                                    "replacement"};
                    failure.step = repairs.at(old.id);
                    throw failure;
                }
                patch.changed[i] = {old, next};
                if (!modified.contains(identifier(old.id)))
                    modified.append(identifier(old.id));
            }
        }
        if (tool == "cad_execute") {
            for (auto k : output.keys())
                data[k] = output[k];
        } else {
            if (!created.empty())
                data["created"] = created;
            if (!modified.empty())
                data["modified"] = modified;
        }
        if (created.size() > 1)
            data["created"] = created;
        if (!patch.erased.empty()) {
            Arr ids;
            for (auto &[_, entity] : patch.erased)
                ids.append(identifier(entity.id));
            data["deleted"] = ids;
        }
        if (!results.empty())
            data["results"] = results;
        if (commit) {
            session.beforeCommit();
            drawing.commit(std::move(patch),
                           session.desktop ? "Desktop" : session.id.toStdString());
            data["undoId"] = "u" + QString::number(drawing.revision());
        } else if (session.desktop && input["mode"] == "preview") {
            for (auto &[_, pair] : patch.changed)
                session.preview.push_back(pair.second);
            for (auto &e : patch.added)
                session.preview.push_back(e);
        }
    }
    Obj reply{{"ok", true}, {"doc", handle}, {"rev", drawing.revision()}, {"data", data}};
    if (data.contains("purged"))
        reply["untrusted"] = Arr{"data"};
    if (commit) {
        if (!session.desktop) {
            auto token = session.id + "/" + key;
            Obj info{{"status", "committed"}, {"revision", drawing.revision()}, {"tool", tool}};
            if (data.contains("undoId"))
                info["undoId"] = data["undoId"];
            outcomes[token] = info;
            outcomeKeys.enqueue(token);
            if (outcomeKeys.size() > 128)
                outcomes.remove(outcomeKeys.dequeue());
        }
        session.receipts[key] = {hash, reply};
        session.order.enqueue(key);
        if (session.order.size() > 128)
            session.receipts.remove(session.order.dequeue());
    }
    return reply;
}
} // namespace cad
