#include "region_growing.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <numeric>
#include <vector>

Map<int32_t> region_grow(MapView<float> image, MapView<int32_t> seeds, const Adjacency& adj,
                         float threshold, GrowRule rule, bool keep_seed_label, int* regions) {
    const int W = image.width;
    const int H = image.height;
    Map<int32_t> out(W, H);
    std::fill(out.data.get(), out.data.get() + out.count(), 0);
    if (seeds.width != W || seeds.height != H) {
        if (regions) *regions = 0;
        return out;
    }

    struct Regiao {
        int32_t rotulo = 0;
        double soma = 0.0;
        long long n = 0;
        double referencia = 0.0;
    };
    std::vector<Regiao> reg(1);
    std::deque<std::pair<int, int>> fila;
    const auto dentro = [&](int x, int y) { return x >= 0 && y >= 0 && x < W && y < H; };

    // Primeiro separa os componentes de semente, todos de uma vez, pra que a
    // referência de cada um esteja pronta antes de qualquer crescimento.
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const int32_t s = seeds.at(x, y);
            if (s <= 0 || out.view().at(x, y) != 0) {
                continue;
            }
            const int32_t id = static_cast<int32_t>(reg.size());
            Regiao r;
            r.rotulo = s;
            std::deque<std::pair<int, int>> local{{x, y}};
            out.view().at(x, y) = id;
            while (!local.empty()) {
                const auto [px, py] = local.front();
                local.pop_front();
                fila.emplace_back(px, py);
                r.soma += image.at(px, py);
                ++r.n;
                for (const Adjacency::Offset& o : adj.offsets) {
                    const int qx = px + o.dx;
                    const int qy = py + o.dy;
                    if (dentro(qx, qy) && seeds.at(qx, qy) == s && out.view().at(qx, qy) == 0) {
                        out.view().at(qx, qy) = id;
                        local.emplace_back(qx, qy);
                    }
                }
            }
            r.referencia = r.soma / static_cast<double>(r.n);
            reg.push_back(r);
        }
    }

    while (!fila.empty()) {
        const auto [px, py] = fila.front();
        fila.pop_front();
        const int32_t id = out.view().at(px, py);
        Regiao& r = reg[static_cast<std::size_t>(id)];
        for (const Adjacency::Offset& o : adj.offsets) {
            const int qx = px + o.dx;
            const int qy = py + o.dy;
            if (!dentro(qx, qy) || out.view().at(qx, qy) != 0) {
                continue;
            }
            const double v = image.at(qx, qy);
            const double ref = rule == GrowRule::SeedMean ? r.referencia
                                                          : r.soma / static_cast<double>(r.n);
            if (std::abs(v - ref) <= threshold) {
                out.view().at(qx, qy) = id;
                r.soma += v;
                ++r.n;
                fila.emplace_back(qx, qy);
            }
        }
    }

    if (keep_seed_label) {
        for (std::size_t i = 0; i < out.count(); ++i) {
            if (out.data[i] > 0) out.data[i] = reg[static_cast<std::size_t>(out.data[i])].rotulo;
        }
    }
    if (regions) *regions = static_cast<int>(reg.size()) - 1;
    return out;
}

namespace {

struct Estat {
    long long n = 0;
    double soma = 0.0;
    double soma2 = 0.0;

    double media() const { return n ? soma / static_cast<double>(n) : 0.0; }
    double desvio() const {
        if (n == 0) return 0.0;
        const double m = media();
        return std::sqrt(std::max(0.0, soma2 / static_cast<double>(n) - m * m));
    }
    Estat operator+(const Estat& o) const { return {n + o.n, soma + o.soma, soma2 + o.soma2}; }
};

int raiz(std::vector<int>& pai, int i) {
    while (pai[static_cast<std::size_t>(i)] != i) {
        pai[static_cast<std::size_t>(i)] = pai[static_cast<std::size_t>(pai[static_cast<std::size_t>(i)])];
        i = pai[static_cast<std::size_t>(i)];
    }
    return i;
}

}  // namespace

