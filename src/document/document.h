#pragma once
#include "constraints/solver.h"
#include "drafting.h"
#include "geometry/spatial.h"
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <vector>
namespace cad {
struct Entity {
    int id;
    Shape shape;
    std::string layer = "0";
    Drivers drivers{};
};
struct Layer {
    bool visible = true, locked = false;
    bool frozen = false, printable = true;
    std::string color = "#e6f3ff", pattern = "continuous";
    double lineweight = .25, opacity = 1;
    bool operator==(const Layer &) const = default;
};
using Layers = std::map<std::string, Layer>;
struct Patch {
    std::vector<Entity> added;
    std::map<size_t, std::pair<Entity, Entity>> changed;
    std::map<size_t, Entity> erased;
    Layers before, after;
    Drafting oldSettings, newSettings;
};
struct Edit : Patch {
    int id;
    std::string origin;
};
struct Change {
    int revision;
    bool removed;
    std::vector<int> ids, modified;
    bool layers = false, drafting = false;
    std::vector<int> erased;
};
class Document {
    std::vector<Entity> entities_;
    Layers layers_;
    Drafting drafting_;
    mutable std::optional<SpatialIndex> index_, snapIndex_;
    void apply(const Patch &patch, bool forward) {
        index_.reset();
        snapIndex_.reset();
        if (!forward)
            for (const auto &[index, entity] : patch.erased)
                entities_.insert(entities_.begin() + index, entity);
        if (forward)
            entities_.insert(entities_.end(), patch.added.begin(), patch.added.end());
        else
            entities_.resize(entities_.size() - patch.added.size());
        for (const auto &[index, pair] : patch.changed)
            entities_[index] = forward ? pair.second : pair.first;
        if (forward)
            for (auto it = patch.erased.rbegin(); it != patch.erased.rend(); ++it)
                entities_.erase(entities_.begin() + it->first);
        drafting_ = forward ? patch.newSettings : patch.oldSettings;
        layers_ = forward ? patch.after : patch.before;
    }

    int revision_ = 0, next_ = 1, saved_ = 0, base_ = 0;
    std::deque<Edit> past_, future_;
    std::deque<Change> journal_;
    void record(const Edit &e, bool removed) {
        Change delta{++revision_, removed, {}};
        for (auto &entity : e.added)
            delta.ids.push_back(entity.id);
        for (const auto &[index, pair] : e.changed)
            delta.modified.push_back(pair.second.id);
        for (auto &[_, entity] : e.erased)
            delta.erased.push_back(entity.id);
        delta.drafting = e.oldSettings != e.newSettings;
        delta.layers = e.before != e.after || e.oldSettings.order != e.newSettings.order ||
                       e.oldSettings.isolate != e.newSettings.isolate;
        journal_.push_back(std::move(delta));
        if (journal_.size() > 256)
            journal_.pop_front();
    }

  public:
    explicit Document(std::vector<Entity> initial = {}, Layers layers = {{"0", {}}},
                      Drafting drafting = {})
        : entities_(std::move(initial)), layers_(std::move(layers)),
          drafting_(std::move(drafting)) {
        if (drafting_.order.size() != layers_.size()) {
            drafting_.order.clear();
            for (auto &[key, _] : layers_)
                drafting_.order.push_back(key);
        }
        for (auto &e : entities_) {
            next_ = std::max(next_, e.id + 1);
            // Deleted forward references must stay orphaned after reopening.
            if (auto a = std::get_if<Annotation>(&e.shape)) {
                next_ = std::max({next_, a->source + 1, a->reference + 1});
                for (int id : a->holes)
                    next_ = std::max(next_, id + 1);
                for (int id : a->boundary)
                    next_ = std::max(next_, id + 1);
            }
        }
    }
    std::vector<size_t> within(Box region) const {
        if (!index_) {
            std::vector<Box> boxes;
            boxes.reserve(entities_.size());
            for (auto &e : entities_)
                boxes.push_back(bounds(e.shape));
            index_.emplace(boxes);
        }
        return index_->query(region);
    }
    // Off-curve features must not enlarge ordinary selection or query bounds.
    std::vector<size_t> nearFeatures(Box region) const {
        if (!snapIndex_) {
            std::vector<Box> boxes;
            boxes.reserve(entities_.size());
            for (auto &e : entities_) {
                auto box = bounds(e.shape);
                if (auto a = std::get_if<Arc>(&e.shape))
                    box.include(a->center);
                if (auto a = std::get_if<Ellipse>(&e.shape))
                    box.include(a->center);
                if (auto p = std::get_if<Polyline>(&e.shape))
                    for (size_t i = 0; i < p->count(); ++i)
                        if (p->bulge(i))
                            box.include(p->curve(i).center);
                boxes.push_back(box);
            }
            snapIndex_.emplace(boxes);
        }
        return snapIndex_->query(region);
    }
    const Drafting &drafting() const { return drafting_; }
    const Layers &layers() const { return layers_; }
    bool visible(const Entity &e) const {
        const auto &l = layers_.at(e.layer);
        return l.visible && !l.frozen &&
               (drafting_.isolate.empty() || drafting_.isolate == e.layer);
    }
    int revision() const { return revision_; }
    int nextId() const { return next_; }
    const auto &entities() const { return entities_; }
    const auto &journal() const { return journal_; }
    const Edit *top(bool redo = false) const {
        const auto &entries = redo ? future_ : past_;
        return entries.empty() ? nullptr : &entries.back();
    }
    bool dirty() const { return saved_ != (top() ? top()->id : base_); }
    void markRecovered() { saved_ = -1; }
    void markSaved() { saved_ = top() ? top()->id : base_; }
    void commit(Patch patch, std::string owner) {
        Edit edit{std::move(patch), revision_ + 1, std::move(owner)};
        apply(edit, true);
        next_ += static_cast<int>(edit.added.size());
        record(edit, false);
        past_.push_back(std::move(edit));
        if (past_.size() > 128) {
            base_ = past_.front().id;
            past_.pop_front();
        }
        future_.clear();
    }
    void replay(bool redo) {
        auto &from = redo ? future_ : past_;
        auto &to = redo ? past_ : future_;
        const auto &e = from.back();
        apply(e, redo);
        record(e, !redo);
        to.push_back(std::move(from.back()));
        from.pop_back();
    }
};
} // namespace cad
