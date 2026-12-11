#include "slic.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

#include "spaces.h"

Map<int32_t> slic(ImageView image, int superpixels, float compactness, int iterations,
                  int* count) {
    const int W = image.width;
    const int H = image.height;
    const std::size_t N = static_cast<std::size_t>(W) * H;
    Map<int32_t> out(W, H);
    if (N == 0) {
        if (count) *count = 0;
        return out;
    }

    std::vector<float> lab(N * 3);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) to_space(Space::Lab, image.at(x, y), &lab[(static_cast<std::size_t>(y) * W + x) * 3]);
    }
    const auto L = [&](int x, int y, int c) { return lab[(static_cast<std::size_t>(y) * W + x) * 3 + c]; };

    superpixels = std::max(1, superpixels);
    const float S = std::max(1.0f, std::sqrt(static_cast<float>(N) / superpixels));
    const int passo = std::max(1, static_cast<int>(std::round(S)));

    struct Centro {
        float l, a, b, x, y;
    };
    std::vector<Centro> centros;
    for (int y = passo / 2; y < H; y += passo) {
        for (int x = passo / 2; x < W; x += passo) {
            // O centro desce pro menor gradiente da 3x3, pra não nascer em
            // cima de uma borda nem de um pixel de ruído.
            int bx = x;
            int by = y;
            float melhor = std::numeric_limits<float>::max();
            for (int dy = -1; dy <= 1 && W >= 3 && H >= 3; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const int cx = std::clamp(x + dx, 1, W - 2);
                    const int cy = std::clamp(y + dy, 1, H - 2);
                    float g = 0.0f;
                    for (int c = 0; c < 3; ++c) {
                        const float gx = L(cx + 1, cy, c) - L(cx - 1, cy, c);
                        const float gy = L(cx, cy + 1, c) - L(cx, cy - 1, c);
                        g += gx * gx + gy * gy;
                    }
                    if (g < melhor) {
                        melhor = g;
                        bx = cx;
                        by = cy;
                    }
                }
            }
            centros.push_back({L(bx, by, 0), L(bx, by, 1), L(bx, by, 2), static_cast<float>(bx),
                               static_cast<float>(by)});
        }
    }

    std::vector<int> rotulo(N, -1);
    std::vector<float> dist(N);
    const float m2 = compactness * compactness / (S * S);
    const int janela = static_cast<int>(std::ceil(S));
    for (int it = 0; it < std::max(1, iterations); ++it) {
        std::fill(dist.begin(), dist.end(), std::numeric_limits<float>::max());
        for (std::size_t k = 0; k < centros.size(); ++k) {
            const Centro& c = centros[k];
            const int x0 = std::max(0, static_cast<int>(c.x) - janela);
            const int x1 = std::min(W - 1, static_cast<int>(c.x) + janela);
            const int y0 = std::max(0, static_cast<int>(c.y) - janela);
            const int y1 = std::min(H - 1, static_cast<int>(c.y) + janela);
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    const float dl = L(x, y, 0) - c.l;
                    const float da = L(x, y, 1) - c.a;
                    const float db = L(x, y, 2) - c.b;
                    const float dx = x - c.x;
                    const float dy = y - c.y;
                    const float d = dl * dl + da * da + db * db + (dx * dx + dy * dy) * m2;
                    const std::size_t i = static_cast<std::size_t>(y) * W + x;
                    if (d < dist[i]) {
                        dist[i] = d;
                        rotulo[i] = static_cast<int>(k);
                    }
                }
            }
        }
        std::vector<double> soma(centros.size() * 5, 0.0);
        std::vector<long long> n(centros.size(), 0);
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                const int k = rotulo[static_cast<std::size_t>(y) * W + x];
                if (k < 0) continue;
                double* s = &soma[static_cast<std::size_t>(k) * 5];
                s[0] += L(x, y, 0);
                s[1] += L(x, y, 1);
                s[2] += L(x, y, 2);
                s[3] += x;
                s[4] += y;
                ++n[static_cast<std::size_t>(k)];
            }
        }
        for (std::size_t k = 0; k < centros.size(); ++k) {
            if (n[k] == 0) continue;
            const double* s = &soma[k * 5];
            const double q = static_cast<double>(n[k]);
            centros[k] = {static_cast<float>(s[0] / q), static_cast<float>(s[1] / q),
                          static_cast<float>(s[2] / q), static_cast<float>(s[3] / q),
                          static_cast<float>(s[4] / q)};
        }
    }

    // Conectividade: cada pedaço conexo vira um rótulo novo, e pedaço menor
    // que um quarto do tamanho esperado é absorvido pelo vizinho já rotulado.
    std::fill(out.data.get(), out.data.get() + N, 0);
    const int minimo = std::max(1, static_cast<int>(N / centros.size() / 4));
    const int vx[4] = {1, -1, 0, 0};
    const int vy[4] = {0, 0, 1, -1};
    int32_t proximo = 0;
    std::vector<int> pilha;
    std::vector<int> pedaco;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const std::size_t i0 = static_cast<std::size_t>(y) * W + x;
            if (out.data[i0] != 0) continue;
            int32_t vizinho = 0;
            for (int d = 0; d < 4; ++d) {
                const int qx = x + vx[d];
                const int qy = y + vy[d];
                if (qx >= 0 && qy >= 0 && qx < W && qy < H && out.view().at(qx, qy) != 0) {
                    vizinho = out.view().at(qx, qy);
                }
            }
            const int k = rotulo[i0];
            const int32_t novo = ++proximo;
            pedaco.clear();
            pilha.assign(1, static_cast<int>(i0));
            out.data[i0] = novo;
            while (!pilha.empty()) {
                const int i = pilha.back();
                pilha.pop_back();
                pedaco.push_back(i);
                const int px = i % W;
                const int py = i / W;
                for (int d = 0; d < 4; ++d) {
                    const int qx = px + vx[d];
                    const int qy = py + vy[d];
                    if (qx < 0 || qy < 0 || qx >= W || qy >= H) continue;
                    const std::size_t j = static_cast<std::size_t>(qy) * W + qx;
                    if (out.data[j] == 0 && rotulo[j] == k) {
                        out.data[j] = novo;
                        pilha.push_back(static_cast<int>(j));
                    }
                }
            }
            if (static_cast<int>(pedaco.size()) < minimo && vizinho != 0) {
                for (int i : pedaco) out.data[static_cast<std::size_t>(i)] = vizinho;
                --proximo;
            }
        }
    }
    if (count) *count = proximo;
    return out;
}