Map<int32_t> split_merge(MapView<float> image, float max_sigma, int min_size, int* leaves,
                         int* regions) {
    const int W = image.width;
    const int H = image.height;
    Map<int32_t> folha(W, H);
    min_size = std::max(1, min_size);

    // Tabelas integrais pra que a estatística de qualquer bloco saia em O(1).
    const int iw = W + 1;
    std::vector<double> s1(static_cast<std::size_t>(iw) * (H + 1), 0.0);
    std::vector<double> s2(s1.size(), 0.0);
    for (int y = 0; y < H; ++y) {
        double l1 = 0.0;
        double l2 = 0.0;
        for (int x = 0; x < W; ++x) {
            const double v = image.at(x, y);
            l1 += v;
            l2 += v * v;
            s1[static_cast<std::size_t>(y + 1) * iw + x + 1] = s1[static_cast<std::size_t>(y) * iw + x + 1] + l1;
            s2[static_cast<std::size_t>(y + 1) * iw + x + 1] = s2[static_cast<std::size_t>(y) * iw + x + 1] + l2;
        }
    }
    const auto bloco = [&](int x0, int y0, int w, int h) {
        const auto soma = [&](const std::vector<double>& s) {
            return s[static_cast<std::size_t>(y0 + h) * iw + x0 + w] - s[static_cast<std::size_t>(y0) * iw + x0 + w]
                   - s[static_cast<std::size_t>(y0 + h) * iw + x0] + s[static_cast<std::size_t>(y0) * iw + x0];
        };
        return Estat{static_cast<long long>(w) * h, soma(s1), soma(s2)};
    };

    std::vector<Estat> stats;
    struct Bloco { int x, y, w, h; };
    std::vector<Bloco> pilha{{0, 0, W, H}};
    while (!pilha.empty()) {
        const Bloco b = pilha.back();
        pilha.pop_back();
        const Estat e = bloco(b.x, b.y, b.w, b.h);
        const bool divide = e.desvio() > max_sigma && b.w > min_size && b.h > min_size;
        if (divide) {
            const int mw = b.w / 2;
            const int mh = b.h / 2;
            pilha.push_back({b.x, b.y, mw, mh});
            pilha.push_back({b.x + mw, b.y, b.w - mw, mh});
            pilha.push_back({b.x, b.y + mh, mw, b.h - mh});
            pilha.push_back({b.x + mw, b.y + mh, b.w - mw, b.h - mh});
            continue;
        }
        const int32_t id = static_cast<int32_t>(stats.size());
        stats.push_back(e);
        for (int y = b.y; y < b.y + b.h; ++y) {
            for (int x = b.x; x < b.x + b.w; ++x) folha.view().at(x, y) = id;
        }
    }

    // Pares de folhas vizinhas em quatro, sem repetição.
    std::vector<std::pair<int, int>> pares;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const int a = folha.view().at(x, y);
            if (x + 1 < W && folha.view().at(x + 1, y) != a) pares.emplace_back(std::min(a, folha.view().at(x + 1, y)), std::max(a, folha.view().at(x + 1, y)));
            if (y + 1 < H && folha.view().at(x, y + 1) != a) pares.emplace_back(std::min(a, folha.view().at(x, y + 1)), std::max(a, folha.view().at(x, y + 1)));
        }
    }
    std::sort(pares.begin(), pares.end());
    pares.erase(std::unique(pares.begin(), pares.end()), pares.end());

    std::vector<int> pai(stats.size());
    std::iota(pai.begin(), pai.end(), 0);
    std::vector<Estat> uniao = stats;

    // Repete até nenhum par juntar, sempre pelo par de média mais próxima.
    bool mudou = true;
    while (mudou) {
        mudou = false;
        std::vector<std::pair<double, std::pair<int, int>>> fila;
        for (const auto& [a, b] : pares) {
            const int ra = raiz(pai, a);
            const int rb = raiz(pai, b);
            if (ra != rb) fila.push_back({std::abs(uniao[ra].media() - uniao[rb].media()), {ra, rb}});
        }
        std::sort(fila.begin(), fila.end());
        for (const auto& item : fila) {
            const int ra = raiz(pai, item.second.first);
            const int rb = raiz(pai, item.second.second);
            if (ra == rb) continue;
            const Estat junto = uniao[ra] + uniao[rb];
            if (junto.desvio() <= max_sigma) {
                pai[rb] = ra;
                uniao[ra] = junto;
                mudou = true;
            }
        }
    }

    std::vector<int32_t> novo(stats.size(), 0);
    int32_t proximo = 0;
    Map<int32_t> out(W, H);
    for (std::size_t i = 0; i < out.count(); ++i) {
        const int r = raiz(pai, folha.data[i]);
        if (novo[static_cast<std::size_t>(r)] == 0) novo[static_cast<std::size_t>(r)] = ++proximo;
        out.data[i] = novo[static_cast<std::size_t>(r)];
    }
    if (leaves) *leaves = static_cast<int>(stats.size());
    if (regions) *regions = proximo;
    return out;
}
