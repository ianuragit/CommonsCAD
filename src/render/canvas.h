#pragma once
#include "automation/service.h"
#include <QWidget>
#include <functional>
namespace cad {
class Canvas : public QWidget {
    const DocumentService &service;
    double scale = 4;
    Point center{40, 30}, cursor;
    QPointF drag;
    bool selecting = false, zooming = false;
    struct Camera {
        Point center;
        double scale;
    };
    std::deque<Camera> cameras;
    void remember();
    void notifyPointer();
    bool shown(const Entity &item) const {
        return service.model().visible(item) &&
               (construction || !std::holds_alternative<Construction>(item.shape));
    }
    std::optional<Entity> grip;
    int gripIndex = 0;
    QString hover;
    QStringList overlap;
    int overlapIndex = 0;
    QStringList picks(Point) const;
    void mouseReleaseEvent(QMouseEvent *) override;
    std::optional<Point> first, arcStart;
    int revision = 0;
    QString tool;
    std::vector<Point> chain;
    struct Snap {
        QString name;
        Point point;
        double score;
    };
    std::vector<Snap> candidates;
    std::optional<Snap> marker;
    std::optional<Line> tracking;
    int trackRevision = -1;
    Point raw, cycleStart;
    std::optional<Point> cycled;
    Point constrained(Point p);
    void resetSnaps() {
        candidates.clear();
        marker.reset();
        cycled.reset();
        overrideMode.clear();
    }
    bool navigating = false;
    void navigate(QPointF at, QPointF delta, double factor, bool start);
    bool event(QEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    QPointF screen(Point p) const;
    Point world(QPointF p) const;
    // Model-space data only. Raster coordinates and overlay decisions are per frame.
    struct DisplayItem {
        size_t offset;
        int lineLayer;
        Line segment;
    };
    struct DisplayList {
        QString doc;
        int revision = -1;
        Box region;
        std::vector<DisplayItem> items;
        std::vector<Layer> layers;
        std::vector<QLineF> batch;
    } display;
    void prepareDisplay(Box view);
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;

    void pick(Point p, std::optional<double> radius = {});

  public:
    explicit Canvas(const DocumentService &);
    bool snap = true, gridSnap = false, ortho = false, polarTrack = false;
    QString overrideMode;
    QMap<QString, bool> modes{{"Endpoint", true},         {"Midpoint", true},
                              {"Center", true},           {"Quadrant", true},
                              {"Geometric center", true}, {"Tangent", true},
                              {"Insertion", true},        {"Node", true},
                              {"Intersection", true},     {"Nearest", false},
                              {"Perpendicular", false},   {"Parallel", false},
                              {"Extension", false}};
    QColor background{"#14202c"};
    bool trueWeights = false;
    bool construction = true, showConstraints = false;
    void nextSnap();
    void zoomWindow();
    void previousView();
    void recall(const std::array<double, 3> &view) {
        remember();
        center = {view[0], view[1]};
        scale = view[2];
        resetSnaps();
        changed();
        update();
    }
    void clearViewHistory() { cameras.clear(); }
    std::function<void(Obj)> pointer;
    QSet<QString> selection;
    QString selected() const { return selection.size() == 1 ? *selection.begin() : QString{}; }
    bool additive = false;
    std::function<void()> changed;
    std::function<bool(Obj)> submit;
    void begin(QString name = {});
    void enter(QString text);
    Obj state() const;
    int aperture = 8;
    void cycle();
    void fit(bool onlySelected = false);
};
} // namespace cad
