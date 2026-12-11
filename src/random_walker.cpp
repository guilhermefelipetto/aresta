#include "random_walker.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include <Eigen/SparseCholesky>
#include <Eigen/SparseCore>

RandomWalkerResult random_walker(MapView<float> image, MapView<int32_t> seeds,
                                 const Adjacency& adjacency, float beta) {
    RandomWalkerResult r;
    const int W = image.width;
    const int H = image.height;
    const int N = W * H;

    // Rótulos presentes, compactados em 0..K-1.
    std::vector<int32_t> rotulos;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const int32_t s = seeds.at(x, y);
            if (s > 0 && std::find(rotulos.begin(), rotulos.end(), s) == rotulos.end()) {
                rotulos.push_back(s);
            }
        }
    }
    std::sort(rotulos.begin(), rotulos.end());
    const int K = static_cast<int>(rotulos.size());
    r.labels = K;
    if (K < 2) {
        r.error = "precisa de sementes de pelo menos dois rótulos";
        return r;
    }

    // Índice de cada pixel sem semente no sistema, -1 pra semente.
    std::vector<int> indice(static_cast<std::size_t>(N), -1);
    std::vector<int> qual(static_cast<std::size_t>(N), -1);
    int U = 0;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const int p = y * W + x;
            const int32_t s = seeds.at(x, y);
            if (s > 0) {
                qual[static_cast<std::size_t>(p)] = static_cast<int>(
                    std::lower_bound(rotulos.begin(), rotulos.end(), s) - rotulos.begin());
            } else {
                indice[static_cast<std::size_t>(p)] = U++;
            }
        }
    }

    struct Arco {
        int p, q;
        double d2;
    };
    std::vector<Arco> arcos;
    double maior = 0.0;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            for (const Adjacency::Offset& o : adjacency.offsets) {
                if (o.dy < 0 || (o.dy == 0 && o.dx <= 0)) continue;
                const int qx = x + o.dx;
                const int qy = y + o.dy;
                if (qx < 0 || qy < 0 || qx >= W || qy >= H) continue;
                const double d = static_cast<double>(image.at(x, y)) - image.at(qx, qy);
                arcos.push_back({y * W + x, qy * W + qx, d * d});
                maior = std::max(maior, d * d);
            }
        }
    }

    // O épsilon segura o grafo conexo numericamente: com beta alto, arco
    // atravessando borda forte daria peso zero na prática e a matriz ficaria
    // singular em quem fica ilhado.
    constexpr double kEpsilon = 1e-6;
    std::vector<Eigen::Triplet<double>> t;
    t.reserve(arcos.size() * 4);
    std::vector<double> grau(static_cast<std::size_t>(U), 0.0);
    Eigen::MatrixXd b = Eigen::MatrixXd::Zero(U, K);
    for (const Arco& a : arcos) {
        const double w = std::exp(-beta * (maior > 0.0 ? a.d2 / maior : 0.0)) + kEpsilon;
        const int ip = indice[static_cast<std::size_t>(a.p)];
        const int iq = indice[static_cast<std::size_t>(a.q)];
        if (ip >= 0) grau[static_cast<std::size_t>(ip)] += w;
        if (iq >= 0) grau[static_cast<std::size_t>(iq)] += w;
        if (ip >= 0 && iq >= 0) {
            t.emplace_back(ip, iq, -w);
            t.emplace_back(iq, ip, -w);
        } else if (ip >= 0) {
            b(ip, qual[static_cast<std::size_t>(a.q)]) += w;
        } else if (iq >= 0) {
            b(iq, qual[static_cast<std::size_t>(a.p)]) += w;
        }
    }
    for (int i = 0; i < U; ++i) t.emplace_back(i, i, grau[static_cast<std::size_t>(i)]);

    Eigen::MatrixXd x;
    if (U > 0) {
        Eigen::SparseMatrix<double> L(U, U);
        L.setFromTriplets(t.begin(), t.end());
        Eigen::SimplicialLDLT<Eigen::SparseMatrix<double>> solver(L);
        if (solver.info() != Eigen::Success) {
            r.error = "a fatoração falhou: tem região sem semente nenhuma ligada a ela?";
            return r;
        }
        x = solver.solve(b);
    }

    r.label = Map<int32_t>(W, H);
    r.probability = Map<float>(W, H);
    const int objeto = rotulos[0] == 1 ? 0 : -1;
    for (int p = 0; p < N; ++p) {
        const int i = indice[static_cast<std::size_t>(p)];
        if (i < 0) {
            const int k = qual[static_cast<std::size_t>(p)];
            r.label.data[p] = rotulos[static_cast<std::size_t>(k)];
            r.probability.data[p] = k == objeto ? 1.0f : 0.0f;
            continue;
        }
        int melhor = 0;
        for (int k = 1; k < K; ++k) {
            if (x(i, k) > x(i, melhor)) melhor = k;
        }
        r.label.data[p] = rotulos[static_cast<std::size_t>(melhor)];
        r.probability.data[p] = objeto >= 0 ? static_cast<float>(x(i, objeto)) : 0.0f;
    }
    return r;
}
