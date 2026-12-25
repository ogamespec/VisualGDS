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
    const double dy = static_cast<double>(b.y - a.y);
    if (dx == 0.0) return Point64(a.x, y);
    if (dy == 0.0) return Point64(a.x, y);
    const double slope = dy / dx;
    const double intercept = static_cast<double>(a.y) - slope * static_cast<double>(a.x);
    return Point64(static_cast<int64_t>(std::llround((static_cast<double>(y) - intercept) / slope)), y);
}

// Connects `hole` to `outer` with a zero-width cut. The detour is
// outer -> hole[0] -> the hole loop -> hole[0] -> outer again: the cut is
// traversed once in each direction, so the filled area is exactly
// outer minus hole. `step` is the layout grid (one mask pixel): the cut
// leaves the hole at its highest point (GDS y grows up) and attaches to the
// outer boundary at least one step higher, on a grid point.
bool joinHole(Path64& outer, const Path64& hole, int64_t step) {
    const size_t count = outer.size();
    const Point64 holePt = hole[0];
    Point64 best, bestStraight;
    size_t bestSegment = count, bestStraightSegment = count;
    double bestDistance = std::numeric_limits<double>::max();
    double bestStraightDistance = std::numeric_limits<double>::max();
    auto found = [&] { return bestSegment != count || bestStraightSegment != count; };
    // Pass 0 keeps the cut away from the hole itself; pass 1 takes the
    // closest point of any outer segment should pass 0 find nothing.
    for (int pass = 0; pass < 2 && !found(); ++pass) {
        for (size_t i = 0; i < count; ++i) {
            const Point64& a = outer[i];
            const Point64& nextPt = outer[(i + 1) % count];
            if (pass == 0) {
                if (a.y <= holePt.y && nextPt.y <= holePt.y) continue;
                if (CrossProduct(holePt, a, nextPt) < 0) continue;
            }
            Point64 cp;
            if (a.y <= holePt.y) {
                const Point64 pt = yIntersection(a, nextPt, holePt.y + step);
                cp = closestPointOnSegment(pt, nextPt, holePt);
            } else if (nextPt.y <= holePt.y) {
                const Point64 pt = yIntersection(a, nextPt, holePt.y + step);
                cp = closestPointOnSegment(a, pt, holePt);
            } else {
                cp = closestPointOnSegment(a, nextPt, holePt);
            }
            const double ds = DistanceSqr(cp, holePt);
            // A cut straight above the hole keeps the boundary Manhattan.
            if (cp.x == holePt.x) {
                if (ds < bestStraightDistance) {
                    bestStraightDistance = ds;
                    bestStraight = cp;
                    bestStraightSegment = i;
                }
            } else if (ds < bestDistance) {
                bestDistance = ds;
                best = cp;
                bestSegment = i;
            }
            if (ds == 0.0) break;
        }
    }
    if (bestStraightSegment != count) {
        best = bestStraight;
        bestSegment = bestStraightSegment;
    }
    if (bestSegment == count) return false;

    // The cut attaches to a vertex of the outer path; a closest point inside
    // an edge becomes a new vertex first.
    size_t at = bestSegment;
    if (best != outer[bestSegment]) {
        const size_t nextIndex = (bestSegment + 1) % count;
        if (best == outer[nextIndex]) {
            at = nextIndex;
        } else {
            outer.insert(outer.begin() + static_cast<ptrdiff_t>(bestSegment) + 1, best);
            at = bestSegment + 1;
        }
    }
    Path64 detour(hole);
    detour.push_back(holePt);
    detour.push_back(outer[at]);
    outer.insert(outer.begin() + static_cast<ptrdiff_t>(at) + 1, detour.begin(), detour.end());
    return true;
}

bool keyholeOuter(const std::unique_ptr<PolyPath64>& outer, Paths64& paths, int64_t step) {
    if (!outer->Count()) {
        paths.push_back(outer->Polygon());
        return true;
    }

    Paths64 holes;
    holes.reserve(outer->Count());
    for (const auto& hole : *outer) {
        Path64 p = hole->Polygon();
        const size_t index = lowestPointIndex(p);
        if (index > 0) std::rotate(p.begin(), p.begin() + static_cast<ptrdiff_t>(index), p.end());
        holes.push_back(std::move(p));
    }
    std::sort(holes.begin(), holes.end(), [](const Path64& a, const Path64& b) {
        return a[0].y > b[0].y;
    });

    Path64 merged = outer->Polygon();
    for (const Path64& hole : holes) {
        if (!joinHole(merged, hole, step)) return false;
    }
    paths.push_back(std::move(merged));

    // Nested islands inside holes become standalone polygons.
    for (const auto& hole : *outer) {
        for (const auto& nestedOuter : *hole) {
            if (!keyholeOuter(nestedOuter, paths, step)) return false;
        }
    }
    return true;
}

} // namespace

bool keyholePolyTree(const PolyTree64& tree, Paths64& solution, int64_t gridStep) {
    if (gridStep < 1) gridStep = 1;
    for (const auto& outer : tree) {
        if (!keyholeOuter(outer, solution, gridStep)) return false;
    }
    return true;
}

} // namespace gds
