#include "glip_bridge.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <random>
#include <string>

#include "graph_algorithms.h"
#include "ift.h"
#include "morphology.h"

// Por último: a glip define macros como NIL, GRAY, MAX e PI, que não podem
// vazar pros nossos cabeçalhos.
#include <glip.h>

namespace {

using glip::AdjRel::sAdjRel;
using glip::Image32::sImage32;

sImage32* para_glip(int width, int height, const std::vector<int32_t>& v) {
    sImage32* img = glip::Image32::Create(width, height);
    std::copy(v.begin(), v.end(), img->data);
    return img;
}

// Os mesmos deslocamentos e na mesma ordem dos nossos: a ordem dos vizinhos
// decide o desempate FIFO, e o Circular da glip arredonda o raio de outro
// jeito em alguns valores.
sAdjRel* adjacencia_glip(const Adjacency& adjacency) {
    sAdjRel* A = glip::AdjRel::Create(static_cast<int>(adjacency.offsets.size()) + 1);
    A->dx[0] = 0;
    A->dy[0] = 0;
    for (std::size_t i = 0; i < adjacency.offsets.size(); ++i) {
        A->dx[i + 1] = adjacency.offsets[i].dx;
        A->dy[i + 1] = adjacency.offsets[i].dy;
    }
    return A;
}

}  // namespace

Map<int32_t> glip_oift(int width, int height, const std::vector<int32_t>& weight,
                       const std::vector<int32_t>& intensity, float percent,
                       MapView<int32_t> seeds, const Adjacency& adjacency) {
    percent = std::clamp(percent, -100.0f, 100.0f);
    sImage32* W = para_glip(width, height, weight);
    sImage32* img = para_glip(width, height, intensity);
    sImage32* label = glip::Image32::Create(width, height);
    sAdjRel* A = adjacencia_glip(adjacency);

    // Na glip o objeto é rótulo positivo, o fundo é zero ou negativo e NIL é
    // sem semente. O fundo vai negativo, -L, pra o rótulo de cada árvore de
    // fundo voltar inteiro; -1 seria NIL, mas aqui o fundo começa no 2.
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const int32_t s = seeds.at(x, y);
            label->data[y * width + x] = s <= 0 ? NIL : (s == 1 ? 1 : -s);
        }
    }
    glip::ift::OIFT(W, A, img, percent, nullptr, label);

    Map<int32_t> out(width, height);
    for (int i = 0; i < width * height; ++i) {
        const int v = label->data[i];
        out.data[i] = v == NIL ? 0 : (v > 0 ? v : -v);
    }
    glip::Image32::Destroy(&W);
    glip::Image32::Destroy(&img);
    glip::Image32::Destroy(&label);
    glip::AdjRel::Destroy(&A);
    return out;
}

namespace {

// Rótulo, custo e predecessor vêm da glip; a raiz ela não guarda, então sai
// subindo pelo predecessor.
Forest rodar_ift_glip(glip::ImageGraph::sImageGraph* g, PathFunction function,
                      MapView<int32_t> seeds) {
    const int width = g->ncols;
    const int height = g->nrows;
    const int n = width * height;
    sImage32* label = glip::Image32::Create(width, height);
    sImage32* cost = glip::Image32::Create(width, height);
    sImage32* pred = glip::Image32::Create(width, height);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const int32_t s = seeds.at(x, y);
            label->data[y * width + x] = s > 0 ? s : NIL;
        }
    }
    if (function == PathFunction::Fsum) {
        glip::ift::IFT_fsum(g, nullptr, label, cost, pred);
    } else {
        glip::ift::IFT_fmax(g, nullptr, label, cost, pred);
    }

    Forest f = empty_forest(width, height);
    for (int i = 0; i < n; ++i) {
        f.label.data[i] = label->data[i] == NIL ? 0 : label->data[i];
        f.cost.data[i] = cost->data[i];
        f.pred.data[i] = pred->data[i] == NIL ? -1 : pred->data[i];
        f.conquered += cost->data[i] != INT_MAX;
    }
    std::vector<int> caminho;
    for (int p = 0; p < n; ++p) {
        if (f.cost.data[p] == kInfiniteCost || f.root.data[p] >= 0) continue;
        int r = p;
        while (f.root.data[r] < 0 && f.pred.data[r] >= 0) {
            caminho.push_back(r);
            r = f.pred.data[r];
        }
        const int raiz = f.root.data[r] >= 0 ? f.root.data[r] : r;
        f.root.data[r] = raiz;
        for (int q : caminho) f.root.data[q] = raiz;
        caminho.clear();
    }
    glip::Image32::Destroy(&label);
    glip::Image32::Destroy(&cost);
    glip::Image32::Destroy(&pred);
    return f;
}

}  // namespace

