#include "ift.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

const char* path_function_name(PathFunction f) {
    return f == PathFunction::Fmax ? "fmax" : "fsum";
}

const char* arc_weight_name(ArcWeight w) {
    switch (w) {
        case ArcWeight::Target: return "valor no destino";
        case ArcWeight::Mean: return "média dos dois";
        case ArcWeight::AbsDiff: return "diferença";
    }
    return "";
}

Forest ift_on_image(MapView<float> image, MapView<int32_t> seeds, const Adjacency& adjacency,
                    PathFunction function, ArcWeight arc, int levels, int base,
                    Tiebreak tiebreak) {
    const int W = image.width;
    const int H = image.height;
    levels = std::clamp(levels, 2, 65536);
    base = std::max(0, base);

    float lo = image.at(0, 0);
    float hi = lo;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            lo = std::min(lo, image.at(x, y));
            hi = std::max(hi, image.at(x, y));
        }
    }
    const float escala = hi > lo ? static_cast<float>(levels - 1) / (hi - lo) : 0.0f;
    std::vector<int32_t> nivel(static_cast<std::size_t>(W) * H);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            nivel[static_cast<std::size_t>(y) * W + x] =
                static_cast<int32_t>(std::lround((image.at(x, y) - lo) * escala));
        }
    }

    const auto peso = [&](int p, int q) -> int32_t {
        switch (arc) {
            case ArcWeight::Target: return nivel[q] + base;
            case ArcWeight::Mean: return (nivel[p] + nivel[q] + 1) / 2 + base;
            case ArcWeight::AbsDiff: return std::abs(nivel[p] - nivel[q]) + base;
        }
        return base;
    };
    const int max_arc = levels - 1 + base;
    if (function == PathFunction::Fmax) {
        return ift(W, H, adjacency, seeds, max_arc, peso,
                   [](int32_t c, int32_t w) { return std::max(c, w); }, tiebreak);
    }
    return ift(W, H, adjacency, seeds, max_arc, peso,
               [](int32_t c, int32_t w) { return c + w; }, tiebreak);
}
