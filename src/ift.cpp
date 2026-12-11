#include "ift.h"

#include <cmath>
#include <cstdlib>

Forest empty_forest(int width, int height) {
    Forest f;
    f.cost = Map<int32_t>(width, height);
    f.root = Map<int32_t>(width, height);
    f.pred = Map<int32_t>(width, height);
    f.label = Map<int32_t>(width, height);
    f.cost.fill(kInfiniteCost);
    f.root.fill(-1);
    f.pred.fill(-1);
    f.label.fill(0);
    return f;
}

const char* path_function_name(PathFunction f) {
    switch (f) {
        case PathFunction::Fmax: return "fmax";
        case PathFunction::Fsum: return "fsum";
        case PathFunction::Oift: return "OIFT";
    }
    return "";
}

const char* arc_weight_name(ArcWeight w) {
    switch (w) {
        case ArcWeight::Target: return "valor no destino";
        case ArcWeight::Mean: return "média dos dois";
        case ArcWeight::AbsDiff: return "diferença";
        case ArcWeight::Sum: return "soma dos dois";
    }
    return "";
}

std::vector<int32_t> quantize_levels(MapView<float> image, int levels) {
    const int W = image.width;
    const int H = image.height;
    levels = std::clamp(levels, 2, 65536);
    std::vector<int32_t> nivel(static_cast<std::size_t>(W) * H, 0);
    if (W == 0 || H == 0) return nivel;
    float lo = image.at(0, 0);
    float hi = lo;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            lo = std::min(lo, image.at(x, y));
            hi = std::max(hi, image.at(x, y));
        }
    }
    const float escala = hi > lo ? static_cast<float>(levels - 1) / (hi - lo) : 0.0f;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            nivel[static_cast<std::size_t>(y) * W + x] =
                static_cast<int32_t>(std::lround((image.at(x, y) - lo) * escala));
        }
    }
    return nivel;
}

int32_t arc_weight(const std::vector<int32_t>& nivel, ArcWeight arc, int base, int p, int q) {
    switch (arc) {
        case ArcWeight::Target: return nivel[q] + base;
        case ArcWeight::Mean: return (nivel[p] + nivel[q] + 1) / 2 + base;
        case ArcWeight::AbsDiff: return std::abs(nivel[p] - nivel[q]) + base;
        case ArcWeight::Sum: return nivel[p] + nivel[q] + base;
    }
    return base;
}

int max_arc_weight(ArcWeight arc, int levels, int base) {
    return (arc == ArcWeight::Sum ? 2 * (levels - 1) : levels - 1) + base;
}

int32_t oift_weight(const std::vector<int32_t>& peso, const std::vector<int32_t>& intensidade,
                    float percent, bool object, int p, int q) {
    // A conta em double e o truncamento são os da glip; com float ou
    // arredondando, o arco que cai perto do inteiro muda de valor e o corte
    // muda junto.
    const float per = object ? percent : -percent;
    int32_t w = peso[p] + peso[q];
    if (intensidade[p] > intensidade[q]) {
        w = static_cast<int32_t>(w * (1.0 + per / 100.0));
    } else if (intensidade[p] < intensidade[q]) {
        w = static_cast<int32_t>(w * (1.0 - per / 100.0));
    }
    return w;
}

Forest oift(int width, int height, const std::vector<int32_t>& peso,
            const std::vector<int32_t>& intensidade, float percent, MapView<int32_t> seeds,
            const Adjacency& adjacency, Tiebreak tiebreak) {
    percent = std::clamp(percent, -100.0f, 100.0f);
    int32_t maior = 0;
    for (int32_t v : peso) maior = std::max(maior, v);
    const int max_arc = static_cast<int>(2.0 * maior * (1.0 + std::fabs(percent) / 100.0)) + 1;
    Forest f = empty_forest(width, height);
    std::vector<SeedChange> sementes;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            if (seeds.at(x, y) > 0) sementes.push_back({y * width + x, seeds.at(x, y)});
        }
    }
    const int32_t* rotulo = f.label.data.get();
    const auto w = [&](int p, int q) {
        return oift_weight(peso, intensidade, percent, rotulo[p] == 1, p, q);
    };
    ift_update(f, adjacency, {}, sementes, max_arc, w, [](int32_t, int32_t a) { return a; },
               tiebreak);
    return f;
}

long long oift_energy(MapView<int32_t> label, const std::vector<int32_t>& peso,
                      const std::vector<int32_t>& intensidade, float percent,
                      const Adjacency& adjacency) {
    percent = std::clamp(percent, -100.0f, 100.0f);
    long long energia = -1;
    for (int y = 0; y < label.height; ++y) {
        for (int x = 0; x < label.width; ++x) {
            if (label.at(x, y) != 1) continue;
            for (const Adjacency::Offset& o : adjacency.offsets) {
                const int qx = x + o.dx;
                const int qy = y + o.dy;
                if (qx < 0 || qy < 0 || qx >= label.width || qy >= label.height) continue;
                if (label.at(qx, qy) == 1) continue;
                const long long w = oift_weight(peso, intensidade, percent, true,
                                                y * label.width + x, qy * label.width + qx);
                energia = energia < 0 ? w : std::min(energia, w);
            }
        }
    }
    return energia;
}

void ift_update_on_levels(Forest& f, const std::vector<int32_t>& nivel, const ImageCost& c,
                          const Adjacency& adjacency, const std::vector<int>& removed,
                          const std::vector<SeedChange>& added, Tiebreak tiebreak) {
    const int levels = std::clamp(c.levels, 2, 65536);
    const int base = std::max(0, c.base);
    const ArcWeight arc = c.arc;
    const auto peso = [&](int p, int q) { return arc_weight(nivel, arc, base, p, q); };
    const int max_arc = max_arc_weight(arc, levels, base);
    if (c.function == PathFunction::Fmax) {
        ift_update(f, adjacency, removed, added, max_arc, peso,
                   [](int32_t a, int32_t w) { return std::max(a, w); }, tiebreak);
    } else {
        ift_update(f, adjacency, removed, added, max_arc, peso,
                   [](int32_t a, int32_t w) { return a + w; }, tiebreak);
    }
}

Forest ift_on_image(MapView<float> image, MapView<int32_t> seeds, const Adjacency& adjacency,
                    PathFunction function, ArcWeight arc, int levels, int base,
                    Tiebreak tiebreak) {
    const std::vector<int32_t> nivel = quantize_levels(image, levels);
    Forest f = empty_forest(image.width, image.height);
    std::vector<SeedChange> sementes;
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            if (seeds.at(x, y) > 0) sementes.push_back({y * image.width + x, seeds.at(x, y)});
        }
    }
    ift_update_on_levels(f, nivel, ImageCost{function, arc, levels, base}, adjacency, {},
                         sementes, tiebreak);
    return f;
}

void seed_changes(MapView<int32_t> before, MapView<int32_t> after, std::vector<int>& removed,
                  std::vector<SeedChange>& added) {
    removed.clear();
    added.clear();
    for (int y = 0; y < after.height; ++y) {
        for (int x = 0; x < after.width; ++x) {
            const int32_t a = before.at(x, y);
            const int32_t b = after.at(x, y);
            if (a == b) continue;
            const int p = y * after.width + x;
            if (a > 0) removed.push_back(p);
            if (b > 0) added.push_back({p, b});
        }
    }
}