Forest glip_ift(const std::vector<int32_t>& level, int width, int height, const ImageCost& c,
                MapView<int32_t> seeds, const Adjacency& adjacency) {
    const int levels = std::clamp(c.levels, 2, 65536);
    const int base = std::max(0, c.base);
    // O Destroy do grafo libera a adjacência junto.
    glip::ImageGraph::sImageGraph* g =
        glip::ImageGraph::Create(width, height, adjacencia_glip(adjacency));
    g->Wmax = max_arc_weight(c.arc, levels, base);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const int p = y * width + x;
            for (std::size_t i = 0; i < adjacency.offsets.size(); ++i) {
                const int qx = x + adjacency.offsets[i].dx;
                const int qy = y + adjacency.offsets[i].dy;
                if (qx < 0 || qy < 0 || qx >= width || qy >= height) continue;
                g->n_link[p][i + 1] = arc_weight(level, c.arc, base, p, qy * width + qx);
            }
        }
    }
    Forest f = rodar_ift_glip(g, c.function, seeds);
    glip::ImageGraph::Destroy(&g);
    return f;
}

void glip_graph_ift(const Graph& graph, const std::vector<int32_t>& seeds, PathFunction function,
                    std::vector<int32_t>* label, std::vector<int32_t>* cost) {
    const int n = static_cast<int>(graph.vertices.size());
    const bool orientada = function == PathFunction::Oift;
    std::vector<int> rotulo(static_cast<std::size_t>(n));
    for (int p = 0; p < n; ++p) {
        const int32_t s = seeds[static_cast<std::size_t>(p)];
        // Na OIFT em grafo a glip trata só o rótulo 0 como fundo.
        rotulo[static_cast<std::size_t>(p)] = s <= 0 ? NIL : (orientada ? (s == 1 ? 1 : 0) : s);
    }
    std::vector<int> custo(static_cast<std::size_t>(n), 0);
    // Sem arco nenhum, o GetMaximumArc dela devolve INT_MIN e a fila não
    // nasce; aí só as sementes têm rótulo, e é isso que fica.
    if (!graph.edges.empty()) {
        // Os arcos entram na mesma ordem das nossas listas de saída.
        const GraphArcs a = graph_arcs(graph);
        glip::Graph::sGraph* g = glip::Graph::Create(n, 4, nullptr);
        for (int p = 0; p < n; ++p) {
            for (int k = a.out_start[p]; k < a.out_start[p + 1]; ++k) {
                glip::Graph::AddDirectedEdge(g, p, a.out_to[k], a.out_weight[k]);
            }
        }
        if (orientada) {
            glip::Graph::sGraph* t = glip::Graph::Transpose(g);
            glip::ift::OIFT(g, t, nullptr, rotulo.data());
            glip::Graph::Destroy(&t);
        } else {
            glip::ift::IFT_fmax(g, nullptr, rotulo.data(), custo.data());
        }
        glip::Graph::Destroy(&g);
    } else {
        for (int p = 0; p < n; ++p) custo[static_cast<std::size_t>(p)] = rotulo[static_cast<std::size_t>(p)] == NIL ? INT_MAX : 0;
    }
    label->assign(static_cast<std::size_t>(n), 0);
    for (int p = 0; p < n; ++p) {
        const int v = rotulo[static_cast<std::size_t>(p)];
        (*label)[static_cast<std::size_t>(p)] = v == NIL ? 0 : (orientada ? (v > 0 ? 1 : 2) : v);
    }
    if (cost) cost->assign(custo.begin(), custo.end());
}

