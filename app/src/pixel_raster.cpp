#include "pixel_raster.h"

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <functional>
#include <mutex>
#include <numeric>
#include <thread>

namespace pixel {
namespace {

// Coverage below this is rounding noise of the area sums (edges lying exactly
// on pixel boundaries); at 1-eps the pixel is fully covered.
constexpr double kEps = 1e-7;
// Coordinates this close to a column boundary are taken as exactly on it.
constexpr double kSnap = 1e-9;
// Edges spanning at most this many index buckets are stored in each of them.
constexpr int kMaxBucketSpan = 3;
constexpr uint32_t kBlockPoints = 64;

// Fixed pool: the coverage of different slots and the compositing of row
// bands are independent, so a full rebuild of all layers takes a few ms.
class Pool {
public:
    static Pool& shared() {
        static Pool pool;
        return pool;
    }

    // Runs body(part) for every part in [0, parts); returns when all are done.
    void run(int parts, const std::function<void(int)>& body) {
        if (parts <= 0) return;
        std::lock_guard<std::mutex> user(userMutex_);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            body_ = &body;
            parts_ = parts;
            next_ = 0;
            active_ = 1;
            failed_ = nullptr;
        }
        work_.notify_all();
        for (;;) {
            const int part = claim();
            if (part < 0) break;
            runPart(body, part);
        }
        std::unique_lock<std::mutex> lock(mutex_);
        --active_;
        done_.wait(lock, [this] { return active_ == 0; });
        body_ = nullptr;
        if (failed_) std::rethrow_exception(failed_);
    }

private:
    Pool() : threads_(std::max(1u, std::min(8u, std::thread::hardware_concurrency() / 2u))) {
        for (auto& thread : threads_) thread = std::thread([this] { worker(); });
    }
    ~Pool() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stop_ = true;
        }
        work_.notify_all();
        for (auto& thread : threads_) thread.join();
    }

    int claim() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (next_ >= parts_) return -1;
        ++active_;
        return next_++;
    }

    void runPart(const std::function<void(int)>& body, int part) {
        try {
            body(part);
        } catch (...) {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!failed_) failed_ = std::current_exception();
        }
        std::lock_guard<std::mutex> lock(mutex_);
        if (--active_ == 0) done_.notify_all();
    }

    void worker() {
        for (;;) {
            const std::function<void(int)>* body = nullptr;
            int part = -1;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                work_.wait(lock, [this] { return stop_ || (body_ && next_ < parts_); });
                if (stop_) return;
                body = body_;
                ++active_;
                part = next_++;
            }
            runPart(*body, part);
        }
    }

    std::vector<std::thread> threads_;
    std::mutex userMutex_; // serializes run() callers: body_ is a single slot
    std::mutex mutex_;
    std::condition_variable work_, done_;
    const std::function<void(int)>* body_ = nullptr;
    int parts_ = 0, next_ = 0, active_ = 0;
    bool stop_ = false;
    std::exception_ptr failed_;
};

struct Layer {
    std::vector<double> x, y;         // vertices in nm, polygons concatenated
    std::vector<uint32_t> start;      // start[p] .. start[p+1] is polygon p
    std::vector<int8_t> orient;       // sign that makes polygon p positive on screen
    std::vector<uint32_t> blockPoly;  // polygon of vertex (i * kBlockPoints)
    double minY = 0.0, maxY = 0.0;
    int buckets = 0;
    double bucketHeight = 0.0;
    std::vector<uint32_t> bucketStart; // buckets + 1 entries into bucketEdges
    std::vector<uint32_t> bucketEdges; // edge id = index of its first vertex
    std::vector<uint32_t> longEdges;   // edges too tall for the bucket lists
};

int polygonOf(const Layer& layer, uint32_t vertex) {
    size_t p = layer.blockPoly[vertex / kBlockPoints];
    while (layer.start[p + 1] <= vertex) ++p;
    return (int)p;
}

