#include "graph_segment.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <limits>
#include <numeric>
#include <vector>

#include "color.h"

namespace {

void borra(std::vector<float>& canal, int W, int H, float sigma) {
    if (sigma <= 0.0f) return;
    const int r = std::max(1, static_cast<int>(std::ceil(sigma * 4.0f)));
    std::vector<float> k(static_cast<std::size_t>(2 * r + 1));
    float soma = 0.0f;
    for (int i = -r; i <= r; ++i) {
        k[static_cast<std::size_t>(i + r)] = std::exp(-0.5f * i * i / (sigma * sigma));
        soma += k[static_cast<std::size_t>(i + r)];
    }
    for (float& v : k) v /= soma;
    std::vector<float> t(canal.size());
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            float a = 0.0f;
            for (int i = -r; i <= r; ++i) {
                const int xx = std::clamp(x + i, 0, W - 1);
                a += k[static_cast<std::size_t>(i + r)] * canal[static_cast<std::size_t>(y) * W + xx];
            }
            t[static_cast<std::size_t>(y) * W + x] = a;
        }
    }
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            float a = 0.0f;
            for (int i = -r; i <= r; ++i) {
                const int yy = std::clamp(y + i, 0, H - 1);
                a += k[static_cast<std::size_t>(i + r)] * t[static_cast<std::size_t>(yy) * W + x];
            }
            canal[static_cast<std::size_t>(y) * W + x] = a;
        }
    }
}

struct Conjuntos {
    std::vector<int> pai, tamanho;
    std::vector<float> interno;
    explicit Conjuntos(int n) : pai(static_cast<std::size_t>(n)), tamanho(static_cast<std::size_t>(n), 1),
                                interno(static_cast<std::size_t>(n), 0.0f) {
        std::iota(pai.begin(), pai.end(), 0);
    }
    int achar(int a) {
        while (pai[static_cast<std::size_t>(a)] != a) {
            pai[static_cast<std::size_t>(a)] = pai[static_cast<std::size_t>(pai[static_cast<std::size_t>(a)])];
            a = pai[static_cast<std::size_t>(a)];
        }
        return a;
    }
    int juntar(int a, int b, float w) {
        if (tamanho[static_cast<std::size_t>(a)] < tamanho[static_cast<std::size_t>(b)]) std::swap(a, b);
        pai[static_cast<std::size_t>(b)] = a;
        tamanho[static_cast<std::size_t>(a)] += tamanho[static_cast<std::size_t>(b)];
        interno[static_cast<std::size_t>(a)] = w;
        return a;
    }
};

}  // namespace

Map<int32_t> felzenszwalb(ImageView image, float sigma, float k, int min_size, int* count) {
    const int W = image.width;
    const int H = image.height;
    const std::size_t n = static_cast<std::size_t>(W) * H;
    std::vector<float> canal[3];
    for (int c = 0; c < 3; ++c) {
        canal[c].resize(n);
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                canal[c][static_cast<std::size_t>(y) * W + x] =
                    255.0f * linear_to_srgb(std::clamp(image.at(x, y)[c], 0.0f, 1.0f));
            }
        }
        borra(canal[c], W, H, sigma);
    }

    struct Aresta {
        float w;
        int a, b;
    };
    std::vector<Aresta> arestas;
    arestas.reserve(n * 4);
    const int dx[] = {1, 0, 1, 1};
    const int dy[] = {0, 1, 1, -1};
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const int p = y * W + x;
            for (int d = 0; d < 4; ++d) {
                const int qx = x + dx[d];
                const int qy = y + dy[d];
                if (qx < 0 || qy < 0 || qx >= W || qy >= H) continue;
                const int q = qy * W + qx;
                float s = 0.0f;
                for (int c = 0; c < 3; ++c) {
                    const float t = canal[c][static_cast<std::size_t>(p)] - canal[c][static_cast<std::size_t>(q)];
                    s += t * t;
                }
                arestas.push_back({std::sqrt(s), p, q});
            }
        }
    }
    std::sort(arestas.begin(), arestas.end(), [](const Aresta& a, const Aresta& b) { return a.w < b.w; });

    Conjuntos u(static_cast<int>(n));
    // Limiar de cada região: variação interna mais k / tamanho. Região de um
    // pixel começa só com o k.
    std::vector<float> limiar(n, k);
    for (const Aresta& e : arestas) {
        const int a = u.achar(e.a);
        const int b = u.achar(e.b);
        if (a == b) continue;
        if (e.w <= limiar[static_cast<std::size_t>(a)] && e.w <= limiar[static_cast<std::size_t>(b)]) {
            const int r = u.juntar(a, b, e.w);
            limiar[static_cast<std::size_t>(r)] = e.w + k / u.tamanho[static_cast<std::size_t>(r)];
        }
    }
    for (const Aresta& e : arestas) {
        const int a = u.achar(e.a);
        const int b = u.achar(e.b);
        if (a != b && (u.tamanho[static_cast<std::size_t>(a)] < min_size
                       || u.tamanho[static_cast<std::size_t>(b)] < min_size)) {
            u.juntar(a, b, e.w);
        }
    }

    Map<int32_t> out(W, H);
    std::vector<int32_t> rotulo(n, 0);
    int32_t proximo = 0;
    for (std::size_t p = 0; p < n; ++p) {
        const int r = u.achar(static_cast<int>(p));
        if (rotulo[static_cast<std::size_t>(r)] == 0) rotulo[static_cast<std::size_t>(r)] = ++proximo;
        out.data[p] = rotulo[static_cast<std::size_t>(r)];
    }
    if (count) *count = proximo;
    return out;
}

