#include "blocks.h"
#include "document/association.h"
#include "geometry/transform.h"
#include <set>
namespace cad {
Obj blockData(const Blocks &blocks) {
    Obj out;
    for (auto &[name, definition] : blocks) {
        Arr parts;
        for (auto &part : definition->members) {
            auto data = parameters(part);
            data["type"] = kind(part);
            parts.append(data);
        }
        Obj row{{"base", xy(definition->base)}, {"members", parts}};
        Arr attributes;
        for (auto &[tag, label] : definition->attributes)
            attributes.append(Obj{{"tag", QString::fromStdString(tag)},
                                  {"value", QString::fromStdString(label.text)},
                                  {"position", xy(label.position)},
                                  {"height", label.height},
                                  {"rotation", label.rotation}});
        if (!attributes.empty())
            row["attributes"] = attributes;
        out[QString::fromStdString(name)] = row;
    }
    return out;
}
void defineBlock(Blocks &blocks, Obj args) {
    validate(args, schema("block.define")["inputSchema"].toObject(), "block.");
    auto label = args["name"].toString();
    checkLayer(label);
    auto def = std::make_shared<Definition>();
    def->base = point(args["base"]);
    for (auto v : args["members"].toArray()) {
        auto row = v.toObject();
        auto type = row.take("type").toString();
        auto name = creationCommand(type);
        require(!row.contains("layer") && !type.startsWith("dimension.") && type != "hatch" &&
                    type != "leader" && type != "holeCallout" && type != "centerMark" &&
                    type != "text" && type != "xline" && type != "ray" &&
                    schema(name)["native"].toBool(true),
                "members", "UNSUPPORTED_ENTITY");
        def->members.push_back(construct(name, row));
    }
    for (auto v : args.value("attributes").toArray()) {
        auto row = v.toObject();
        auto tag = row["tag"].toString();
        checkLayer(tag);
        Annotation attribute;
        attribute.type = "text";
        attribute.text = row["value"].toString().toStdString();
        attribute.position = point(row["position"]);
        attribute.height = row["height"].toDouble();
        attribute.rotation = row["rotation"].toDouble();
        require(attribute.valid() && def->attributes.emplace(tag.toStdString(), attribute).second,
                "attributes");
    }
    blocks[label.toStdString()] = def;
    require(blocks.size() <= 128, "blocks", "RESOURCE_LIMIT");
}
static void validateValues(const Block &ref, const Blocks &blocks) {
    require(blocks.contains(ref.name), QString::fromStdString(ref.name), "BLOCK_REFERENCE");
    for (auto &[tag, _] : ref.attributes)
        require(blocks.at(ref.name)->attributes.contains(tag), QString::fromStdString(tag),
                "BLOCK_REFERENCE");
}
static void visit(const Blocks &blocks, const std::string &name, std::set<std::string> &path,
                  size_t &budget) {
    require(blocks.contains(name), QString::fromStdString(name), "BLOCK_REFERENCE");
    require(path.insert(name).second, QString::fromStdString(name), "BLOCK_CYCLE");
    require(path.size() <= 16, "blocks", "RESOURCE_LIMIT");
    for (auto &shape : blocks.at(name)->members) {
        require(budget > 0, "blocks", "RESOURCE_LIMIT");
        --budget;
        if (auto b = std::get_if<Block>(&shape)) {
            validateValues(*b, blocks);
            visit(blocks, b->name, path, budget);
        }
    }
    path.erase(name);
}
void validateBlocks(const Blocks &blocks) {
    std::set<std::string> path;
    size_t budget = 65536;
    for (auto &[name, _] : blocks)
        visit(blocks, name, path, budget);
}
static void expand(const Block &ref, const Blocks &blocks, BlockContents &out, size_t &budget) {
    validateValues(ref, blocks);
    auto &def = *blocks.at(ref.name);
    Similarity transform{def.base, ref.angle, ref.scale};
    auto append = [&](const Shape &s) {
        require(budget > 0 && out.parts.size() < 1024, "block", "RESOURCE_LIMIT");
        --budget;
        auto shape = transform(s);
        std::visit(
            [&](auto &v) {
                translate(v, ref.position - def.base);
                require(v.valid(), "members", "DEGENERATE_GEOMETRY");
            },
            shape);
        if (auto b = std::get_if<Block>(&shape))
            expand(*b, blocks, out, budget);
        else {
            auto box = bounds(shape);
            if (out.parts.empty())
                out.box = box;
            out.box.include(box.low);
            out.box.include(box.high);
            out.length += std::visit([](auto &s) { return s.length(); }, shape);
            out.parts.push_back(std::move(shape));
        }
    };
    for (auto &s : def.members)
        append(s);
    for (auto &[tag, label] : def.attributes) {
        auto mark = label;
        if (ref.attributes.contains(tag))
            mark.text = ref.attributes.at(tag);
        mark.height *= ref.scale;
        mark.rotation = positiveAngle(mark.rotation + ref.angle);
        mark.position = transform(mark.position);
        append(mark);
    }
}
void resolveBlock(Entity &item, const Blocks &blocks, size_t &budget) {
    if (auto b = std::get_if<Block>(&item.shape)) {
        auto out = std::make_shared<BlockContents>();
        auto before = budget;
        expand(*b, blocks, *out, budget);
        out->expansionCost = before - budget;
        b->resolved = out;
    }
}
void changeBlocks(const Document &model, Patch &patch, const QString &command, Obj args,
                  Arr &modified, size_t &budget) {
    auto &blocks = patch.newSettings.blocks;
    auto name = args["name"].toString().toStdString();
    if (command == "block.capture") {
        Arr parts;
        for (auto val : args.take("ids").toArray()) {
            auto e = byId(model.entities(), entityNumber(val));
            require(e, "ids");
            size_t i = e - model.entities().data();
            require(!patch.erased.contains(i), "ids");
            if (patch.changed.contains(i))
                e = &patch.changed.at(i).second;
            require(e->drivers.empty(), "ids", "CONSTRAINT_CONFLICT");
            auto row = parameters(e->shape);
            row["type"] = kind(e->shape);
            parts.append(row);
        }
        args["members"] = parts;
    }
    if (command == "block.duplicate") {
        auto dest = args["destination"].toString();
        checkLayer(dest);
        require(blocks.contains(name) && !blocks.contains(dest.toStdString()) &&
                    blocks.size() < 128,
                "destination");
        blocks[dest.toStdString()] = blocks.at(name);
        return;
    }
    auto replacement = args.value("destination").toString().toStdString();
    auto rename = [&](Shape &shape) {
        if (command == "block.rename")
            if (auto b = std::get_if<Block>(&shape); b && b->name == name)
                b->name = replacement;
    };
    if (command == "block.rename") {
        checkLayer(args.value("destination").toString());
        require(blocks.contains(name) && !blocks.contains(replacement), "destination");
        blocks.emplace(replacement, blocks.at(name));
        blocks.erase(name);
        for (auto &[key, def] : blocks) {
            auto updated = std::make_shared<Definition>(*def);
            for (auto &part : updated->members)
                rename(part);
            def = updated;
        }
    } else if (command == "block.remove")
        require(blocks.erase(name) == 1, "name", "BLOCK_REFERENCE");
    else
        defineBlock(blocks, args);
    validateBlocks(blocks);
    std::set<std::string> affected{name};
    if (command == "block.rename")
        affected.insert(replacement);
    for (size_t n = 0; n < blocks.size(); ++n) {
        auto size = affected.size();
        for (auto &[key, def] : blocks)
            for (auto &member : def->members)
                if (auto b = std::get_if<Block>(&member); b && affected.contains(b->name))
                    affected.insert(key);
        if (size == affected.size())
            break;
    }
    auto affectedRef = [&](const Entity &e) {
        auto b = std::get_if<Block>(&e.shape);
        return b && affected.contains(b->name);
    };
    for (auto &e : patch.added)
        if (affectedRef(e)) {
            require(!patch.after.at(e.layer).locked, "layer", "LOCKED_LAYER");
            rename(e.shape);
            resolveBlock(e, blocks, budget);
        }
    for (size_t i = 0; i < model.entities().size(); ++i) {
        auto &old = model.entities()[i];
        if (patch.erased.contains(i) ||
            !affectedRef(patch.changed.contains(i) ? patch.changed.at(i).second : old))
            continue;
        auto &e = patch.changed.try_emplace(i, old, old).first->second.second;
        require(!patch.after.at(e.layer).locked, "layer", "LOCKED_LAYER");
        require(patch.changed.size() <= 1024, "entities", "RESOURCE_LIMIT");
        rename(e.shape);
        resolveBlock(e, blocks, budget);
        if (!modified.contains(identifier(e.id)))
            modified.append(identifier(e.id));
    }
}
} // namespace cad
