#include "graph_algorithms.h"

#include <algorithm>
#include <numeric>

#include "graph_segment.h"

GraphArcs graph_arcs(const Graph& g) {
    const int n = static_cast<int>(g.vertices.size());
    struct Arco {
        int from, to, edge;
        int32_t weight;
    };
    std::vector<Arco> arcos;
    arcos.reserve(g.edges.size() * (g.directed ? 1 : 2));
    for (std::size_t i = 0; i < g.edges.size(); ++i) {
        const Graph::Edge& e = g.edges[i];
        arcos.push_back({e.from, e.to, static_cast<int>(i), e.weight});
        if (!g.directed) arcos.push_back({e.to, e.from, static_cast<int>(i), e.weight});
    }

    GraphArcs a;
    a.out_start.assign(static_cast<std::size_t>(n) + 1, 0);
    a.in_start.assign(static_cast<std::size_t>(n) + 1, 0);
    for (const Arco& c : arcos) {
        ++a.out_start[static_cast<std::size_t>(c.from) + 1];
        ++a.in_start[static_cast<std::size_t>(c.to) + 1];
    }
    std::partial_sum(a.out_start.begin(), a.out_start.end(), a.out_start.begin());
    std::partial_sum(a.in_start.begin(), a.in_start.end(), a.in_start.begin());
    a.out_to.resize(arcos.size());
    a.out_edge.resize(arcos.size());
    a.out_weight.resize(arcos.size());
    a.in_from.resize(arcos.size());
    a.in_edge.resize(arcos.size());
    a.in_weight.resize(arcos.size());

    // Contagem estável: cada lista de saída fica na ordem em que os arcos
    // apareceram, como o AddDirectedEdge da glip deixa.
    std::vector<int> livre(a.out_start.begin(), a.out_start.end() - 1);
    for (const Arco& c : arcos) {
        const int k = livre[static_cast<std::size_t>(c.from)]++;
        a.out_to[k] = c.to;
        a.out_edge[k] = c.edge;
        a.out_weight[k] = c.weight;
    }
    livre.assign(a.in_start.begin(), a.in_start.end() - 1);
    for (int p = 0; p < n; ++p) {
        for (int k = a.out_start[p]; k < a.out_start[p + 1]; ++k) {
            const int j = livre[static_cast<std::size_t>(a.out_to[k])]++;
            a.in_from[j] = p;
            a.in_edge[j] = a.out_edge[k];
            a.in_weight[j] = a.out_weight[k];
        }
    }
    return a;
}

std::vector<int32_t> graph_seeds(const Graph& g) {
    std::vector<int32_t> s(g.vertices.size());
    for (std::size_t i = 0; i < s.size(); ++i) s[i] = g.vertices[i].label;
    return s;
}

bool graph_ift(const Graph& g, const std::vector<int32_t>& seeds, PathFunction function,
               Tiebreak tiebreak, bool record_order, Forest* out, std::string* error) {
    const int n = static_cast<int>(g.vertices.size());
    int32_t max_arc = 0;
    for (const Graph::Edge& e : g.edges) {
        if (e.weight < 0) {
            if (error) *error = "a IFT não aceita peso negativo";
            return false;
        }
        max_arc = std::max(max_arc, e.weight);
    }
    const GraphArcs a = graph_arcs(g);

    Forest f = empty_forest(n, 1);
    f.record_order = record_order;
    std::vector<SeedChange> sementes;
    for (int p = 0; p < n; ++p) {
        if (seeds[static_cast<std::size_t>(p)] > 0) sementes.push_back({p, seeds[static_cast<std::size_t>(p)]});
    }
    // O motor pede o peso por (p, q), mas no grafo pode haver dois arcos entre
    // os mesmos vértices. O vizinho deixa aqui o peso do arco que está
    // visitando, e o peso só é pedido de dentro da visita.
    int32_t peso_atual = 0;
    const int32_t* rotulo = f.label.data.get();
    const bool orientada = function == PathFunction::Oift;
    const auto vizinhos = [&](int p, auto&& visita) {
        if (orientada && rotulo[p] != 1) {
            for (int k = a.in_start[p]; k < a.in_start[p + 1]; ++k) {
                peso_atual = a.in_weight[k];
                visita(a.in_from[k]);
            }
        } else {
            for (int k = a.out_start[p]; k < a.out_start[p + 1]; ++k) {
                peso_atual = a.out_weight[k];
                visita(a.out_to[k]);
            }
        }
    };
    const auto peso = [&](int, int) { return peso_atual; };
    switch (function) {
        case PathFunction::Fmax:
            ift_update_with(f, vizinhos, {}, sementes, max_arc, peso,
                            [](int32_t c, int32_t w) { return std::max(c, w); }, tiebreak, false);
            break;
        case PathFunction::Fsum:
            ift_update_with(f, vizinhos, {}, sementes, max_arc, peso,
                            [](int32_t c, int32_t w) { return c + w; }, tiebreak, false);
            break;
        case PathFunction::Oift:
            ift_update_with(f, vizinhos, {}, sementes, max_arc, peso,
                            [](int32_t, int32_t w) { return w; }, tiebreak, false);
            break;
    }
    *out = std::move(f);
    return true;
}