namespace {

// Grafo pequeno com pesos de poucos valores, arco paralelo e laço de vez em
// quando: o que um grafo de estudo desenhado na mão pode ter.
Graph grafo_aleatorio(std::mt19937& gerador) {
    Graph g;
    g.directed = gerador() % 2;
    const int n = 1 + static_cast<int>(gerador() % 60);
    g.vertices.resize(static_cast<std::size_t>(n));
    const int m = static_cast<int>(gerador() % static_cast<unsigned>(4 * n + 1));
    const int pesos = 1 + static_cast<int>(gerador() % 12);
    for (int i = 0; i < m; ++i) {
        g.edges.push_back({static_cast<int32_t>(gerador() % n), static_cast<int32_t>(gerador() % n),
                           static_cast<int32_t>(gerador() % pesos)});
    }
    const int quantas = 1 + static_cast<int>(gerador() % 6);
    for (int k = 0; k < quantas; ++k) {
        g.vertices[gerador() % n].label = k == 0 ? 1 : (k == 1 ? 2 : 1 + static_cast<int>(gerador() % 3));
    }
    return g;
}

struct Caso {
    std::string nome;
    int width = 0;
    int height = 0;
    std::vector<int32_t> peso;
    std::vector<int32_t> intensidade;
    Map<int32_t> sementes;
};

struct Resultado {
    long long rotulo = 0;
    long long custo = 0;
    long long predecessor = 0;
    double ms_aresta = 0.0;
    double ms_glip = 0.0;
};

struct Metodo {
    PathFunction function = PathFunction::Oift;
    ArcWeight arc = ArcWeight::AbsDiff;
    int base = 0;
    float percent = 0.0f;
    // Monta o grafo com o construtor da glip em vez dos nossos pesos, o que
    // confere a conta do peso junto com o algoritmo.
    bool grafo_da_glip = false;
};

std::string descricao(const Metodo& m) {
    char b[96];
    if (m.function == PathFunction::Oift) {
        std::snprintf(b, sizeof(b), "OIFT %.1f%%", m.percent);
    } else {
        std::snprintf(b, sizeof(b), "%s %s%s%s", path_function_name(m.function),
                      arc_weight_name(m.arc), m.base ? " + 1" : "",
                      m.grafo_da_glip ? " (grafo da glip)" : "");
    }
    return b;
}

Resultado comparar(const Caso& c, const Metodo& m, float raio) {
    const Adjacency adj = adjacency_by_radius(raio);
    const auto agora = [] { return std::chrono::steady_clock::now(); };
    const auto ms = [](auto a, auto b) {
        return std::chrono::duration<double, std::milli>(b - a).count();
    };
    Resultado r;
    if (m.function == PathFunction::Oift) {
        const auto t0 = agora();
        const Forest nosso = oift(c.width, c.height, c.peso, c.intensidade, m.percent,
                                  c.sementes.view(), adj, Tiebreak::Fifo);
        const auto t1 = agora();
        const Map<int32_t> dela = glip_oift(c.width, c.height, c.peso, c.intensidade, m.percent,
                                            c.sementes.view(), adj);
        const auto t2 = agora();
        r.ms_aresta = ms(t0, t1);
        r.ms_glip = ms(t1, t2);
        for (std::size_t i = 0; i < dela.count(); ++i) {
            r.rotulo += nosso.label.data[i] != dela.data[i];
        }
        return r;
    }

    // Diferença e destino andam sobre a intensidade; soma e média, sobre o
    // peso, como o ByWeightImage.
    const bool sobre_peso = m.arc == ArcWeight::Sum || m.arc == ArcWeight::Mean;
    const std::vector<int32_t>& nivel = sobre_peso ? c.peso : c.intensidade;
    int32_t maior = 1;
    for (int32_t v : nivel) maior = std::max(maior, v);
    const ImageCost custo{m.function, m.arc, maior + 1, m.base};

    const auto t0 = agora();
    Forest nosso = empty_forest(c.width, c.height);
    std::vector<SeedChange> sementes;
    for (std::size_t i = 0; i < c.sementes.count(); ++i) {
        if (c.sementes.data[i] > 0) sementes.push_back({static_cast<int>(i), c.sementes.data[i]});
    }
    ift_update_on_levels(nosso, nivel, custo, adj, {}, sementes, Tiebreak::Fifo);
    const auto t1 = agora();
    Forest dela;
    if (m.grafo_da_glip) {
        sImage32* img = para_glip(c.width, c.height, nivel);
        glip::ImageGraph::sImageGraph* g =
            m.arc == ArcWeight::Sum ? glip::ImageGraph::ByWeightImage(img, raio)
                                    : glip::ImageGraph::ByEuclideanDistance(img, raio);
        dela = rodar_ift_glip(g, m.function, c.sementes.view());
        glip::ImageGraph::Destroy(&g);
        glip::Image32::Destroy(&img);
    } else {
        dela = glip_ift(nivel, c.width, c.height, custo, c.sementes.view(), adj);
    }
    const auto t2 = agora();
    r.ms_aresta = ms(t0, t1);
    r.ms_glip = ms(t1, t2);
    for (std::size_t i = 0; i < dela.label.count(); ++i) {
        r.rotulo += nosso.label.data[i] != dela.label.data[i];
        r.custo += nosso.cost.data[i] != dela.cost.data[i];
        r.predecessor += nosso.pred.data[i] != dela.pred.data[i];
    }
    return r;
}

// Gradiente morfológico: o maior salto até um dos 8 vizinhos. É o peso usual
// da OIFT sobre uma imagem em tons de cinza.
std::vector<int32_t> gradiente(int width, int height, const std::vector<int32_t>& v) {
    std::vector<int32_t> g(v.size(), 0);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            int32_t maior = 0;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const int qx = x + dx;
                    const int qy = y + dy;
                    if (qx < 0 || qy < 0 || qx >= width || qy >= height) continue;
                    maior = std::max(maior, std::abs(v[y * width + x] - v[qy * width + qx]));
                }
            }
            g[y * width + x] = maior;
        }
    }
    return g;
}