long long boykov_kolmogorov(const MaxFlowGraph& g, std::vector<unsigned char>& source_side) {
    constexpr int kNenhum = -1;
    constexpr int kTerminal = -2;
    constexpr int kOrfao = -3;
    constexpr int kInfinito = std::numeric_limits<int>::max();
    const int N = g.nodes;
    const int E = static_cast<int>(g.from.size());

    // Arco 2e vai de from pra to, 2e + 1 é a irmã. Lista de saída por nó.
    std::vector<int> cabeca(static_cast<std::size_t>(2 * E));
    std::vector<int> proximo_arco(static_cast<std::size_t>(2 * E));
    std::vector<int32_t> residual(static_cast<std::size_t>(2 * E));
    std::vector<int> primeiro(static_cast<std::size_t>(N), -1);
    for (int e = 0; e < E; ++e) {
        const int a = 2 * e;
        const int b = 2 * e + 1;
        cabeca[static_cast<std::size_t>(a)] = g.to[static_cast<std::size_t>(e)];
        cabeca[static_cast<std::size_t>(b)] = g.from[static_cast<std::size_t>(e)];
        residual[static_cast<std::size_t>(a)] = g.cap_forward[static_cast<std::size_t>(e)];
        residual[static_cast<std::size_t>(b)] = g.cap_backward[static_cast<std::size_t>(e)];
        proximo_arco[static_cast<std::size_t>(a)] = primeiro[static_cast<std::size_t>(g.from[static_cast<std::size_t>(e)])];
        primeiro[static_cast<std::size_t>(g.from[static_cast<std::size_t>(e)])] = a;
        proximo_arco[static_cast<std::size_t>(b)] = primeiro[static_cast<std::size_t>(g.to[static_cast<std::size_t>(e)])];
        primeiro[static_cast<std::size_t>(g.to[static_cast<std::size_t>(e)])] = b;
    }
    const auto irma = [](int a) { return a ^ 1; };

    // tr > 0 é o que ainda sai da fonte, tr < 0 o que ainda vai pro sumidouro.
    // O que os dois terminais têm em comum já passa direto e conta como fluxo.
    long long fluxo = 0;
    std::vector<long long> tr(static_cast<std::size_t>(N));
    for (int i = 0; i < N; ++i) {
        const long long s = g.source_cap[static_cast<std::size_t>(i)];
        const long long t = g.sink_cap[static_cast<std::size_t>(i)];
        fluxo += std::min(s, t);
        tr[static_cast<std::size_t>(i)] = s - t;
    }

    std::vector<int> pai(static_cast<std::size_t>(N), kNenhum);
    std::vector<unsigned char> sumidouro(static_cast<std::size_t>(N), 0);
    std::vector<int> marca(static_cast<std::size_t>(N), 0);
    std::vector<int> dist(static_cast<std::size_t>(N), 0);
    std::vector<unsigned char> na_fila(static_cast<std::size_t>(N), 0);
    std::deque<int> ativos;
    std::deque<int> orfaos;
    const auto ativar = [&](int i) {
        if (!na_fila[static_cast<std::size_t>(i)]) {
            na_fila[static_cast<std::size_t>(i)] = 1;
            ativos.push_back(i);
        }
    };
    for (int i = 0; i < N; ++i) {
        if (tr[static_cast<std::size_t>(i)] != 0) {
            sumidouro[static_cast<std::size_t>(i)] = tr[static_cast<std::size_t>(i)] < 0;
            pai[static_cast<std::size_t>(i)] = kTerminal;
            dist[static_cast<std::size_t>(i)] = 1;
            ativar(i);
        }
    }

    int tempo = 0;
    int atual = -1;
    for (;;) {
        int i = atual;
        if (i >= 0 && pai[static_cast<std::size_t>(i)] == kNenhum) i = -1;
        if (i < 0) {
            while (!ativos.empty()) {
                const int c = ativos.front();
                ativos.pop_front();
                na_fila[static_cast<std::size_t>(c)] = 0;
                if (pai[static_cast<std::size_t>(c)] != kNenhum) {
                    i = c;
                    break;
                }
            }
            if (i < 0) break;
        }

        // Crescimento: acha um arco que liga a árvore da fonte à do sumidouro,
        // orientado da fonte pro sumidouro.
        int meio = -1;
        const std::size_t si = static_cast<std::size_t>(i);
        if (!sumidouro[si]) {
            for (int a = primeiro[si]; a >= 0; a = proximo_arco[static_cast<std::size_t>(a)]) {
                if (residual[static_cast<std::size_t>(a)] == 0) continue;
                const int j = cabeca[static_cast<std::size_t>(a)];
                const std::size_t sj = static_cast<std::size_t>(j);
                if (pai[sj] == kNenhum) {
                    sumidouro[sj] = 0;
                    pai[sj] = irma(a);
                    marca[sj] = marca[si];
                    dist[sj] = dist[si] + 1;
                    ativar(j);
                } else if (sumidouro[sj]) {
                    meio = a;
                    break;
                } else if (marca[sj] <= marca[si] && dist[sj] > dist[si]) {
                    pai[sj] = irma(a);
                    marca[sj] = marca[si];
                    dist[sj] = dist[si] + 1;
                }
            }
        } else {
            for (int a = primeiro[si]; a >= 0; a = proximo_arco[static_cast<std::size_t>(a)]) {
                if (residual[static_cast<std::size_t>(irma(a))] == 0) continue;
                const int j = cabeca[static_cast<std::size_t>(a)];
                const std::size_t sj = static_cast<std::size_t>(j);
                if (pai[sj] == kNenhum) {
                    sumidouro[sj] = 1;
                    pai[sj] = irma(a);
                    marca[sj] = marca[si];
                    dist[sj] = dist[si] + 1;
                    ativar(j);
                } else if (!sumidouro[sj]) {
                    meio = irma(a);
                    break;
                } else if (marca[sj] <= marca[si] && dist[sj] > dist[si]) {
                    pai[sj] = irma(a);
                    marca[sj] = marca[si];
                    dist[sj] = dist[si] + 1;
                }
            }
        }

        ++tempo;
        if (meio < 0) {
            atual = -1;
            continue;
        }
        // O mesmo nó pode ter mais caminho; volta nele antes de pegar outro.
        atual = i;

        // Aumento pelo caminho fonte -> meio -> sumidouro.
        long long gargalo = residual[static_cast<std::size_t>(meio)];
        int k = cabeca[static_cast<std::size_t>(irma(meio))];
        for (;;) {
            const int a = pai[static_cast<std::size_t>(k)];
            if (a == kTerminal) break;
            gargalo = std::min<long long>(gargalo, residual[static_cast<std::size_t>(irma(a))]);
            k = cabeca[static_cast<std::size_t>(a)];
        }
        gargalo = std::min(gargalo, tr[static_cast<std::size_t>(k)]);
        k = cabeca[static_cast<std::size_t>(meio)];
        for (;;) {
            const int a = pai[static_cast<std::size_t>(k)];
            if (a == kTerminal) break;
            gargalo = std::min<long long>(gargalo, residual[static_cast<std::size_t>(a)]);
            k = cabeca[static_cast<std::size_t>(a)];
        }
        gargalo = std::min(gargalo, -tr[static_cast<std::size_t>(k)]);

        const int32_t b = static_cast<int32_t>(gargalo);
        residual[static_cast<std::size_t>(irma(meio))] += b;
        residual[static_cast<std::size_t>(meio)] -= b;
        const auto orfao = [&](int n) {
            pai[static_cast<std::size_t>(n)] = kOrfao;
            orfaos.push_front(n);
        };
        k = cabeca[static_cast<std::size_t>(irma(meio))];
        for (;;) {
            const int a = pai[static_cast<std::size_t>(k)];
            if (a == kTerminal) break;
            residual[static_cast<std::size_t>(a)] += b;
            residual[static_cast<std::size_t>(irma(a))] -= b;
            const int prox = cabeca[static_cast<std::size_t>(a)];
            if (residual[static_cast<std::size_t>(irma(a))] == 0) orfao(k);
            k = prox;
        }
        tr[static_cast<std::size_t>(k)] -= b;
        if (tr[static_cast<std::size_t>(k)] == 0) orfao(k);
        k = cabeca[static_cast<std::size_t>(meio)];
        for (;;) {
            const int a = pai[static_cast<std::size_t>(k)];
            if (a == kTerminal) break;
            residual[static_cast<std::size_t>(irma(a))] += b;
            residual[static_cast<std::size_t>(a)] -= b;
            const int prox = cabeca[static_cast<std::size_t>(a)];
            if (residual[static_cast<std::size_t>(a)] == 0) orfao(k);
            k = prox;
        }
        tr[static_cast<std::size_t>(k)] += b;
        if (tr[static_cast<std::size_t>(k)] == 0) orfao(k);
        fluxo += b;

        // Adoção: cada órfão procura um pai na mesma árvore cujo caminho ainda
        // chegue no terminal. As marcas de tempo e distância evitam subir até
        // a raiz de novo por quem já foi conferido nessa rodada.
        while (!orfaos.empty()) {
            const int o = orfaos.front();
            orfaos.pop_front();
            const std::size_t so = static_cast<std::size_t>(o);
            const bool lado_t = sumidouro[so];
            int melhor = -1;
            int d_min = kInfinito;
            for (int a0 = primeiro[so]; a0 >= 0; a0 = proximo_arco[static_cast<std::size_t>(a0)]) {
                const int32_t cap = lado_t ? residual[static_cast<std::size_t>(a0)]
                                           : residual[static_cast<std::size_t>(irma(a0))];
                if (cap == 0) continue;
                int j = cabeca[static_cast<std::size_t>(a0)];
                if (sumidouro[static_cast<std::size_t>(j)] != lado_t || pai[static_cast<std::size_t>(j)] == kNenhum) continue;
                int d = 0;
                for (;;) {
                    const std::size_t sj = static_cast<std::size_t>(j);
                    if (marca[sj] == tempo) {
                        d += dist[sj];
                        break;
                    }
                    const int a = pai[sj];
                    ++d;
                    if (a == kTerminal) {
                        marca[sj] = tempo;
                        dist[sj] = 1;
                        break;
                    }
                    if (a == kOrfao) {
                        d = kInfinito;
                        break;
                    }
                    j = cabeca[static_cast<std::size_t>(a)];
                }
                if (d < kInfinito) {
                    if (d < d_min) {
                        melhor = a0;
                        d_min = d;
                    }
                    for (j = cabeca[static_cast<std::size_t>(a0)]; marca[static_cast<std::size_t>(j)] != tempo;
                         j = cabeca[static_cast<std::size_t>(pai[static_cast<std::size_t>(j)])]) {
                        marca[static_cast<std::size_t>(j)] = tempo;
                        dist[static_cast<std::size_t>(j)] = d--;
                    }
                }
            }
            if (melhor >= 0) {
                pai[so] = melhor;
                marca[so] = tempo;
                dist[so] = d_min + 1;
                continue;
            }
            pai[so] = kNenhum;
            for (int a0 = primeiro[so]; a0 >= 0; a0 = proximo_arco[static_cast<std::size_t>(a0)]) {
                const int j = cabeca[static_cast<std::size_t>(a0)];
                const std::size_t sj = static_cast<std::size_t>(j);
                if (sumidouro[sj] != lado_t || pai[sj] == kNenhum) continue;
                const int32_t cap = lado_t ? residual[static_cast<std::size_t>(a0)]
                                           : residual[static_cast<std::size_t>(irma(a0))];
                if (cap > 0) ativar(j);
                const int a = pai[sj];
                if (a != kTerminal && a != kOrfao && cabeca[static_cast<std::size_t>(a)] == o) {
                    pai[sj] = kOrfao;
                    orfaos.push_back(j);
                }
            }
        }
    }

    // Quem não ficou em árvore nenhuma vai pro lado da fonte, como no código
    // do Kolmogorov: o corte continua mínimo dos dois jeitos.
    source_side.assign(static_cast<std::size_t>(N), 1);
    for (int i = 0; i < N; ++i) {
        if (pai[static_cast<std::size_t>(i)] != kNenhum && sumidouro[static_cast<std::size_t>(i)]) {
            source_side[static_cast<std::size_t>(i)] = 0;
        }
    }
    return fluxo;
}

