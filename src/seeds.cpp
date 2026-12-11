#include "seeds.h"

#include <algorithm>
#include <cmath>

#include "value.h"

void SeedSet::add(SeedStroke stroke) {
    strokes.resize(static_cast<std::size_t>(std::clamp(active, 0, static_cast<int>(strokes.size()))));
    strokes.push_back(std::move(stroke));
    active = static_cast<int>(strokes.size());
}

bool SeedSet::undo() {
    if (active <= 0) {
        return false;
    }
    --active;
    return true;
}

bool SeedSet::redo() {
    if (active >= static_cast<int>(strokes.size())) {
        return false;
    }
    ++active;
    return true;
}

namespace {

void carimbo(Map<int32_t>& m, float cx, float cy, float r, int32_t valor) {
    const int x0 = std::max(0, static_cast<int>(std::floor(cx - r)));
    const int x1 = std::min(m.width - 1, static_cast<int>(std::ceil(cx + r)));
    const int y0 = std::max(0, static_cast<int>(std::floor(cy - r)));
    const int y1 = std::min(m.height - 1, static_cast<int>(std::ceil(cy + r)));
    const float r2 = r * r;
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const float dx = x + 0.5f - cx;
            const float dy = y + 0.5f - cy;
            if (dx * dx + dy * dy <= r2) {
                m.view().at(x, y) = valor;
            }
        }
    }
}

}  // namespace

Map<int32_t> rasterize_seeds(const SeedSet& seeds, int width, int height) {
    Map<int32_t> m(width, height);
    std::fill(m.data.get(), m.data.get() + m.count(), 0);
    const int n = std::clamp(seeds.active, 0, static_cast<int>(seeds.strokes.size()));
    for (int k = 0; k < n; ++k) {
        const SeedStroke& s = seeds.strokes[static_cast<std::size_t>(k)];
        const int32_t valor = s.erase ? 0 : s.label;
        // Raio menor que meio pixel não acerta centro nenhum e o traço some.
        const float r = std::max(s.radius, 0.5f);
        const std::size_t pontos = s.points.size() / 2;
        for (std::size_t i = 0; i < pontos; ++i) {
            const float x = s.points[2 * i];
            const float y = s.points[2 * i + 1];
            if (i == 0) {
                carimbo(m, x, y, r, valor);
                continue;
            }
            const float px = s.points[2 * i - 2];
            const float py = s.points[2 * i - 1];
            const float d = std::hypot(x - px, y - py);
            const int passos = std::max(1, static_cast<int>(std::ceil(d / (0.5f * r))));
            for (int t = 1; t <= passos; ++t) {
                const float f = static_cast<float>(t) / passos;
                carimbo(m, px + f * (x - px), py + f * (y - py), r, valor);
            }
        }
    }
    return m;
}

uint32_t seed_color(int32_t label) {
    if (label <= 0) {
        return 0;
    }
    unsigned char rgb[3];
    label_color(label, rgb);
    return 0xff000000u | (static_cast<uint32_t>(rgb[2]) << 16) | (static_cast<uint32_t>(rgb[1]) << 8) | rgb[0];
}
