#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "graph.h"
#include "ift.h"

// Listas de saída e de entrada de cada vértice, com a aresta não dirigida
// virando dois arcos seguidos. A de entrada vem na ordem do vértice de origem,
// que é a ordem do Transpose da glip; a OIFT anda por ela nas árvores de fundo
// e o desempate depende disso.
struct GraphArcs {
    std::vector<int> out_start, out_to, out_edge;
    std::vector<int32_t> out_weight;
    std::vector<int> in_start, in_from, in_edge;
    std::vector<int32_t> in_weight;
};

GraphArcs graph_arcs(const Graph& graph);

// Rótulo de semente por vértice, tirado do próprio grafo.
std::vector<int32_t> graph_seeds(const Graph& graph);

// IFT no grafo. A floresta tem n x 1 "pixels". Na OIFT a polaridade já vem nos
// pesos, como na glip: a árvore do objeto (rótulo 1) anda pelos arcos de saída
// e as de fundo pelos de entrada. Peso negativo é erro.
bool graph_ift(const Graph& graph, const std::vector<int32_t>& seeds, PathFunction function,
               Tiebreak tiebreak, bool record_order, Forest* out, std::string* error);

// Vértices do caminho até `target`, da raiz pra ele. Vazio se não foi alcançado.
std::vector<int> graph_path(const Forest& forest, int target);

struct GraphCut {
    long long flow = 0;
    std::vector<unsigned char> source_side;
    std::vector<int> edges;  // arestas que atravessam do lado da fonte pro outro
};

// Fluxo máximo e corte mínimo de s pra t, com o peso como capacidade.
bool graph_min_cut(const Graph& graph, int source, int sink, GraphCut* out, std::string* error);

// Árvore geradora mínima (floresta, se o grafo não for conexo), por Kruskal;
// a direção é ignorada. Devolve os índices das arestas.
std::vector<int> graph_mst(const Graph& graph, long long* total);

// Componentes conexas ignorando a direção, numeradas de 1 na ordem do vértice.
std::vector<int32_t> graph_components(const Graph& graph, int* count);