void buildIndex(Layer& layer) {
    const size_t polygonCount = layer.start.size() - 1;
    layer.blockPoly.assign(layer.x.size() / kBlockPoints + 1u, 0);
    {
        size_t p = 0;
        for (size_t b = 0; b < layer.blockPoly.size(); ++b) {
            const uint32_t vertex = (uint32_t)(b * kBlockPoints);
            while (layer.start[p + 1] <= vertex) ++p;
            layer.blockPoly[b] = (uint32_t)p;
        }
    }
    layer.minY = layer.maxY = layer.y[0];
    for (double value : layer.y) {
        layer.minY = std::min(layer.minY, value);
        layer.maxY = std::max(layer.maxY, value);
    }

    size_t count = 0;
    auto forEachEdge = [&](auto&& fn) {
        for (size_t p = 0; p < polygonCount; ++p) {
            const uint32_t end = layer.start[p + 1];
            for (uint32_t k = layer.start[p]; k < end; ++k) {
                const uint32_t next = k + 1 < end ? k + 1 : layer.start[p];
                if (layer.y[k] == layer.y[next]) continue; // horizontal: no area
                fn(k, layer.y[k], layer.y[next]);
            }
        }
    };
    forEachEdge([&](uint32_t, double, double) { ++count; });
    int buckets = std::clamp((int)std::sqrt((double)count), 1, 4096);
    layer.bucketHeight = (layer.maxY - layer.minY) / (double)buckets;
    if (!(layer.bucketHeight > 0.0)) {
        buckets = 1;
        layer.bucketHeight = 1.0;
    }
    layer.buckets = buckets;
    auto bucketOf = [&](double value) {
        return std::clamp((int)((value - layer.minY) / layer.bucketHeight), 0, buckets - 1);
    };
    std::vector<uint32_t> counts((size_t)buckets + 1u, 0);
    forEachEdge([&](uint32_t k, double ya, double yb) {
        const int b0 = bucketOf(ya), b1 = bucketOf(yb);
        if (std::abs(b1 - b0) <= kMaxBucketSpan) {
            for (int b = std::min(b0, b1); b <= std::max(b0, b1); ++b) ++counts[(size_t)b];
        } else {
            layer.longEdges.push_back(k);
        }
    });
    layer.bucketStart.assign((size_t)buckets + 1u, 0);
    for (int b = 0; b < buckets; ++b) {
        layer.bucketStart[(size_t)b + 1] = layer.bucketStart[(size_t)b] + counts[(size_t)b];
    }
    layer.bucketEdges.assign((size_t)layer.bucketStart[(size_t)buckets], 0);
    auto cursor = layer.bucketStart;
    forEachEdge([&](uint32_t k, double ya, double yb) {
        const int b0 = bucketOf(ya), b1 = bucketOf(yb);
        if (std::abs(b1 - b0) > kMaxBucketSpan) return;
        for (int b = std::min(b0, b1); b <= std::max(b0, b1); ++b) layer.bucketEdges[(size_t)cursor[(size_t)b]++] = k;
    });
}

// Candidate edge in viewport pixels (y grows down).
struct Cand {
    double xa, ya, dx, dy;
    double s;   // winding sign on screen, polygon orientation included
    int r0, r1; // rows [r0, r1) touched
    bool vertical;
};

struct Event {
    int col;
    double direct; // area of column `col` to the right of the edge
    double tail;   // area added to every column from `col` on
};

struct Scratch {
    std::vector<Cand> cands, sorted, active;
    std::vector<Event> events;
    std::vector<uint32_t> rowStart, cursor, stamp;
    uint32_t mark = 0;
};

thread_local Scratch tls;

