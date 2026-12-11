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

namespace {

int32_t peso_simples(const std::vector<int32_t>& nivel, ArcWeight arc, int base, int p, int q) {
    switch (arc) {
        case ArcWeight::Target: return nivel[q] + base;
        case ArcWeight::Mean: return (nivel[p] + nivel[q] + 1) / 2 + base;
        case ArcWeight::AbsDiff: return std::abs(nivel[p] - nivel[q]) + base;
    }
    return base;
}

}  // namespace

int32_t oriented_weight(const std::vector<int32_t>& nivel, const ImageCost& c, int p, int q) {
    const float alfa = std::clamp(c.polarity, -1.0f, 1.0f);
    const float d = static_cast<float>(peso_simples(nivel, c.arc, std::max(0, c.base), p, q));
    float fator = 1.0f;
    if (nivel[p] > nivel[q]) fator = 1.0f + alfa;
    else if (nivel[p] < nivel[q]) fator = 1.0f - alfa;
    return static_cast<int32_t>(std::lround(d * fator));
}

void ift_update_on_levels(Forest& f, const std::vector<int32_t>& nivel, const ImageCost& c,
                          const Adjacency& adjacency, const std::vector<int>& removed,
                          const std::vector<SeedChange>& added, Tiebreak tiebreak) {
    const int levels = std::clamp(c.levels, 2, 65536);
    const int base = std::max(0, c.base);
    const ArcWeight arc = c.arc;
    const auto peso = [&](int p, int q) { return peso_simples(nivel, arc, base, p, q); };
    if (c.function == PathFunction::Oift) {
        // A árvore de objeto mede o arco no sentido em que anda, de p pra q;
        // a de fundo mede ao contrário, de q pra p. Assim todo arco da
        // fronteira é medido do objeto pro fundo.
        const int32_t* rotulo = f.label.data.get();
        const auto orientado = [&](int p, int q) {
            return rotulo[p] == 1 ? oriented_weight(nivel, c, p, q) : oriented_weight(nivel, c, q, p);
        };
        const float alfa = std::abs(std::clamp(c.polarity, -1.0f, 1.0f));
        const int max_arc = static_cast<int>(std::ceil((levels - 1 + base) * (1.0f + alfa))) + 1;
        ift_update(f, adjacency, removed, added, max_arc, orientado,
                   [](int32_t, int32_t w) { return w; }, tiebreak);
        return;
    }
    const int max_arc = levels - 1 + base;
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