std::vector<int> graph_path(const Forest& f, int target) {
    std::vector<int> caminho;
    if (target < 0 || static_cast<std::size_t>(target) >= f.cost.count()
        || f.cost.data[target] == kInfiniteCost) {
        return caminho;
    }
    for (int p = target; p >= 0; p = f.pred.data[p]) caminho.push_back(p);
    std::reverse(caminho.begin(), caminho.end());
    return caminho;
}

bool graph_min_cut(const Graph& g, int s, int t, GraphCut* out, std::string* error) {
    const int n = static_cast<int>(g.vertices.size());
    if (s < 0 || t < 0 || s >= n || t >= n || s == t) {
        if (error) *error = "fonte e sumidouro precisam ser dois vértices diferentes";
        return false;
    }
    MaxFlowGraph m;
    m.nodes = n;
    long long total = 0;
    for (const Graph::Edge& e : g.edges) {
        if (e.weight < 0) {
            if (error) *error = "capacidade negativa";
            return false;
        }
        m.from.push_back(e.from);
        m.to.push_back(e.to);
        m.cap_forward.push_back(e.weight);
        m.cap_backward.push_back(g.directed ? 0 : e.weight);
        total += e.weight;
    }
    // Ligação com o terminal que nenhum corte paga: mais que todas as
    // capacidades juntas.
    if (total + 1 > INT32_MAX) {
        if (error) *error = "capacidades somam mais do que cabe em 32 bits";
        return false;
    }
    m.source_cap.assign(static_cast<std::size_t>(n), 0);
    m.sink_cap.assign(static_cast<std::size_t>(n), 0);
    m.source_cap[static_cast<std::size_t>(s)] = static_cast<int32_t>(total + 1);
    m.sink_cap[static_cast<std::size_t>(t)] = static_cast<int32_t>(total + 1);
    GraphCut c;
    c.flow = boykov_kolmogorov(m, c.source_side);
    for (std::size_t i = 0; i < g.edges.size(); ++i) {
        const bool a = c.source_side[static_cast<std::size_t>(g.edges[i].from)];
        const bool b = c.source_side[static_cast<std::size_t>(g.edges[i].to)];
        if ((a && !b) || (!g.directed && !a && b)) c.edges.push_back(static_cast<int>(i));
    }
    *out = std::move(c);
    return true;
}

namespace {

int raiz(std::vector<int>& pai, int x) {
    while (pai[static_cast<std::size_t>(x)] != x) {
        pai[static_cast<std::size_t>(x)] = pai[static_cast<std::size_t>(pai[static_cast<std::size_t>(x)])];
        x = pai[static_cast<std::size_t>(x)];
    }
    return x;
}

}  // namespace

std::vector<int> graph_mst(const Graph& g, long long* total) {
    std::vector<int> ordem(g.edges.size());
    std::iota(ordem.begin(), ordem.end(), 0);
    // Estável, pra entre pesos iguais ganhar a aresta que veio antes no
    // arquivo e a árvore não depender do algoritmo de ordenação.
    std::stable_sort(ordem.begin(), ordem.end(),
                     [&](int a, int b) { return g.edges[static_cast<std::size_t>(a)].weight < g.edges[static_cast<std::size_t>(b)].weight; });
    std::vector<int> pai(g.vertices.size());
    std::iota(pai.begin(), pai.end(), 0);
    std::vector<int> arvore;
    long long soma = 0;
    for (int i : ordem) {
        const Graph::Edge& e = g.edges[static_cast<std::size_t>(i)];
        const int a = raiz(pai, e.from);
        const int b = raiz(pai, e.to);
        if (a == b) continue;
        pai[static_cast<std::size_t>(a)] = b;
        arvore.push_back(i);
        soma += e.weight;
    }
    if (total) *total = soma;
    return arvore;
}

std::vector<int32_t> graph_components(const Graph& g, int* count) {
    std::vector<int> pai(g.vertices.size());
    std::iota(pai.begin(), pai.end(), 0);
    for (const Graph::Edge& e : g.edges) {
        const int a = raiz(pai, e.from);
        const int b = raiz(pai, e.to);
        if (a != b) pai[static_cast<std::size_t>(a)] = b;
    }
    std::vector<int32_t> rotulo(g.vertices.size(), 0);
    std::vector<int32_t> da_raiz(g.vertices.size(), 0);
    int32_t k = 0;
    for (std::size_t p = 0; p < rotulo.size(); ++p) {
        const int r = raiz(pai, static_cast<int>(p));
        if (da_raiz[static_cast<std::size_t>(r)] == 0) da_raiz[static_cast<std::size_t>(r)] = ++k;
        rotulo[p] = da_raiz[static_cast<std::size_t>(r)];
    }
    if (count) *count = k;
    return rotulo;
}