// Signed-area rasterization (Lien/Shantz/Pratt): per pixel row every edge
// contributes the area between itself and the right boundary of each column it
// crosses; a running sum along the row turns that into the exact winding
// integral of every pixel, i.e. its true covered area.
template <class Emit>
void coverageOf(const Layer& layer, const View& view, Emit&& emit) {
    const int width = view.width;
    const int height = view.height;
    Scratch& t = tls;
    t.cands.clear();
    const double bottom = view.topNm - (double)height * view.nmPerPixel;
    if (view.nmPerPixel > 0.0 && !layer.start.empty() && bottom < layer.maxY && view.topNm > layer.minY) {
        const double inv = 1.0 / view.nmPerPixel;
        auto addEdge = [&](uint32_t k, uint32_t next, int orient) {
            const double yk = layer.y[k], ynext = layer.y[next];
            const double ya = (view.topNm - yk) * inv;
            const double yb = (view.topNm - ynext) * inv;
            double ylo = std::min(ya, yb), yhi = std::max(ya, yb);
            if (yhi <= 0.0 || ylo >= (double)height) return;
            ylo = std::max(ylo, 0.0);
            yhi = std::min(yhi, (double)height);
            const int r0 = (int)std::floor(ylo);
            const int r1 = (int)std::ceil(yhi);
            if (r1 <= r0) return;
            const double xk = layer.x[k];
            const double xnext = layer.x[next];
            t.cands.push_back({(xk - view.leftNm) * inv, ya, (xnext - xk) * inv, yb - ya,
                               (double)orient * ((yb < ya) ? 1.0 : -1.0), r0, r1, xnext == xk});
        };
        const size_t polygonCount = layer.start.size() - 1;
        if (bottom <= layer.minY && view.topNm >= layer.maxY) {
            // Whole layer height in view: plain order, no dedup needed.
            for (size_t p = 0; p < polygonCount; ++p) {
                const uint32_t end = layer.start[p + 1];
                for (uint32_t k = layer.start[p]; k < end; ++k) {
                    const uint32_t next = k + 1 < end ? k + 1 : layer.start[p];
                    if (layer.y[k] == layer.y[next]) continue;
                    addEdge(k, next, layer.orient[p]);
                }
            }
        } else {
            if (t.stamp.size() < layer.x.size()) {
                t.stamp.assign(layer.x.size(), 0);
                t.mark = 0;
            }
            if (++t.mark == 0) {
                std::fill(t.stamp.begin(), t.stamp.end(), 0u);
                t.mark = 1;
            }
            auto visit = [&](uint32_t k) {
                if (t.stamp[k] == t.mark) return;
                t.stamp[k] = t.mark;
                const int p = polygonOf(layer, k);
                const uint32_t end = layer.start[(size_t)p + 1];
                const uint32_t next = k + 1 < end ? k + 1 : layer.start[(size_t)p];
                if (layer.y[k] == layer.y[next]) return;
                addEdge(k, next, layer.orient[(size_t)p]);
            };
            const int b0 = std::clamp((int)((bottom - layer.minY) / layer.bucketHeight), 0, layer.buckets - 1);
            const int b1 = std::clamp((int)((view.topNm - layer.minY) / layer.bucketHeight), 0, layer.buckets - 1);
            for (int b = b0; b <= b1; ++b) {
                for (uint32_t i = layer.bucketStart[(size_t)b]; i < layer.bucketStart[(size_t)b + 1]; ++i) {
                    visit(layer.bucketEdges[i]);
                }
            }
            for (uint32_t k : layer.longEdges) visit(k);
        }
    }

    // Edges sorted by their first row.
    t.rowStart.assign((size_t)height + 1u, 0);
    for (const Cand& c : t.cands) ++t.rowStart[(size_t)c.r0];
    {
        uint32_t sum = 0;
        for (int r = 0; r < height; ++r) {
            const uint32_t count = t.rowStart[(size_t)r];
            t.rowStart[(size_t)r] = sum;
            sum += count;
        }
        t.rowStart[(size_t)height] = sum;
    }
    t.sorted.resize(t.cands.size());
    t.cursor.assign(t.rowStart.begin(), t.rowStart.begin() + height);
    for (const Cand& c : t.cands) t.sorted[(size_t)t.cursor[(size_t)c.r0]++] = c;

    auto rowEvents = [&](const Cand& e, int row) {
        const double ylo = std::min(e.ya, e.ya + e.dy);
        const double yhi = std::max(e.ya, e.ya + e.dy);
        const double top = std::max(ylo, (double)row);
        const double bottomRow = std::min(yhi, (double)row + 1.0);
        if (!(bottomRow > top)) return;
        const double h = bottomRow - top; // height of the edge inside this row
        if (e.vertical) {
            const double x = e.xa;
            const double fx = std::floor(x);
            if (fx >= (double)width) return; // right of the viewport
            const double sh = e.s * h;
            if (fx < 0.0) {
                t.events.push_back({0, 0.0, sh}); // whole row to the right of the edge
                return;
            }
            const int c = (int)fx;
            t.events.push_back({c, sh * ((double)c + 1.0 - x), 0.0});
            if (c + 1 < width) t.events.push_back({c + 1, 0.0, sh});
            return;
        }
        // Part of the edge inside this row, as parameters along the edge.
        double t0 = ((double)row - e.ya) / e.dy;
        double t1 = ((double)row + 1.0 - e.ya) / e.dy;
        if (t0 > t1) std::swap(t0, t1);
        t0 = std::max(t0, 0.0);
        t1 = std::min(t1, 1.0);
        if (t1 <= t0) return;
        const double px = e.xa + t0 * e.dx;
        const double qx = e.xa + t1 * e.dx;
        // Canonical direction: from the lower x to the higher x.
        const double lx = std::min(px, qx), hx0 = std::max(px, qx);
        const double ly = px <= qx ? e.ya + t0 * e.dy : e.ya + t1 * e.dy;
        const double hy = px <= qx ? e.ya + t1 * e.dy : e.ya + t0 * e.dy;
        // An edge ending exactly on a column boundary (the usual case for
        // grid geometry) must not count that column as touched: rounding
        // noise would otherwise shift its tail by one column.
        double hx = hx0;
        const double snapped = std::round(hx);
        if (std::fabs(hx - snapped) <= kSnap) hx = snapped;
        const double sh = e.s * std::fabs(hy - ly); // signed height inside this row
        if (hx <= 0.0) { // whole row to the right of the edge
            t.events.push_back({0, 0.0, sh});
            return;
        }
        if (lx >= (double)width) return; // right of the viewport
        const int c0 = std::max(0, (int)std::floor(lx));
        const int c1 = std::min(width - 1, (int)std::floor(hx));
        const double slope = hx > lx ? (hy - ly) / (hx - lx) : 0.0;
        for (int c = c0; c <= c1; ++c) {
            const double xIn = std::max(lx, (double)c);
            const double xOut = std::min(hx, (double)c + 1.0);
            if (xOut <= xIn) continue;
            const double yIn = ly + (xIn - lx) * slope;
            const double yOut = ly + (xOut - lx) * slope;
            // Trapezoid between the in-column edge piece and the right
            // boundary of the column, plus the height of the edge part that
            // lies left of the column: both are "edge left of this column".
            const double trapezoid = std::fabs(yOut - yIn) * ((double)c + 1.0 - 0.5 * (xIn + xOut));
            const double leftHeight = std::fabs(yIn - ly);
            t.events.push_back({c, e.s * (trapezoid + leftHeight), 0.0});
        }
        const int tailCol = (int)std::ceil(hx); // first column entirely right of the edge
        if (tailCol < width) t.events.push_back({tailCol, 0.0, sh});
    };

    t.active.clear();
    uint32_t next = 0;
    for (int row = 0; row < height; ++row) {
        while (next < t.rowStart[(size_t)row + 1]) t.active.push_back(t.sorted[(size_t)next++]);
        if (t.active.empty()) {
            emit(row, 0, width, 0.0);
            continue;
        }
        t.events.clear();
        size_t keep = 0;
        for (size_t k = 0; k < t.active.size(); ++k) {
            const Cand e = t.active[k];
            rowEvents(e, row);
            if (e.r1 != row + 1) t.active[keep++] = e;
        }
        t.active.resize(keep);
        std::sort(t.events.begin(), t.events.end(),
                  [](const Event& a, const Event& b) { return a.col < b.col; });
        // coverage(col) = direct(col) + sum of tails at columns <= col
        double run = 0.0;
        size_t i = 0;
        int col = 0;
        while (i < t.events.size()) {
            const int c = t.events[i].col;
            if (c > col) emit(row, col, c, run);
            double direct = 0.0;
            while (i < t.events.size() && t.events[i].col == c) {
                direct += t.events[i].direct;
                run += t.events[i].tail;
                ++i;
            }
            emit(row, c, c + 1, direct + run);
            col = c + 1;
        }
        if (col < width) emit(row, col, width, run);
    }
}

