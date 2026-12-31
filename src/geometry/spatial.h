#pragma once
#include "geometry.h"
#include <vector>
namespace cad {
// Median-split bounding volume hierarchy. Leaves keep document offsets, never pointers.
class SpatialIndex {
    struct Item {
        Box box;
        size_t offset;
    };
    struct Node {
        Box box;
        size_t begin, end, left = 0, right = 0;
    };
    std::vector<Item> items;
    std::vector<Node> nodes;
    size_t build(size_t begin, size_t end) {
        Box box = items[begin].box;
        for (size_t i = begin + 1; i < end; i++) {
            box.include(items[i].box.low);
            box.include(items[i].box.high);
        }
        auto index = nodes.size();
        nodes.push_back({box, begin, end});
        if (end - begin > 16) {
            auto extent = box.high - box.low;
            auto center = [&](const Item &item) {
                Point p = item.box.low + item.box.high;
                return extent.x >= extent.y ? p.x : p.y;
            };
            auto mid = begin + (end - begin) / 2;
            std::nth_element(items.begin() + begin, items.begin() + mid, items.begin() + end,
                             [&](const Item &a, const Item &b) { return center(a) < center(b); });
            auto left = build(begin, mid);
            auto right = build(mid, end);
            nodes[index].left = left;
            nodes[index].right = right;
        }
        return index;
    }
    void collect(size_t index, Box box, std::vector<size_t> &result) const {
        const auto &node = nodes[index];
        if (!node.box.overlaps(box))
            return;
        if (node.left) {
            collect(node.left, box, result);
            collect(node.right, box, result);
            return;
        }
        for (auto i = node.begin; i < node.end; ++i)
            if (items[i].box.overlaps(box))
                result.push_back(items[i].offset);
    }

  public:
    explicit SpatialIndex(const std::vector<Box> &boxes) {
        items.reserve(boxes.size());
        for (auto box : boxes)
            items.push_back({box, items.size()});
        if (!items.empty())
            build(0, items.size());
    }
    std::vector<size_t> query(Box box) const {
        std::vector<size_t> result;
        if (!nodes.empty())
            collect(0, box, result);
        std::sort(result.begin(), result.end());
        return result;
    }
};
} // namespace cad
