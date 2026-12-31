#include "paint.h"
#include "commands/registry.h"
#include "document/association.h"
#include "geometry/section.h"
#include <QLocale>
#include <QPaintEngine>
#include <QPainterPath>
namespace cad {
QString dimensionText(const Annotation &annotation) {
    auto mark = &annotation;
    QString text;
    bool angle = mark->angular();
    auto fmt = [&](double value) { return QString::number(value, 'f', mark->precision); };
    auto deviation = [&](double v) {
        auto rounded = fmt(v);
        // A drafting precision of one decimal place must never widen a tolerance.
        return rounded.toDouble() == v ? rounded
                                       : QString::number(v, 'g', QLocale::FloatingPointShortest);
    };
    double value = mark->value * (angle ? 360 / fullTurn : 1);
    QString units = angle ? QStringLiteral("°") : QString();
    if (mark->limits && (mark->plus || mark->minus))
        text =
            deviation(value + mark->plus) + units + " / " + deviation(value - mark->minus) + units;
    else {
        text = fmt(value) + units;
        if (mark->plus || mark->minus)
            text += mark->plus == mark->minus
                        ? QStringLiteral(" ±") + deviation(mark->plus)
                        : " +" + deviation(mark->plus) + "/-" + deviation(mark->minus);
    }
    if (mark->type == "radius")
        text.prepend("R");
    if (mark->type == "diameter" || mark->type == "holeCallout")
        text.prepend(QStringLiteral("Ø"));
    if (mark->alternate)
        text += " [" + fmt(mark->value / 25.4) + " in]";
    if (mark->comma)
        text.replace('.', ',');
    text = QString::fromStdString(mark->prefix) + text + QString::fromStdString(mark->suffix);
    if (!mark->overrideText.empty())
        text = QString::fromStdString(mark->overrideText) + " [OVR]";
    return text;
}
QPen layerPen(const Layer &layer, double paperScale, bool mono, const ScreenStyle &style) {
    QColor ink(QString::fromStdString(layer.color));
    if (mono || (paperScale && layer.color == "#e6f3ff"))
        ink = Qt::black;
    if (!paperScale && std::abs(ink.lightness() - style.background.lightness()) < 45)
        ink = style.background.lightness() >= 145 ? Qt::black : Qt::white;
    ink.setAlphaF(float(layer.opacity));
    QPen pen(ink, paperScale ? layer.lineweight * paperScale : std::max(1., layer.lineweight * 4));
    if (!paperScale && style.pixelsPerMm)
        pen.setWidthF(std::clamp(layer.lineweight * style.pixelsPerMm, 1., 4096.));
    if (layer.pattern == "dashed" || layer.pattern == "hidden")
        pen.setStyle(Qt::DashLine);
    if (layer.pattern == "center")
        pen.setStyle(Qt::DashDotLine);
    if (layer.pattern == "phantom")
        pen.setStyle(Qt::DashDotDotLine);
    if (layer.pattern == "dotted")
        pen.setStyle(Qt::DotLine);
    return pen;
}
void paintEntity(QPainter &p, const Document &model, const Entity &e, double scale, QPointF origin,
                 bool active, double paperScale, bool mono, const ScreenStyle &style) {
    auto screen = [&](Point v) { return origin + QPointF(scale * v.x, -scale * v.y); };
    auto drawArc = [&](const Arc &arc) {
        auto r = scale * arc.radius;
        auto c = screen(arc.center);
        p.drawArc(QRectF(c.x() - r, c.y() - r, 2 * r, 2 * r),
                  qRound(arc.startAngle * 5760 / fullTurn), qRound(arc.sweep * 5760 / fullTurn));
    };
    if (auto b = std::get_if<Block>(&e.shape)) {
        if (b->resolved)
            for (auto &shape : b->resolved->parts) {
                p.save();
                paintEntity(p, model, Entity{e.id, shape, e.layer}, scale, origin, active,
                            paperScale, mono, style);
                p.restore();
            }
        return;
    }
    auto pen = layerPen(model.layers().at(e.layer), paperScale, mono, style);
    p.setPen(active
                 ? QPen(style.background.lightness() >= 145 ? QColor("#984900") : QColor("#ffbf57"),
                        2, Qt::DashLine)
                 : pen);
    if (auto mark = std::get_if<Annotation>(&e.shape)) {
        auto text = QString::fromStdString(mark->text);
        QPointF position = screen(mark->position);
        auto arrow = [&](QPointF from, QPointF to) {
            auto v = to - from;
            auto len = std::hypot(v.x(), v.y());
            if (len < 1e-8)
                return;
            v *= std::min(len * .3, mark->arrow * scale) / len;
            QPointF n(-v.y() * .25, v.x() * .25);
            if (mark->arrowType == "filled") {
                p.save();
                p.setBrush(p.pen().color());
                p.drawPolygon(QPolygonF{from, from + v + n, from + v - n});
                p.restore();
            } else if (mark->arrowType == "tick") {
                auto diagonal = v * .35 + n * 1.4;
                p.drawLine(from - diagonal, from + diagonal);
            } else {
                p.drawLine(from, from + v + n);
                p.drawLine(from, from + v - n);
            }
        };
        if (mark->orphan) {
            p.setPen(Qt::red);
            text = QStringLiteral("⚠ ") + QString::number(mark->source);
        } else if (mark->type == "hatch") {
            QPainterPath path;
            auto addLoop = [&](int id) {
                auto ref = byId(model.entities(), id);
                if (!ref)
                    return;
                if (auto c = std::get_if<Circle>(&ref->shape))
                    path.addEllipse(screen(c->center), scale * c->radius, scale * c->radius);
                if (auto poly = id == mark->source && mark->outline
                                    ? mark->outline.get()
                                    : std::get_if<Polyline>(&ref->shape)) {
                    path.moveTo(screen(poly->vertices.front()));
                    for (size_t i = 0; i < poly->count(); ++i) {
                        if (!poly->bulge(i)) {
                            path.lineTo(screen(poly->chord(i).end));
                            continue;
                        }
                        auto a = poly->curve(i);
                        auto r = a.radius * scale;
                        auto c = screen(a.center);
                        bool reverse = poly->bulge(i) < 0;
                        path.arcTo(QRectF(c.x() - r, c.y() - r, 2 * r, 2 * r),
                                   (a.startAngle + (reverse ? a.sweep : 0)) * 360 / fullTurn,
                                   (reverse ? -1 : 1) * a.sweep * 360 / fullTurn);
                    }
                    path.closeSubpath();
                }
                if (auto r = std::get_if<Rectangle>(&ref->shape))
                    path.addRect(QRectF(screen(r->low), screen(r->high)).normalized());
            };
            addLoop(mark->source);
            for (auto id : mark->holes)
                addLoop(id);
            path.setFillRule(Qt::OddEvenFill);
            if (mark->text == "solid")
                p.fillPath(path, p.pen().color());
            else {
                auto families = mark->families;
                if (families.empty())
                    families.push_back({mark->angle, {}, mark->spacing});
                if (mark->text == "cross")
                    families.push_back({mark->angle + fullTurn / 4, {}, mark->spacing});
                auto limit = 4096 / families.size();
                for (auto &f : families) {
                    auto anchor = mark->origin + f.origin;
                    // Qt's SVG generator drops painter clip paths. Emit only
                    // the material spans, with exact line and circular cuts.
                    if (p.paintEngine()->type() == QPaintEngine::SVG) {
                        auto stroke = p.pen();
                        stroke.setCapStyle(Qt::FlatCap);
                        p.setPen(stroke);
                        SectionRows rows(mark->a, mark->b, anchor, f.angle, f.spacing, limit);
                        auto add = [&](int id) {
                            auto entity = byId(model.entities(), id);
                            require(entity, "hatch", "INVALID_REGION");
                            if (auto r = std::get_if<Rectangle>(&entity->shape))
                                rows.add(*r);
                            else if (auto c = std::get_if<Circle>(&entity->shape))
                                rows.add(*c);
                            else if (auto poly = std::get_if<Polyline>(&entity->shape))
                                rows.add(*poly);
                            else
                                throw Failure{"INVALID_REGION", "hatch"};
                        };
                        if (mark->outline)
                            rows.add(*mark->outline);
                        else
                            add(mark->source);
                        for (auto hole : mark->holes)
                            add(hole);
                        require(
                            rows.draw([&](Point a, Point b) { p.drawLine(screen(a), screen(b)); }),
                            "spacing", "RESOURCE_LIMIT");
                        continue;
                    }
                    p.save();
                    p.setClipPath(path, Qt::IntersectClip);
                    auto bounds = path.boundingRect();
                    auto center = bounds.center();
                    auto radius = std::hypot(bounds.width(), bounds.height()) * .5;
                    p.translate(center);
                    p.rotate(-f.angle * 360 / fullTurn);
                    auto offset = screen(anchor) - center;
                    auto phase = offset.x() * std::sin(f.angle) + offset.y() * std::cos(f.angle);
                    auto step = std::max(scale * f.spacing, 2 * radius / (limit - 1));
                    auto first = std::remainder(phase + radius, step) - radius;
                    for (size_t i = 0; i <= limit && first + i * step <= radius; ++i) {
                        auto y = first + i * step;
                        p.drawLine(QPointF(-radius, y), QPointF(radius, y));
                    }
                    p.restore();
                }
            }
            return;
        } else if (mark->type == "centerMark") {
            auto span = std::abs(screen(mark->b).x() - position.x()) + scale;
            for (auto delta : {QPointF(span, 0), QPointF(0, span)})
                p.drawLine(position - delta, position + delta);
            return;
        } else if (mark->type == "leader") {
            for (auto tip : mark->tips) {
                auto from = screen(tip);
                p.drawLine(from, position);
                arrow(from, position);
            }
            auto h = mark->height * scale;
            if (mark->symbol == "finish" || mark->symbol == "filletWeld") {
                auto a = position + QPointF(0, h), b = position + QPointF(h, 0);
                p.drawLine(a, b);
                if (mark->symbol == "finish")
                    p.drawLine(position - QPointF(h, h), a);
                else {
                    p.drawLine(position, a);
                    p.drawLine(position, b);
                }
                position += QPointF(h * 1.2, 0);
            }
        } else if (!mark->literal()) {
            text = dimensionText(*mark);
            const bool angle = mark->angular();
            auto a = screen(mark->a), b = screen(mark->b);
            if (mark->type == "radius" || mark->type == "diameter") {
                p.drawLine(b, position);
                p.drawLine(a, b);
                arrow(b, a);
                if (mark->type == "diameter")
                    arrow(a, b);
            } else if (mark->type == "holeCallout" || angle || mark->type == "arcLength" ||
                       mark->type.starts_with("ordinate")) {
                if (angle || mark->type == "arcLength") {
                    auto e2 = byId(model.entities(), mark->source);
                    if (e2)
                        if (auto arc = std::get_if<Arc>(&e2->shape))
                            b = screen(arc->at(arc->startAngle + arc->sweep * .5));
                }
                p.drawLine(b, position);
                arrow(b, position);
            } else {
                auto axis = mark->type == "vertical"     ? QPointF(0, -1)
                            : mark->type == "horizontal" ? QPointF(1, 0)
                            : mark->type == "aligned"
                                ? b - a
                                : QPointF(std::cos(mark->axis), -std::sin(mark->axis));
                axis /= std::hypot(axis.x(), axis.y());
                auto start = position + axis * QPointF::dotProduct(a - position, axis);
                auto end = position + axis * QPointF::dotProduct(b - position, axis);
                p.drawLine(a, start);
                p.drawLine(b, end);
                p.drawLine(start, end);
                arrow(start, end);
                arrow(end, start);
                position = (start + end) * .5;
                p.translate(position);
                p.rotate(std::remainder(std::atan2(axis.y(), axis.x()) * 360 / fullTurn, 180.));
                position = {};
            }
            position += QPointF(0, -scale);
        }
        auto font = p.font();
        font.setPixelSize(int(std::clamp(scale * mark->height, paperScale ? 1. : 10., 4096.)));
        if (!mark->family.empty())
            font.setFamily(QString::fromStdString(mark->family));
        p.setFont(font);
        p.translate(position);
        p.rotate(-mark->rotation * 360 / fullTurn);
        bool linear = mark->type == "vertical" || mark->type == "horizontal" ||
                      mark->type == "aligned" || mark->type == "rotated" || mark->chain();
        QFontMetricsF metrics(font, p.device());
        double y = 0;
        for (auto line : text.split('\n')) {
            auto width = metrics.horizontalAdvance(line);
            QPointF at(mark->align == "right"              ? -width
                       : linear || mark->align == "center" ? -width * .5
                                                           : 0.,
                       y);
            auto box =
                metrics.boundingRect(line).translated(at).adjusted(-scale, -scale, scale, scale);
            if (mark->mask)
                p.fillRect(box, paperScale ? Qt::white : style.background);
            if (mark->symbol == "datum" || mark->symbol == "frame")
                p.drawRect(box);
            p.drawText(at, line);
            y += metrics.lineSpacing();
        }
        return;
    }
    if (auto s = std::get_if<Spline>(&e.shape)) {
        QPolygonF polygon;
        auto box = s->bounds();
        int steps = int(std::clamp(std::sqrt(scale * (box.high - box.low).norm()), 12., 128.));
        for (auto v : s->sampled(steps))
            polygon << screen(v);
        p.drawPolyline(polygon);
    } else if (auto poly = std::get_if<Polyline>(&e.shape)) {
        for (size_t i = 0; i < poly->count(); ++i)
            if (poly->bulge(i))
                drawArc(poly->curve(i));
            else
                p.drawLine(screen(poly->chord(i).start), screen(poly->chord(i).end));
    } else if (auto ellipse = std::get_if<Ellipse>(&e.shape)) {
        p.save();
        p.translate(screen(ellipse->center));
        p.rotate(-ellipse->angle * 360 / fullTurn);
        double rx = ellipse->rx * scale, ry = ellipse->ry * scale;
        p.drawArc(QRectF(-rx, -ry, 2 * rx, 2 * ry), qRound(ellipse->startAngle * 5760 / fullTurn),
                  qRound(ellipse->sweep * 5760 / fullTurn));
        p.restore();
    } else if (auto l = std::get_if<Line>(&e.shape))
        p.drawLine(screen(l->start), screen(l->end));
    else if (auto n = std::get_if<Node>(&e.shape)) {
        auto pos = screen(n->position);
        p.drawLine(pos - QPointF(4, 0), pos + QPointF(4, 0));
        p.drawLine(pos - QPointF(0, 4), pos + QPointF(0, 4));
    } else if (auto a = std::get_if<Arc>(&e.shape))
        drawArc(*a);
    else if (auto r = std::get_if<Rectangle>(&e.shape))
        p.drawRect(QRectF(screen(r->low), screen(r->high)).normalized());
    else {
        auto c = std::get<Circle>(e.shape);
        p.drawEllipse(screen(c.center), scale * c.radius, scale * c.radius);
    }
}
} // namespace cad