bool integral(double value) {
    return std::fabs(value) < 9.0e15 && value == std::floor(value);
}

} // namespace

struct Scene::Impl {
    std::vector<std::unique_ptr<Layer>> slots;
    double dbuToNm = 1.0;
    long long unitDbu = 0; // GCD of vertex offsets, -1 = unknown
    bool haveReference = false;
    double referenceX = 0.0, referenceY = 0.0;
    // Per-slot coverage scratch, reused between renders (render() is serialized by the caller).
    mutable std::vector<std::vector<uint8_t>> alphaCache;

    const Layer* layer(int slot) const {
        if (slot < 0 || slot >= (int)slots.size()) return nullptr;
        return slots[(size_t)slot].get();
    }

    // Grid pitch bookkeeping: every vertex offset from the first vertex narrows the GCD.
    void feedUnit(double vx, double vy) {
        if (unitDbu < 0) return;
        if (!integral(vx) || !integral(vy)) {
            unitDbu = -1;
            return;
        }
        if (!haveReference) {
            haveReference = true;
            referenceX = vx;
            referenceY = vy;
            return;
        }
        unitDbu = std::gcd(unitDbu, std::llabs((long long)vx - (long long)referenceX));
        unitDbu = std::gcd(unitDbu, std::llabs((long long)vy - (long long)referenceY));
    }
};