bool ler_par(const std::string& imagem, const std::string& sementes, Caso& c) {
    if (!std::filesystem::exists(imagem) || !std::filesystem::exists(sementes)) {
        std::fprintf(stderr, "não existe: %s ou %s\n", imagem.c_str(), sementes.c_str());
        return false;
    }
    sImage32* img = glip::Image32::Read(const_cast<char*>(imagem.c_str()));
    sImage32* sem = glip::Image32::Read(const_cast<char*>(sementes.c_str()));
    const bool ok = img && sem && img->ncols == sem->ncols && img->nrows == sem->nrows;
    if (ok) {
        c.nome = std::filesystem::path(imagem).filename().string();
        c.width = img->ncols;
        c.height = img->nrows;
        c.intensidade.assign(img->data, img->data + img->n);
        c.peso = gradiente(c.width, c.height, c.intensidade);
        c.sementes = Map<int32_t>(c.width, c.height);
        std::copy(sem->data, sem->data + sem->n, c.sementes.data.get());
    } else {
        std::fprintf(stderr, "imagem e sementes de tamanhos diferentes: %s\n", imagem.c_str());
    }
    if (img) glip::Image32::Destroy(&img);
    if (sem) glip::Image32::Destroy(&sem);
    return ok;
}

// Imagem pequena com poucos níveis, pra ter platô e empate de sobra: é onde
// a ordem da fila e o truncamento do peso aparecem.
Caso caso_aleatorio(std::mt19937& gerador, int indice) {
    std::uniform_int_distribution<int> lado(4, 48);
    Caso c;
    c.nome = "aleatório " + std::to_string(indice);
    c.width = lado(gerador);
    c.height = lado(gerador);
    const int n = c.width * c.height;
    const int niveis[] = {2, 3, 8, 64, 1024};
    std::uniform_int_distribution<int> qual(0, 4);
    const int L = niveis[qual(gerador)];
    std::uniform_int_distribution<int> valor(0, L - 1);
    c.intensidade.resize(static_cast<std::size_t>(n));
    for (int32_t& v : c.intensidade) v = valor(gerador);
    if (gerador() % 2) {
        c.peso = gradiente(c.width, c.height, c.intensidade);
    } else {
        c.peso.resize(static_cast<std::size_t>(n));
        for (int32_t& v : c.peso) v = valor(gerador);
    }
    c.sementes = Map<int32_t>(c.width, c.height);
    c.sementes.fill(0);
    std::uniform_int_distribution<int> pixel(0, n - 1);
    std::uniform_int_distribution<int> rotulo(1, 3);
    const int quantas = 1 + static_cast<int>(gerador() % 12);
    for (int k = 0; k < quantas; ++k) {
        c.sementes.data[pixel(gerador)] = k == 0 ? 1 : (k == 1 ? 2 : rotulo(gerador));
    }
    return c;
}

}  // namespace

