#include "cooccurrence.h"

#include <algorithm>
#include <cmath>
#include <vector>

Map<float> cooccurrence(MapView<float> image, int levels, int dx, int dy, float low, float high,
                        bool symmetric) {
    levels = std::clamp(levels, 2, 256);
    Map<float> matriz(levels, levels);
    std::vector<long long> contagem(static_cast<std::size_t>(levels) * levels, 0);

    const float faixa = high > low ? high - low : 1.0f;
    std::vector<int> nivel(static_cast<std::size_t>(image.width) * image.height);
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            const float v = (image.at(x, y) - low) / faixa;
            // O topo da faixa cai no último nível, não num nível a mais.
            const int n = static_cast<int>(std::floor(v * static_cast<float>(levels)));
            nivel[static_cast<std::size_t>(y) * image.width + x] = std::clamp(n, 0, levels - 1);
        }
    }

    long long total = 0;
    for (int y = std::max(0, -dy); y < std::min(image.height, image.height - dy); ++y) {
        for (int x = std::max(0, -dx); x < std::min(image.width, image.width - dx); ++x) {
            const int i = nivel[static_cast<std::size_t>(y) * image.width + x];
            const int j = nivel[static_cast<std::size_t>(y + dy) * image.width + x + dx];
            ++contagem[static_cast<std::size_t>(i) * levels + j];
            ++total;
            if (symmetric) {
                ++contagem[static_cast<std::size_t>(j) * levels + i];
                ++total;
            }
        }
    }

    for (int i = 0; i < levels; ++i) {
        for (int j = 0; j < levels; ++j) {
            const long long c = contagem[static_cast<std::size_t>(i) * levels + j];
            matriz.view().at(j, i) =
                total > 0 ? static_cast<float>(static_cast<double>(c) / total) : 0.0f;
        }
    }
    return matriz;
}

CooccurrenceStats cooccurrence_stats(MapView<float> matrix) {
    CooccurrenceStats t;
    const int n = matrix.width;
    double mr = 0.0, mc = 0.0;
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n; ++j) {
            const double p = matrix.at(j, i);
            mr += i * p;
            mc += j * p;
        }
    }
    double vr = 0.0, vc = 0.0, cov = 0.0;
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n; ++j) {
            const double p = matrix.at(j, i);
            t.max_probability = std::max(t.max_probability, p);
            vr += (i - mr) * (i - mr) * p;
            vc += (j - mc) * (j - mc) * p;
            cov += (i - mr) * (j - mc) * p;
            t.contrast += static_cast<double>(i - j) * (i - j) * p;
            t.uniformity += p * p;
            t.homogeneity += p / (1.0 + std::abs(i - j));
            if (p > 0.0) {
                t.entropy -= p * std::log2(p);
            }
        }
    }
    if (vr > 0.0 && vc > 0.0) {
        t.correlation = cov / std::sqrt(vr * vc);
    } else {
        t.correlation_defined = false;
    }
    return t;
}