Scene::Scene() : impl_(std::make_unique<Impl>()) {}
Scene::~Scene() = default;

void Scene::clear() {
    impl_->slots.clear();
    impl_->unitDbu = 0;
    impl_->haveReference = false;
}

void Scene::setDbuToNm(double nm) {
    impl_->dbuToNm = nm > 0.0 ? nm : 1.0;
}

bool Scene::empty() const {
    return impl_->slots.empty();
}

int Scene::slotCount() const {
    return (int)impl_->slots.size();
}

int Scene::polygonCount(int slot) const {
    const Layer* layer = impl_->layer(slot);
    return layer ? (int)layer->start.size() - 1 : 0;
}

double Scene::unitNm() const {
    return impl_->unitDbu > 0 ? (double)impl_->unitDbu * impl_->dbuToNm : 0.0;
}

void Scene::setLayer(int slot, std::vector<gdsio::Polygon> polygons) {
    if (slot < 0) return;
    Impl& impl = *impl_;
    if ((size_t)slot >= impl.slots.size()) impl.slots.resize((size_t)slot + 1u);
    std::unique_ptr<Layer> layer(new Layer());
    for (const gdsio::Polygon& polygon : polygons) {
        const size_t n = polygon.points.size();
        if (n < 3) continue;
        // Orientation from the signed area taken relative to the first vertex.
        // Screen y points down, so a GDS counter-clockwise loop (positive
        // area) is negative on screen and gets its winding flipped.
        double area = 0.0;
        const double x0 = polygon.points[0].x, y0 = polygon.points[0].y;
        for (size_t i = 0; i < n; ++i) {
            const gdsio::Point& a = polygon.points[i];
            const gdsio::Point& b = polygon.points[(i + 1) % n];
            area += (a.x - x0) * (b.y - y0) - (b.x - x0) * (a.y - y0);
            impl.feedUnit(a.x, a.y);
        }
        if (area == 0.0) continue; // degenerate
        layer->start.push_back((uint32_t)layer->x.size());
        layer->orient.push_back(area > 0.0 ? (int8_t)-1 : (int8_t)1);
        for (const gdsio::Point& p : polygon.points) {
            layer->x.push_back(p.x * impl.dbuToNm);
            layer->y.push_back(p.y * impl.dbuToNm);
        }
    }
    layer->start.push_back((uint32_t)layer->x.size());
    if (layer->start.size() > 1) buildIndex(*layer);
    impl.slots[(size_t)slot] = std::move(layer);
}

bool Scene::coverage(int slot, const View& view, std::vector<uint8_t>& outAlpha) const {
    const size_t pixels = (size_t)std::max(view.width, 0) * (size_t)std::max(view.height, 0);
    outAlpha.assign(pixels, 0);
    const Layer* layer = impl_->layer(slot);
    if (!layer || pixels == 0) return false;
    bool any = false;
    uint8_t* out = outAlpha.data();
    coverageOf(*layer, view, [&](int row, int begin, int end, double cov) {
        cov = std::fabs(cov);
        uint8_t alpha;
        if (cov < kEps) alpha = 0;
        else if (cov > 1.0 - kEps) alpha = 255;
        else alpha = (uint8_t)(cov * 255.0 + 0.5);
        if (alpha != 0) any = true;
        if (end > begin) std::memset(out + (size_t)row * (size_t)view.width + (size_t)begin, alpha, (size_t)(end - begin));
    });
    return any;
}

