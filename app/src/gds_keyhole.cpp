// Keyhole conversion for GDSII.
// Adapted from "CPP_Keyholing_App_ver4.zip" published by Angus Johnson in
// https://github.com/AngusJohnson/Clipper2/discussions/820
// Clipper2 and this helper are distributed under the Boost Software License 1.0.

#include "gds_keyhole.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>

namespace gds {
namespace {

using namespace Clipper2Lib;

size_t lowestPointIndex(const Path64& path) {
    size_t result = 0;
    Point64 resPt = path[0];
    for (size_t i = 1; i < path.size(); ++i) {
        if (path[i].y < resPt.y) continue;
        if (path[i].y > resPt.y || path[i].x < resPt.x) {
            result = i;
            resPt = path[i];
        }
    }
    return result;
}

Point64 closestPointOnSegment(const Point64& seg1, const Point64& seg2, const Point64& pt) {
    const double dx = static_cast<double>(seg2.x - seg1.x);
    const double dy = static_cast<double>(seg2.y - seg1.y);
    if (dx == 0.0 && dy == 0.0) return seg1;
    double q = (dx * (pt.x - seg1.x) + dy * (pt.y - seg1.y)) / (dx * dx + dy * dy);
    q = std::clamp(q, 0.0, 1.0);
    return Point64(static_cast<int64_t>(std::llround((1.0 - q) * seg1.x + q * seg2.x)),
                   static_cast<int64_t>(std::llround((1.0 - q) * seg1.y + q * seg2.y)));
}

Point64 yIntersection(const Point64& a, const Point64& b, int64_t y) {
    const double dx = static_cast<double>(b.x - a.x);
    if (dx == 0.0) return Point64(a.x, y);
    const double dy = static_cast<double>(b.y - a.y);
    const double slope = dy / dx;
    const double intercept = static_cast<double>(a.y) - slope * static_cast<double>(a.x);
    if (dy == 0.0) return Point64(a.x, y);
    return Point64(static_cast<int64_t>(std::llround((static_cast<double>(y) - intercept) / slope)), y);
}

void joinAtClosestPointBelowHole(Path64& outer, Path64 hole) {
    // hole[0] must be the hole's lowest point in image coordinates (y down).
    // The connection is restricted to an owner segment below that point, so
    // the zero-width cut cannot pass through holes which are not merged yet.
    size_t highI = outer.size() - 1;
    const Point64 holePt = hole[0];
    Point64 cpOuter;
    int cpOuterIdx = -1;
    double bestDistance = std::numeric_limits<double>::max();
    for (size_t i = 0; i < highI; ++i) {
        const Point64& a = outer[i];
        const Point64& nextPt = outer[(i + 1) % outer.size()];
        if (a.y <= holePt.y && nextPt.y <= holePt.y) continue;
        if (CrossProduct(holePt, a, nextPt) < 0) continue;

        Point64 cp;
        if (a.y <= holePt.y) {
            const Point64 pt = yIntersection(a, nextPt, holePt.y + 1);
            cp = closestPointOnSegment(pt, nextPt, holePt);
        } else if (nextPt.y <= holePt.y) {
            const Point64 pt = yIntersection(a, nextPt, holePt.y + 1);
            cp = closestPointOnSegment(a, pt, holePt);
        } else {
            cp = closestPointOnSegment(a, nextPt, holePt);
        }
        const double ds = DistanceSqr(cp, holePt);
        if (cpOuterIdx >= 0 && ds >= bestDistance) continue;
        cpOuter = cp;
        bestDistance = ds;
        cpOuterIdx = static_cast<int>(i);
        if (cp == nextPt) ++cpOuterIdx;
        if (ds == 0.0) break;
    }
    if (cpOuterIdx < 0) return;

    if (cpOuter != outer[cpOuterIdx]) {
        ++cpOuterIdx;
        if ((size_t)cpOuterIdx > highI) cpOuterIdx = 0;
        outer.insert(outer.begin() + cpOuterIdx, cpOuter);
    }
    outer.insert(outer.begin() + cpOuterIdx, cpOuter);
    ++cpOuterIdx;
    if ((size_t)cpOuterIdx >= outer.size()) cpOuterIdx = 0;

    hole.insert(hole.begin(), holePt);
    outer.insert(outer.begin() + cpOuterIdx, hole.begin(), hole.end());
}

bool keyholeOuter(const std::unique_ptr<PolyPath64>& outer, Paths64& paths) {
    if (!outer->Count()) {
        paths.push_back(outer->Polygon());
        return true;
    }

    Paths64 holes;
    holes.reserve(outer->Count());
    for (const auto& hole : *outer) {
        Path64 p = hole->Polygon();
        const size_t index = lowestPointIndex(p);
        if (index > 0) std::rotate(p.begin(), p.begin() + (ptrdiff_t)index, p.end());
        holes.push_back(std::move(p));
    }
    std::sort(holes.begin(), holes.end(), [](const Path64& a, const Path64& b) {
        return a[0].y > b[0].y;
    });

    Path64 merged = outer->Polygon();
    for (Path64& hole : holes) joinAtClosestPointBelowHole(merged, hole);
    paths.push_back(std::move(merged));

    // Nested islands inside holes become standalone polygons.
    for (const auto& hole : *outer) {
        for (const auto& nestedOuter : *hole) {
            if (!keyholeOuter(nestedOuter, paths)) return false;
        }
    }
    return true;
}

} // namespace

bool keyholePolyTree(const PolyTree64& tree, Paths64& solution) {
    for (const auto& outer : tree) {
        if (!keyholeOuter(outer, solution)) return false;
    }
    return true;
}

} // namespace gds
