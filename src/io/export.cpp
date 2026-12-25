#include "export.h"
#include "dxf.h"
#include "grant.h"
#include "render/paint.h"
#include <QBuffer>
#include <QFileInfo>
#include <QPdfWriter>
#include <QSaveFile>
#include <QSvgGenerator>
#include <QTemporaryFile>
namespace cad {
static void render(QPaintDevice &device, const Document &model, Box box, double scale,
                   double units) {
    QPainter painter;
    require(painter.begin(&device), "device", "FILE_ERROR");
    painter.setRenderHint(QPainter::Antialiasing);
    auto mid = (box.high + box.low) * .5;
    auto origin = QPointF(device.width() / 2. - mid.x * scale * units,
                          device.height() / 2. + mid.y * scale * units);
    for (auto &e : model.entities())
        if (!std::holds_alternative<Construction>(e.shape) && model.visible(e) &&
            model.layers().at(e.layer).printable) {
            painter.save();
            paintEntity(painter, model, e, scale * units, origin, false, units);
            painter.restore();
        }
    require(painter.end(), "device", "FILE_ERROR");
}
void paintSheet(QPainter &p, const Document &model, const Sheet &sheet, double units) {
    auto pt = [&](Point v) { return QPointF(v.x * units, v.y * units); };
    for (auto &v : sheet.views) {
        QRectF area(pt(v.corner), pt(v.corner + v.size));
        auto origin = area.center() - pt({v.center.x * v.scale, -v.center.y * v.scale});
        p.save();
        p.setClipRect(area, Qt::IntersectClip);
        for (auto &e : model.entities()) {
            if (!model.visible(e) || !model.layers().at(e.layer).printable ||
                std::holds_alternative<Construction>(e.shape) ||
                std::find(v.hidden.begin(), v.hidden.end(), e.layer) != v.hidden.end())
                continue;
            p.save();
            paintEntity(p, model, e, v.scale * units, origin, false, units, sheet.mono);
            p.restore();
        }
        p.restore();
    }
    p.save();
    p.setPen(QPen(Qt::black, .25 * units));
    auto m = sheet.margin;
    QRectF frame(pt({m, m}), pt(sheet.paper - Point{m, m}));
    if (sheet.border)
        p.drawRect(frame);
    if (!sheet.title.empty()) {
        auto font = p.font();
        font.setPixelSize(qRound(4 * units));
        p.setFont(font);
        auto title = frame;
        title.setTop(frame.bottom() - 10 * units);
        if (sheet.border)
            p.drawLine(title.topLeft(), title.topRight());
        p.drawText(title.adjusted(units, 0, -units, 0), Qt::AlignVCenter | Qt::AlignRight,
                   QString::fromStdString(sheet.title));
    }
    p.restore();
}
static void renderLayouts(QPdfWriter &pdf, const Document &model, const Arr &layouts,
                          double units) {
    QPainter painter;
    for (auto name : layouts) {
        auto &sheet = *model.drafting().sheets.at(name.toString().toStdString());
        require(pdf.setPageSize(QPageSize(QSizeF(sheet.paper.x, sheet.paper.y),
                                          QPageSize::Millimeter, "Sheet", QPageSize::ExactMatch)) &&
                    pdf.setPageMargins(QMarginsF{}),
                "paper", "FILE_ERROR");
        require(painter.isActive() ? pdf.newPage() : painter.begin(&pdf), "page", "FILE_ERROR");
        painter.setRenderHint(QPainter::Antialiasing);
        paintSheet(painter, model, sheet, units);
    }
    require(painter.end(), "pdf", "FILE_ERROR");
}
Obj plot(const Document &model, const QString &destination, double scale, int dpi, bool replace,
         bool preview, int version, Arr layouts) {
    if (!replace && !preview)
        require(validGrant(destination), "destination", "PATH_NOT_GRANTED");
    auto format = QFileInfo(destination).suffix().toLower();
    Arr pages;
    for (auto name : layouts) {
        auto key = name.toString().toStdString();
        require(format == "pdf" && model.drafting().sheets.contains(key), "layouts");
        pages.append(xy(model.drafting().sheets.at(key)->paper));
    }
    if (format == "dxf") {
        require(scale == 1, "scale");
        auto bytes = writeDxf(model, version);
        if (!preview) {
            QSaveFile overwrite(destination);
            QTemporaryFile fresh(QFileInfo(destination).absolutePath() + "/.export-XXXXXX");
            if (replace) {
                require(overwrite.open(QIODevice::WriteOnly) &&
                            overwrite.write(bytes) == bytes.size() && overwrite.commit(),
                        "destination", "FILE_ERROR");
            } else {
                require(fresh.open() && fresh.write(bytes) == bytes.size() && fresh.flush(),
                        "destination", "FILE_ERROR");
                fresh.close();
                require(validGrant(destination) && fresh.rename(destination), "destination",
                        "FILE_ERROR");
                fresh.setAutoRemove(false);
            }
        }
        return {{"format", "dxf"},
                {"version", version},
                {"units", "mm"},
                {"representation",
                 "Model geometry. Rectangles become closed polylines. Layer names only."}};
    }
    require(format == "pdf" || format == "svg" || format == "png", "format");
    require(scale >= .001 && scale <= 100 && dpi >= 36 && dpi <= 1200, "scale or dpi");
    std::optional<Box> box;
    for (auto &e : model.entities())
        if (!std::holds_alternative<Construction>(e.shape) && model.visible(e) &&
            model.layers().at(e.layer).printable) {
            if (auto mark = std::get_if<Annotation>(&e.shape))
                require(!mark->orphan, identifier(e.id), "LOSSY_EXPORT");
            auto b = bounds(e.shape);
            if (!box)
                box = b;
            box->include(b.low);
            box->include(b.high);
        }
    require(bool(box), "printable geometry");
    auto size = (box->high - box->low) * scale + Point{20, 20};
    if (!pages.empty())
        size = point(pages[0]);
    require(size.x <= 5000 && size.y <= 5000, "page", "RESOURCE_LIMIT");
    double units = (format == "png" ? dpi : 720) / 25.4;
    QSize pixels(qCeil(size.x * units), qCeil(size.y * units));
    if (format == "png")
        require(qint64(pixels.width()) * pixels.height() <= 32000000, "pixels", "RESOURCE_LIMIT");
    Obj report{{"format", format}, {"scale", scale}, {"pageMm", xy(size)}};
    if (!pages.empty())
        report = {{"format", "pdf"},
                  {"layouts", layouts},
                  {"pagesMm", pages},
                  {"clip", "viewport boundaries"}};
    if (preview)
        return report;
    QSaveFile overwrite(destination);
    QTemporaryFile fresh(QFileInfo(destination).absolutePath() + "/.export-XXXXXX");
    QFileDevice *out =
        replace ? static_cast<QFileDevice *>(&overwrite) : static_cast<QFileDevice *>(&fresh);
    require(replace ? overwrite.open(QIODevice::WriteOnly) : fresh.open(), "destination",
            "FILE_ERROR");
    if (format == "pdf") {
        QPdfWriter pdf(out);
        pdf.setResolution(720);
        pdf.setCreator("CommonsCAD");
        if (!layouts.empty())
            renderLayouts(pdf, model, layouts, units);
        else {
            require(pdf.setPageSize(QPageSize(QSizeF(size.x, size.y), QPageSize::Millimeter,
                                              "Drawing", QPageSize::ExactMatch)) &&
                        pdf.setPageMargins(QMarginsF(0, 0, 0, 0)),
                    "page", "FILE_ERROR");
            render(pdf, model, *box, scale, units);
        }
    } else if (format == "svg") {
        QSvgGenerator svg;
        svg.setOutputDevice(out);
        svg.setResolution(720);
        svg.setSize(pixels);
        svg.setViewBox(QRect(QPoint{}, pixels));
        svg.setTitle("CommonsCAD");
        render(svg, model, *box, scale, units);
    } else {
        QImage image(pixels, QImage::Format_RGB32);
        require(!image.isNull(), "image", "RESOURCE_LIMIT");
        image.fill(Qt::white);
        image.setDotsPerMeterX(qRound(dpi / .0254));
        image.setDotsPerMeterY(qRound(dpi / .0254));
        render(image, model, *box, scale, units);
        require(image.save(out, "PNG"), "image", "FILE_ERROR");
    }
    require(out->error() == QFileDevice::NoError && out->size() > 0, "write", "FILE_ERROR");
    if (replace)
        require(overwrite.commit(), "destination", "FILE_ERROR");
    else {
        require(fresh.flush(), "destination", "FILE_ERROR");
        fresh.close();
        require(validGrant(destination) && fresh.rename(destination), "destination", "FILE_ERROR");
        fresh.setAutoRemove(false);
    }
    return report;
}
} // namespace cad