bool Scene::coverageF(int slot, const View& view, std::vector<float>& out) const {
    const size_t pixels = (size_t)std::max(view.width, 0) * (size_t)std::max(view.height, 0);
    out.assign(pixels, 0.0f);
    const Layer* layer = impl_->layer(slot);
    if (!layer || pixels == 0) return false;
    bool any = false;
    float* data = out.data();
    coverageOf(*layer, view, [&](int row, int begin, int end, double cov) {
        cov = std::fabs(cov);
        if (cov < kEps) cov = 0.0;
        else if (cov > 1.0 - kEps) cov = 1.0;
        if (cov != 0.0) any = true;
        for (int c = begin; c < end; ++c) data[(size_t)row * (size_t)view.width + (size_t)c] = (float)cov;
    });
    return any;
}

void Scene::render(const View& view, const std::vector<int>& order, const LayerStyle* styles,
                   std::vector<uint32_t>& outRgba) const {
    const int width = std::max(view.width, 0);
    const int height = std::max(view.height, 0);
    const size_t pixels = (size_t)width * (size_t)height;
    if (pixels == 0) {
        outRgba.clear();
        return;
    }
    struct Item {
        int slot;
        float r, g, b;
        float alphaScale;
    };
    std::vector<std::vector<uint8_t>>& alphas = impl_->alphaCache; // shared by the pool threads
    std::vector<Item> items;
    std::vector<uint8_t> hasPixels;
    uint32_t seen = 0;
    for (int slot : order) {
        if (slot < 0 || slot >= 32 || (seen & (1u << slot)) || !impl_->layer(slot)) continue;
        seen |= 1u << slot;
        const LayerStyle& style = styles[slot];
        const float opacity = std::clamp(style.opacity, 0.0f, 1.0f);
        if (opacity <= 0.0f) continue;
        items.push_back({slot, (float)((style.color >> 16) & 0xFFu), (float)((style.color >> 8) & 0xFFu),
                         (float)(style.color & 0xFFu), opacity / 255.0f});
    }
    hasPixels.assign(items.size(), 0);
    alphas.resize(items.size());
    for (std::vector<uint8_t>& buffer : alphas) buffer.resize(pixels);
    Pool::shared().run((int)items.size(), [&](int i) {
        hasPixels[(size_t)i] = coverage(items[(size_t)i].slot, view, alphas[(size_t)i]) ? 1 : 0;
    });

    outRgba.resize(pixels);
    constexpr int kBandRows = 16;
    Pool::shared().run((height + kBandRows - 1) / kBandRows, [&](int band) {
        const int y0 = band * kBandRows;
        const int y1 = std::min(height, y0 + kBandRows);
        for (int y = y0; y < y1; ++y) {
            uint32_t* out = outRgba.data() + (size_t)y * (size_t)width;
            for (int x = 0; x < width; ++x) {
                // Premultiplied "over" of the straight-alpha layers; the GPU
                // then blends the result over the canvas like a single layer.
                float pr = 0.0f, pg = 0.0f, pb = 0.0f, pa = 0.0f;
                for (size_t i = 0; i < items.size(); ++i) {
                    if (hasPixels[i] == 0) continue;
                    const float a = (float)alphas[i][(size_t)y * (size_t)width + (size_t)x] * items[i].alphaScale;
                    if (a == 0.0f) continue;
                    const float rest = 1.0f - a; // what the layers below keep
                    pr = items[i].r * a + pr * rest;
                    pg = items[i].g * a + pg * rest;
                    pb = items[i].b * a + pb * rest;
                    pa = a + pa * rest;
                }
                if (pa <= 0.0f) {
                    out[x] = 0u;
                    continue;
                }
                const float k = 1.0f / pa; // straight colour from the premultiplied sum
                auto channel = [k](float c) {
                    return (uint32_t)std::clamp(c * k + 0.5f, 0.0f, 255.0f);
                };
                const uint32_t alpha8 = (uint32_t)std::clamp(pa * 255.0f + 0.5f, 0.0f, 255.0f);
                out[x] = (alpha8 << 24) | (channel(pb) << 16) | (channel(pg) << 8) | channel(pr);
            }
        }
    });
}

} // namespace pixel