int run_glip_comparison(int argc, char** argv) {
    std::vector<Caso> casos;
    for (int i = 2; i + 1 < argc; i += 2) {
        Caso c;
        if (!ler_par(argv[i], argv[i + 1], c)) return 1;
        casos.push_back(std::move(c));
    }
    if (casos.empty()) {
        const std::string dat = GLIP_DATA_DIR;
        for (const char* nome : {"foot", "shapes"}) {
            Caso c;
            if (ler_par(dat + "/" + nome + ".pgm", dat + "/" + nome + "_seeds.pgm", c)) {
                casos.push_back(std::move(c));
            }
        }
    }

    std::vector<Metodo> metodos;
    for (float per : {-100.0f, -50.0f, -12.5f, 0.0f, 33.3f, 50.0f, 100.0f}) {
        metodos.push_back({PathFunction::Oift, ArcWeight::AbsDiff, 0, per, false});
    }
    for (PathFunction fn : {PathFunction::Fmax, PathFunction::Fsum}) {
        metodos.push_back({fn, ArcWeight::AbsDiff, 1, 0.0f, true});
        metodos.push_back({fn, ArcWeight::Sum, 1, 0.0f, true});
        metodos.push_back({fn, ArcWeight::Target, 0, 0.0f, false});
        metodos.push_back({fn, ArcWeight::Mean, 0, 0.0f, false});
    }

    long long falhas = 0;
    std::printf("%-11s %-40s %4s %8s %8s %8s %8s %8s\n", "caso", "método", "raio", "rótulo",
                "custo", "pred", "ms", "ms glip");
    for (const Caso& c : casos) {
        for (const Metodo& m : metodos) {
            for (float raio : {1.0f, 1.5f}) {
                const Resultado r = comparar(c, m, raio);
                falhas += r.rotulo + r.custo + r.predecessor > 0;
                std::printf("%-11s %-40s %4.1f %8lld %8lld %8lld %8.2f %8.2f\n", c.nome.c_str(),
                            descricao(m).c_str(), raio, r.rotulo, r.custo, r.predecessor,
                            r.ms_aresta, r.ms_glip);
            }
        }
    }

    std::mt19937 gerador(20261211);
    std::uniform_real_distribution<float> per_aleatorio(-100.0f, 100.0f);
    const float raios[] = {1.0f, 1.5f, 2.0f, 2.3f};
    const int sorteados = 1500;
    long long falhas_sorteadas = 0;
    for (int i = 0; i < sorteados; ++i) {
        const Caso c = caso_aleatorio(gerador, i);
        Metodo m;
        m.function = static_cast<PathFunction>(i % 3);
        // Na OIFT, metade com polaridade inteira e metade quebrada, que é onde
        // o truncamento pega.
        m.percent = per_aleatorio(gerador);
        if (i % 2 == 0) m.percent = std::round(m.percent);
        m.arc = static_cast<ArcWeight>(gerador() % 4);
        m.base = static_cast<int>(gerador() % 3);
        m.grafo_da_glip = (m.arc == ArcWeight::AbsDiff || m.arc == ArcWeight::Sum) && m.base == 1
                          && gerador() % 2;
        const float raio = raios[gerador() % 4];
        const Resultado r = comparar(c, m, raio);
        if (r.rotulo + r.custo + r.predecessor > 0) {
            if (falhas_sorteadas < 5) {
                std::printf("%s (%dx%d, %s, raio %.1f): rótulo %lld, custo %lld, pred %lld\n",
                            c.nome.c_str(), c.width, c.height, descricao(m).c_str(), raio,
                            r.rotulo, r.custo, r.predecessor);
            }
            ++falhas_sorteadas;
        }
    }
    std::printf("%d casos sorteados, %lld com diferença\n", sorteados, falhas_sorteadas);
    falhas += falhas_sorteadas;

    // Grafo em arquivo: a fmax confere rótulo e custo; a OIFT, quem é objeto,
    // porque a glip junta todo o fundo num rótulo só.
    const int grafos = 3000;
    long long falhas_grafo = 0;
    for (int i = 0; i < grafos; ++i) {
        const Graph g = grafo_aleatorio(gerador);
        const PathFunction fn = i % 2 ? PathFunction::Oift : PathFunction::Fmax;
        const std::vector<int32_t> sementes = graph_seeds(g);
        Forest nosso;
        std::string erro;
        graph_ift(g, sementes, fn, Tiebreak::Fifo, false, &nosso, &erro);
        std::vector<int32_t> rotulo, custo;
        glip_graph_ift(g, sementes, fn, &rotulo, &custo);
        long long diferem = 0;
        for (std::size_t p = 0; p < rotulo.size(); ++p) {
            const int32_t a = nosso.label.data[p];
            if (fn == PathFunction::Oift) {
                diferem += (a == 1) != (rotulo[p] == 1) || (a > 0) != (rotulo[p] > 0);
            } else {
                diferem += a != rotulo[p] || nosso.cost.data[p] != custo[p];
            }
        }
        if (diferem > 0) {
            if (falhas_grafo < 5) {
                std::printf("grafo %d (%zu vértices, %zu arestas, %s, %s): %lld vértices diferem\n", i,
                            g.vertices.size(), g.edges.size(), g.directed ? "dirigido" : "não dirigido",
                            path_function_name(fn), diferem);
            }
            ++falhas_grafo;
        }
    }
    std::printf("%d grafos sorteados, %lld com diferença\n", grafos, falhas_grafo);
    falhas += falhas_grafo;
    if (falhas == 0) {
        std::printf("o aresta bate com a glip em todos os casos\n");
    } else {
        std::printf("%lld casos com diferença\n", falhas);
    }
    return falhas == 0 ? 0 : 1;
}
