#include "canvas.h"
#include "commands/edit.h"
#include "document/association.h"
#include "geometry/picking.h"
#include "paint.h"
#include <QMouseEvent>
#include <QPainter>
namespace cad {
Canvas::Canvas(const DocumentService &service) : service(service) {
    setObjectName("canvas");
    setAccessibleName(tr("Model space"));
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setCursor(Qt::CrossCursor);
}
QPointF Canvas::screen(Point p) const {
    return {width() / 2. + (p.x - center.x) * scale, height() / 2. - (p.y - center.y) * scale};
}
Point Canvas::world(QPointF p) const {
    return center + Point{p.x() - width() / 2., height() / 2. - p.y()} * (1 / scale);
}
void Canvas::prepareDisplay(Box view) {
    const auto &model = service.model();
    auto size = view.high - view.low;
    auto span = display.region.high - display.region.low;
    if (display.revision == model.revision() && display.doc == service.doc() &&
        inside(display.region, view.low) && inside(display.region, view.high) &&
        span.x <= size.x * 4 && span.y <= size.y * 4)
        return;
    // Leave room for a short pan without re-querying and sorting the same entities.
    // Store offsets, not references into containers that history or load can replace.
    auto margin = size * .25;
    display.region = {view.low - margin, view.high + margin};
    display.items.clear();
    display.layers.clear();
    std::map<std::string, int> layerIndex;
    for (auto &[key, layer] : model.layers()) {
        layerIndex[key] = int(display.layers.size());
        display.layers.push_back(layer);
    }
    auto hits = model.within(display.region);
    display.items.reserve(hits.size());
    for (auto offset : hits) {
        auto &entity = model.entities()[offset];
        if (!model.visible(entity))
            continue;
        auto segment = std::get_if<Line>(&entity.shape);
        display.items.push_back(
            {offset, segment ? layerIndex.at(entity.layer) : -1, segment ? *segment : Line{}});
    }
    display.doc = service.doc();
    display.revision = model.revision();
}

void Canvas::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.fillRect(rect(), background);
    const bool light = background.lightness() >= 145;
    const ScreenStyle style{background, trueWeights ? scale : 0.};
    double grid = std::pow(10., std::ceil(std::log10(18. / scale))) * scale;
    auto frame = service.model().drafting().frame();
    auto origin = screen(frame.origin);
    p.save();
    auto mid = QPointF(width() / 2., height() / 2.);
    p.translate(mid);
    p.rotate(-frame.angle * 360 / fullTurn);
    auto local = frame.local(center);
    auto radius = std::hypot(width(), height()) * .5;
    p.setPen(light ? QColor(0, 0, 0, 36) : QColor(190, 224, 255, 32));
    for (double x = std::remainder(-local.x * scale, grid) - std::ceil(radius / grid) * grid;
         x <= radius; x += grid)
        p.drawLine(QPointF(x, -radius), QPointF(x, radius));
    for (double y = std::remainder(local.y * scale, grid) - std::ceil(radius / grid) * grid;
         y <= radius; y += grid)
        p.drawLine(QPointF(-radius, y), QPointF(radius, y));
    p.restore();
    p.setPen(QPen((light ? QColor("#126840") : QColor("#66ccab")), 2));
    p.drawLine(origin, screen(frame.world({0, 30 / scale})));
    p.setPen(QPen((light ? QColor("#a52c00") : QColor("#f68a74")), 2));
    p.drawLine(origin, screen(frame.world({30 / scale, 0})));
    p.setRenderHint(QPainter::Antialiasing);
    auto drawArc = [&](const Arc &arc) {
        auto r = scale * arc.radius;
        auto c = screen(arc.center);
        p.drawArc(QRectF(c.x() - r, c.y() - r, 2 * r, 2 * r),
                  qRound(arc.startAngle * 5760 / fullTurn), qRound(arc.sweep * 5760 / fullTurn));
    };
    Box view{world({0, double(height())}), world({double(width()), 0})};
    // Batch consecutive plain lines only. Flush before a style change or an overlay
    // so entity order and individual grip/hover painting remain unchanged.
    prepareDisplay(view);
    auto &lines = display.batch;
    lines.clear();
    const Layer *current = nullptr;
    auto flush = [&] {
        if (lines.empty())
            return;
        p.save();
        p.setPen(layerPen(*current, 0, false, style));
        p.drawLines(lines.data(), int(lines.size()));
        p.restore();
        lines.clear();
    };
    std::vector<std::pair<QPointF, QString>> labels;
    auto append = [&](const Layer &layer, const Line &segment) {
        if (current != &layer) {
            flush();
            current = &layer;
        }
        lines.emplace_back(screen(segment.start), screen(segment.end));
    };
    const bool plain = selection.isEmpty() && hover.isEmpty() && !showConstraints;
    for (const auto &item : display.items) {
        if (plain && item.lineLayer >= 0) {
            if (item.segment.bounds().overlaps(view))
                append(display.layers[item.lineLayer], item.segment);
            continue;
        }
        const auto &e = service.model().entities()[item.offset];
        if (!construction && std::holds_alternative<Construction>(e.shape))
            continue;
        if (!bounds(e.shape).overlaps(view))
            continue;
        const auto id = selection.empty() && hover.isEmpty() ? QString{} : identifier(e.id);
        bool active = !selection.empty() && selection.contains(id);
        bool highlighted = tool.isEmpty() && !hover.isEmpty() && hover == id && !active;
        if (showConstraints && labels.size() < 256) {
            const auto &links = service.model().drafting().network.links;
            QStringList terms;
            for (auto &[name, value] : e.drivers) {
                auto label = QString::fromStdString(name);
                if (name == "horizontal")
                    label = "↔";
                else if (name == "vertical")
                    label = "↕";
                else if (name != "fixed" && name != "anchor")
                    label += "=" + QString::number(value, 'g', 6);
                terms << label;
            }
            if (auto link = links.find(e.id); link != links.end())
                terms << QString::fromStdString(link->second.kind) + " → " +
                             identifier(link->second.source);
            if (!terms.empty())
                labels.emplace_back(screen(sketch::origin(e.shape)) + QPointF(8, 10),
                                    terms.join(" · "));
        }
        if (auto line = std::get_if<Line>(&e.shape); line && !active && !highlighted) {
            append(display.layers[item.lineLayer], *line);
            continue;
        }
        flush();
        p.save();
        if (auto c = std::get_if<Construction>(&e.shape)) {
            if (auto line = c->clip(view)) {
                p.setPen(QPen(active ? (light ? QColor("#984900") : QColor("#ffbf57"))
                                     : (light ? QColor("#18537e") : QColor("#76a9c7")),
                              1, Qt::DashDotLine));
                p.drawLine(screen(line->start), screen(line->end));
            }
        } else
            paintEntity(p, service.model(), e, scale, screen({}), active, 0, false, style);
        if (highlighted) {
            p.setPen(QPen((light ? QColor("#146560") : QColor("#71dfd7")), 1, Qt::DotLine));
            auto box = bounds(e.shape);
            if (!std::holds_alternative<Construction>(e.shape))
                p.drawRect(
                    QRectF(screen(box.low), screen(box.high)).normalized().adjusted(-3, -3, 3, 3));
        }
        if (active && selection.size() == 1 && !service.model().layers().at(e.layer).locked) {
            p.setBrush((light ? QColor("#984900") : QColor("#ffbf57")));
            p.setPen(background);
            for (auto v : grips(e.shape))
                p.drawRect(QRectF(screen(v) - QPointF(4, 4), QSizeF(8, 8)));
        }
        p.restore();
    }
    flush();
    for (const auto &[at, text] : labels) {
        p.save();
        auto box = p.fontMetrics().boundingRect(text).adjusted(-4, -2, 4, 2);
        box.moveTopLeft(at.toPoint());
        p.fillRect(box, QColor("#173b43"));
        p.setPen(QColor("#94f4cc"));
        p.drawText(box, Qt::AlignCenter, text);
        p.restore();
    }
    if (selecting) {
        bool crossing = screen(cursor).x() < drag.x();
        auto ink = crossing ? (light ? QColor("#08783e") : QColor("#62d69a"))
                            : (light ? QColor("#155aab") : QColor("#72baff"));
        p.setPen(QPen(ink, 1, crossing ? Qt::DashLine : Qt::SolidLine));
        ink.setAlpha(35);
        p.setBrush(ink);
        p.drawRect(QRectF(drag, screen(cursor)).normalized());
        p.setBrush(Qt::NoBrush);
    }
    if (grip && revision == service.model().revision()) {
        auto ghost = *grip;
        try {
            editEntity(ghost, "modify.vertex", {{"position", xy(cursor)}, {"index", gripIndex}},
                       service.model().layers());
            p.save();
            p.setOpacity(.65);
            paintEntity(p, service.model(), ghost, scale, screen({}), true, 0, false, style);
            p.restore();
        } catch (Failure) {
        }
    }
    if ((!tool.isEmpty() || zooming) && underMouse()) {
        auto at = screen(cursor);
        p.setPen(QPen((light ? QColor("#28536e") : QColor("#a2c5da")), 1));
        p.drawLine(at - QPointF(14, 0), at + QPointF(14, 0));
        p.drawLine(at - QPointF(0, 14), at + QPointF(0, 14));
    }
    if (marker) {
        auto candidate = &marker->point;
        p.setPen(QPen((light ? QColor("#146031") : QColor("#6eff93")), 2));
        p.drawText(screen(*candidate) + QPointF(10, -10), marker->name);
        p.drawRect(QRectF(screen(*candidate) - QPointF(5, 5), QSizeF(10, 10)));
    }
    if (first) {
        p.setPen(QPen((light ? QColor("#075660") : QColor("#59e8e2")), 1.5, Qt::DashLine));
        if (tool == "draw.polyline") {
            for (size_t i = 1; i < chain.size(); i++)
                p.drawLine(screen(chain[i - 1]), screen(chain[i]));
            p.drawLine(screen(*first), screen(cursor));
        } else if (arcStart)
            drawArc(Arc::fromDirections(*first, *arcStart, cursor));
        else if (tool == "draw.line")
            p.drawLine(screen(*first), screen(cursor));
        else if (tool == "draw.rectangle")
            p.drawRect(QRectF(screen(*first), screen(cursor)).normalized());
        else {
            double r = scale * (cursor - *first).norm();
            p.drawEllipse(screen(*first), r, r);
        }
    }
}
void Canvas::begin(QString name) {
    resetSnaps();
    zooming = false;
    tracking.reset();
    selecting = false;
    grip.reset();
    overlap.clear();
    hover.clear();
    arcStart.reset();
    chain.clear();
    tool = name;
    first.reset();
    selection.clear();
    update();
    changed();
}
Obj Canvas::state() const {
    QString next = tool.isEmpty()                   ? tr("Select an entity or choose a tool")
                   : first && tool == "draw.circle" ? tr("Pick rim or enter radius")
                   : first                          ? tr("End x,y")
                   : tool == "draw.line"            ? tr("Start x,y")
                   : tool == "draw.rectangle"       ? tr("Corner x,y")
                                                    : tr("Center x,y");
    if (tool == "draw.polyline")
        next = tr("Vertex %1 x,y. Enter finishes. Close connects to start.").arg(chain.size() + 1);
    if (tool == "draw.point")
        next = tr("Point x,y");
    if (tool == "draw.arc" && first)
        next = arcStart ? tr("Pick end direction, counterclockwise") : tr("Start x,y");
    if (zooming)
        next = tr("Drag a window to zoom. Esc cancels.");
    Obj result{{"center", xy(center)},
               {"cursor", xy(cursor)},
               {"pixelsPerMm", scale},
               {"construction", construction},
               {"canvasColor", background.name()},
               {"trueLineweights", trueWeights},
               {"constraintIcons", showConstraints},
               {"doc", service.doc()},
               {"rev", service.model().revision()},
               {"tool", zooming          ? "view.zoomWindow"
                        : tool.isEmpty() ? "select"
                                         : tool},
               {"step", arcStart ? 3
                        : first  ? 2
                                 : 1},
               {"units", "mm"},
               {"next", next},
               {"selection", selected()},
               {"selectionCount", selection.size()}};
    if (selection.size() <= 100) {
        auto ids = selection.values();
        ids.sort();
        result["ids"] = Arr::fromStringList(ids);
    }
    if (tool == "draw.polyline")
        result["step"] = int(chain.size() + 1);
    result["ucs"] = QString::fromStdString(service.model().drafting().active);
    result["snap"] = snap;
    result["aperture"] = aperture;
    Obj enabled;
    for (auto k : modes.keys())
        enabled[k] = modes.value(k);
    result["snapModes"] = enabled;
    if (!overrideMode.isEmpty())
        result["override"] = overrideMode;
    if (marker)
        result["candidate"] = Obj{{"kind", marker->name}, {"point", xy(marker->point)}};
    result["gridSnap"] = gridSnap;
    result["ortho"] = ortho;
    result["polar"] = polarTrack;
    if (arcStart)
        result["start"] = xy(*arcStart);
    if (first)
        result["first"] = xy(*first);
    return result;
}
void Canvas::pick(Point p, std::optional<double> radius) {
    resetSnaps();
    if (tool.isEmpty()) {
        overlap = picks(p);
        overlapIndex = 0;
        auto selected = overlap.value(0);
        if (!additive)
            selection.clear();
        if (!selected.isEmpty()) {
            if (selection.contains(selected))
                selection.remove(selected);
            else
                selection.insert(selected);
        }
    } else if (tool == "draw.polyline") {
        if (!p.valid() || chain.size() >= 256 || (first && !Line{*first, p}.valid())) {
            submit({});
            return;
        }
        if (!first)
            revision = service.model().revision();
        chain.push_back(p);
        first = cursor = p;
    } else if (tool == "draw.point") {
        if (!submit({{"command", tool},
                     {"args", Obj{{"position", xy(p)}}},
                     {"baseRev", service.model().revision()}}))
            return;
        tool.clear();
    } else if (tool == "draw.arc" && first && !arcStart) {
        if (!Line{*first, p}.valid()) {
            submit({});
            return;
        }
        arcStart = p;
    } else if (!first) {
        if (!p.valid()) {
            submit({});
            return;
        }
        first = p;
        cursor = p;
        revision = service.model().revision();
    } else {
        Obj args = tool == "draw.line" ? Obj{{"start", xy(*first)}, {"end", xy(p)}}
                                       : Obj{{"center", xy(*first)},
                                             {"radius", radius.value_or((p - *first).norm())}};
        if (tool == "draw.rectangle") {
            Box b{*first, *first};
            b.include(p);
            args = {{"min", xy(b.low)}, {"max", xy(b.high)}};
        }
        if (arcStart)
            args = parameters(Arc::fromDirections(*first, *arcStart, p));
        if (!submit({{"command", tool}, {"args", args}, {"baseRev", revision}}))
            return;
        first.reset();
        arcStart.reset();
        tool.clear();
    }
    update();
    changed();
}
void Canvas::enter(QString text) {
    text = text.trimmed();
    if (text.compare("PL", Qt::CaseInsensitive) == 0)
        return begin("draw.polyline");
    if (tool == "draw.polyline" &&
        (text.isEmpty() || text.compare("close", Qt::CaseInsensitive) == 0)) {
        Arr vertices;
        for (auto p : chain)
            vertices.append(xy(p));
        if (submit({{"command", tool},
                    {"args",
                     Obj{{"vertices", vertices}, {"closed", !text.isEmpty()}, {"bulges", Arr{}}}},
                    {"baseRev", revision}}))
            begin();
        return;
    }
    if (text.compare("P", Qt::CaseInsensitive) == 0)
        return begin("draw.point");
    if (text.compare("A", Qt::CaseInsensitive) == 0)
        return begin("draw.arc");
    if (text.compare("L", Qt::CaseInsensitive) == 0)
        return begin("draw.line");
    if (text.compare("C", Qt::CaseInsensitive) == 0)
        return begin("draw.circle");
    if (text.compare("REC", Qt::CaseInsensitive) == 0)
        return begin("draw.rectangle");
    bool relative = text.startsWith('@');
    if (relative)
        text.remove(0, 1);
    auto length = [](QString token) -> std::optional<double> {
        token = token.trimmed();
        double factor = 1;
        for (auto suffix : {"mm", "cm", "in", "ft", "m"})
            if (token.endsWith(suffix)) {
                factor =
                    QMap<QString, double>{
                        {"mm", 1}, {"cm", 10}, {"in", 25.4}, {"ft", 304.8}, {"m", 1000}}
                        .value(suffix);
                token.chop(int(QString(suffix).size()));
                break;
            }
        bool ok = false;
        auto value = token.toDouble(&ok) * factor;
        if (!ok || !std::isfinite(value))
            return {};
        return value;
    };
    auto frame = service.model().drafting().frame();
    if (!tool.isEmpty() && (!relative || first)) {
        bool polar = relative && text.contains('<');
        auto parts = text.split(polar ? '<' : ',');
        auto x = length(parts.first());
        if (parts.size() == 2 && x) {
            if (polar) {
                bool ok = false;
                double rad = parts.last().toDouble(&ok) * std::numbers::pi / 180;
                if (ok && std::isfinite(rad))
                    return pick(*first + frame.vector(Point{std::cos(rad), std::sin(rad)} * (*x)));
            } else if (auto y = length(parts.last()))
                return pick((relative ? *first : frame.origin) + frame.vector({*x, *y}));
        } else if (parts.size() == 1 && tool == "draw.circle" && first && x && !relative)
            return pick(*first, *x);
    }
    submit({});
}
void Canvas::keyPressEvent(QKeyEvent *e) {
    if (!(e->modifiers() & ~Qt::KeypadModifier) && !grip && !selecting) {
        QPointF delta;
        double factor = 1;
        switch (e->key()) {
        case Qt::Key_Plus:
        case Qt::Key_Equal:
            factor = 1.2;
            break;
        case Qt::Key_Minus:
            factor = 1 / 1.2;
            break;
        case Qt::Key_Left:
            delta.setX(48);
            break;
        case Qt::Key_Right:
            delta.setX(-48);
            break;
        case Qt::Key_Down:
            delta.setY(-48);
            break;
        case Qt::Key_Up:
            delta.setY(48);
            break;
        }
        if (!delta.isNull() || factor != 1) {
            navigate({width() * .5, height() * .5}, delta, factor, !e->isAutoRepeat());
            e->accept();
            return;
        }
    }
    if (tool == "draw.polyline" &&
        (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter || e->key() == Qt::Key_C)) {
        enter(e->key() == Qt::Key_C ? "close" : "");
        return;
    }
    if (tool.isEmpty() && e->matches(QKeySequence::SelectAll)) {
        selection.clear();
        for (auto &item : service.model().entities())
            if (shown(item))
                selection.insert(identifier(item.id));
        changed();
        update();
        return;
    }
    QWidget::keyPressEvent(e);
}
QStringList Canvas::picks(Point p) const {
    double radius = aperture / scale;
    Point r{radius, radius};
    std::vector<std::pair<double, int>> hits;
    for (auto i : service.model().within({p - r, p + r})) {
        auto &e = service.model().entities()[i];
        if (!shown(e))
            continue;
        auto distance = std::visit([&](auto &s) { return s.distance(p); }, e.shape);
        if (distance <= radius)
            hits.emplace_back(distance, -e.id);
    }
    std::sort(hits.begin(), hits.end());
    QStringList ids;
    for (auto [_, id] : hits)
        ids.append(identifier(-id));
    return ids;
}
void Canvas::cycle() {
    if (overlap.size() < 2)
        return;
    overlapIndex = (overlapIndex + 1) % overlap.size();
    selection = {overlap.at(overlapIndex)};
    changed();
    update();
}
void Canvas::mousePressEvent(QMouseEvent *e) {
    if (e->button() == Qt::MiddleButton)
        remember();
    drag = e->position();
    additive = e->modifiers().testFlag(Qt::ShiftModifier);
    if (e->button() != Qt::LeftButton)
        return;
    if (zooming) {
        selecting = true;
        cursor = world(drag);
        return;
    }
    if (!tool.isEmpty()) {
        pick(constrained(world(drag)));
        return;
    }
    auto &m = service.model();
    revision = m.revision();
    if (!additive && selection.size() == 1) {
        auto target = byId(m.entities(), selected().mid(1).toInt());
        if (target && shown(*target) && !m.layers().at(target->layer).locked) {
            auto points = grips(target->shape);
            for (size_t i = 0; i < points.size(); ++i)
                if ((points[i] - world(drag)).norm() * scale <= 6) {
                    grip = *target;
                    gripIndex = int(i);
                    cursor = points[i];
                    return;
                }
        }
    }
    cursor = world(drag);
    selecting = true;
}
void Canvas::mouseReleaseEvent(QMouseEvent *e) {
    if (e->button() != Qt::LeftButton)
        return;
    auto pos = e->position();
    bool click = (pos - drag).manhattanLength() < 4;
    if (grip) {
        auto id = identifier(grip->id);
        auto target = constrained(world(pos));
        grip.reset();
        resetSnaps();
        if (!click)
            submit({{"baseRev", revision},
                    {"command", "modify.vertex"},
                    {"args", Obj{{"entity", id}, {"position", xy(target)}, {"index", gripIndex}}}});
        update();
        return;
    }
    if (!selecting)
        return;
    selecting = false;
    if (zooming) {
        auto d = pos - drag;
        if (std::abs(d.x()) >= 4 && std::abs(d.y()) >= 4) {
            remember();
            center = world((pos + drag) * .5);
            scale = std::clamp(
                scale * std::min(width() / std::abs(d.x()), height() / std::abs(d.y())), 1e-7, 1e7);
        }
        zooming = false;
        changed();
        update();
        return;
    }
    if (click) {
        pick(world(pos));
        return;
    }
    auto a = world(drag), b = world(pos);
    Box box{a, a};
    box.include(b);
    if (!additive)
        selection.clear();
    overlap.clear();
    for (auto i : service.model().within(box)) {
        auto &item = service.model().entities()[i];
        if (shown(item) && windowHit(item.shape, box, pos.x() < drag.x())) {
            auto key = identifier(item.id);
            if (additive && selection.contains(key))
                selection.remove(key);
            else
                selection.insert(key);
        }
    }
    changed();
    update();
}
void Canvas::mouseMoveEvent(QMouseEvent *e) {
    if (e->buttons() & Qt::MiddleButton) {
        center = center + world(drag) - world(e->position());
        drag = e->position();
    }
    cursor = world(e->position());
    cursor = constrained(cursor);
    notifyPointer();
    if (tool.isEmpty() && !grip && !selecting)
        hover = picks(cursor).value(0);
    update();
}
void Canvas::notifyPointer() {
    if (pointer)
        pointer(state());
}
void Canvas::remember() {
    if (cameras.size() == 32)
        cameras.pop_front();
    cameras.push_back({center, scale});
}
void Canvas::zoomWindow() {
    begin();
    zooming = true;
    changed();
    setFocus();
}
void Canvas::previousView() {
    if (cameras.empty())
        return;
    center = cameras.back().center;
    scale = cameras.back().scale;
    cameras.pop_back();
    resetSnaps();
    changed();
    update();
}
void Canvas::navigate(QPointF at, QPointF delta, double factor, bool start) {
    if (!std::isfinite(factor) || factor <= 0 || !std::isfinite(delta.x()) ||
        !std::isfinite(delta.y()))
        return;
    if (start)
        remember();
    auto anchor = world(at);
    scale = std::clamp(scale * factor, 1e-7, 1e7);
    center = center + anchor - world(at + delta);
    cursor = world(at);
    hover.clear();
    resetSnaps();
    notifyPointer();
    update();
}
bool Canvas::event(QEvent *event) {
    if (event->type() != QEvent::NativeGesture)
        return QWidget::event(event);
    auto gesture = static_cast<QNativeGestureEvent *>(event);
    switch (gesture->gestureType()) {
    case Qt::BeginNativeGesture:
    case Qt::EndNativeGesture:
        navigating = false;
        break;
    case Qt::ZoomNativeGesture:
        navigate(gesture->position(), {}, 1 + gesture->value(), !navigating);
        navigating = true;
        break;
    case Qt::PanNativeGesture:
        navigate(gesture->position(), gesture->delta(), 1, !navigating);
        navigating = true;
        break;
    default:
        return QWidget::event(event);
    }
    event->accept();
    return true;
}
void Canvas::wheelEvent(QWheelEvent *e) {
    const auto phase = e->phase();
    if (phase == Qt::ScrollBegin || phase == Qt::NoScrollPhase)
        navigating = false;
    // Pixel deltas are already in logical screen coordinates and include
    // the platform's natural-scrolling preference.
    if (!e->pixelDelta().isNull()) {
        navigate(e->position(), e->pixelDelta(), 1, !navigating);
        navigating = true;
    } else if (e->angleDelta().y()) {
        navigate(e->position(), {}, std::pow(1.2, e->angleDelta().y() / 120.), !navigating);
        navigating = true;
    }
    if (phase == Qt::ScrollEnd || phase == Qt::NoScrollPhase)
        navigating = false;
    e->accept();
}
void Canvas::fit(bool onlySelected) {
    remember();
    auto &items = service.model().entities();
    std::optional<Box> extents;
    for (auto &e : items) {
        if (onlySelected && !selection.contains(identifier(e.id)))
            continue;
        if (!shown(e) || std::holds_alternative<Construction>(e.shape))
            continue;
        auto box = bounds(e.shape);
        if (!extents)
            extents = box;
        extents->include(box.low);
        extents->include(box.high);
    }
    if (!extents) {
        center = {40, 30};
        scale = 4;
    } else {
        auto b = *extents;
        center = (b.low + b.high) * 0.5;
        auto size = b.high - b.low;
        scale = std::clamp(
            .85 * std::min(width() / std::max(1e-8, size.x), height() / std::max(1e-8, size.y)),
            1e-7, 1e7);
    }
    notifyPointer();
    update();
}
} // namespace cad