Map<int32_t> graph_cut(MapView<float> image, MapView<int32_t> seeds, const Adjacency& adjacency,
                       float sigma, float lambda, GraphCutStats* stats) {
    const int W = image.width;
    const int H = image.height;
    const int N = W * H;
    constexpr float kEscala = 1000.0f;
    sigma = std::max(sigma, 1e-4f);

    MaxFlowGraph g;
    g.nodes = N;
    g.source_cap.assign(static_cast<std::size_t>(N), 0);
    g.sink_cap.assign(static_cast<std::size_t>(N), 0);
    std::vector<long long> soma_n(static_cast<std::size_t>(N), 0);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            for (const Adjacency::Offset& o : adjacency.offsets) {
                // Cada par uma vez só: metade dos deslocamentos.
                if (o.dy < 0 || (o.dy == 0 && o.dx <= 0)) continue;
                const int qx = x + o.dx;
                const int qy = y + o.dy;
                if (qx < 0 || qy < 0 || qx >= W || qy >= H) continue;
                const float d = image.at(x, y) - image.at(qx, qy);
                const float b = std::exp(-d * d / (2.0f * sigma * sigma))
                                / std::sqrt(static_cast<float>(o.dx * o.dx + o.dy * o.dy));
                const int32_t c = static_cast<int32_t>(std::lround(b * kEscala));
                const int p = y * W + x;
                const int q = qy * W + qx;
                g.from.push_back(p);
                g.to.push_back(q);
                g.cap_forward.push_back(c);
                g.cap_backward.push_back(c);
                soma_n[static_cast<std::size_t>(p)] += c;
                soma_n[static_cast<std::size_t>(q)] += c;
            }
        }
    }

    // Termo regional pelos histogramas das sementes, em 64 faixas.
    constexpr int kFaixas = 64;
    float lo = image.at(0, 0);
    float hi = lo;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            lo = std::min(lo, image.at(x, y));
            hi = std::max(hi, image.at(x, y));
        }
    }
    const auto faixa = [&](float v) {
        if (hi <= lo) return 0;
        return std::clamp(static_cast<int>((v - lo) / (hi - lo) * kFaixas), 0, kFaixas - 1);
    };
    double hist[2][kFaixas] = {};
    double total[2] = {};
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const int32_t s = seeds.at(x, y);
            if (s <= 0) continue;
            const int lado = s == 1 ? 0 : 1;
            hist[lado][faixa(image.at(x, y))] += 1.0;
            total[lado] += 1.0;
        }
    }

    long long maior = 0;
    for (long long v : soma_n) maior = std::max(maior, v);
    const int32_t K = static_cast<int32_t>(std::min<long long>(maior + 1, std::numeric_limits<int32_t>::max() / 4));
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const int p = y * W + x;
            const int32_t s = seeds.at(x, y);
            if (s == 1) {
                g.source_cap[static_cast<std::size_t>(p)] = K;
            } else if (s > 1) {
                g.sink_cap[static_cast<std::size_t>(p)] = K;
            } else if (lambda > 0.0f && total[0] > 0.0 && total[1] > 0.0) {
                const int f = faixa(image.at(x, y));
                // Laplace no histograma, pra faixa sem semente não virar -ln 0.
                const double po = (hist[0][f] + 1.0) / (total[0] + kFaixas);
                const double pb = (hist[1][f] + 1.0) / (total[1] + kFaixas);
                // Ligação com a fonte paga o custo de ser fundo, e vice-versa.
                g.source_cap[static_cast<std::size_t>(p)] = static_cast<int32_t>(std::lround(lambda * kEscala * -std::log(pb)));
                g.sink_cap[static_cast<std::size_t>(p)] = static_cast<int32_t>(std::lround(lambda * kEscala * -std::log(po)));
            }
        }
    }

    std::vector<unsigned char> fonte;
    const long long fluxo = boykov_kolmogorov(g, fonte);

    Map<int32_t> out(W, H);
    long long objeto = 0;
    for (int p = 0; p < N; ++p) {
        out.data[p] = fonte[static_cast<std::size_t>(p)] ? 1 : 2;
        objeto += fonte[static_cast<std::size_t>(p)];
    }
    if (stats) {
        long long corte = 0;
        for (std::size_t e = 0; e < g.from.size(); ++e) {
            const bool a = fonte[static_cast<std::size_t>(g.from[e])];
            const bool b = fonte[static_cast<std::size_t>(g.to[e])];
            if (a && !b) corte += g.cap_forward[e];
            if (b && !a) corte += g.cap_backward[e];
        }
        for (int p = 0; p < N; ++p) {
            corte += fonte[static_cast<std::size_t>(p)] ? g.sink_cap[static_cast<std::size_t>(p)]
                                                         : g.source_cap[static_cast<std::size_t>(p)];
        }
        stats->flow = fluxo;
        stats->cut = corte;
        stats->object = objeto;
    }
    return out;
}
