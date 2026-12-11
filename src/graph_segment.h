#pragma once

#include <cstdint>

#include "adjacency.h"
#include "image.h"
#include "map.h"

// Felzenszwalb-Huttenlocher: as arestas de 8 vizinhos em ordem crescente de
// diferença de cor, e duas regiões se juntam quando a aresta entre elas não
// passa da variação interna de nenhuma das duas mais k sobre o tamanho. A cor
// vai pra sRGB de 0 a 255 antes, pra o k valer o mesmo que no artigo (300 a
// 500 é o usual). No fim, região menor que `min_size` cola na vizinha pela
// aresta mais fraca.
Map<int32_t> felzenszwalb(ImageView image, float sigma, float k, int min_size, int* count);

struct GraphCutStats {
    long long flow = 0;
    long long cut = 0;  // capacidade do corte que saiu, igual ao fluxo se deu certo
    long long object = 0;
};

// Graph cut do Boykov e Jolly, resolvido pelo max-flow do Boykov e
// Kolmogorov. Semente 1 é objeto, qualquer outra é fundo. O termo de borda é
// exp(-(Ip - Iq)^2 / 2 sigma^2) / distância, e o regional, pesado por
// `lambda`, é -ln da probabilidade do valor no histograma das sementes de cada
// lado. Com lambda zero sobra só a borda, que é o caso que encolhe: o corte
// mínimo prefere fronteira curta.
Map<int32_t> graph_cut(MapView<float> image, MapView<int32_t> seeds, const Adjacency& adjacency,
                       float sigma, float lambda, GraphCutStats* stats);

// O max-flow em si, sobre grafo qualquer, pra dar pra testar contra outro
// algoritmo. Capacidade de arco nos dois sentidos, capacidade de terminal por
// nó (fonte e sumidouro). Devolve o fluxo e marca em `source_side` quem ficou
// do lado da fonte.
struct MaxFlowGraph {
    int nodes = 0;
    std::vector<int> from, to;
    std::vector<int32_t> cap_forward, cap_backward;
    std::vector<int32_t> source_cap, sink_cap;
};
long long boykov_kolmogorov(const MaxFlowGraph& g, std::vector<unsigned char>& source_side);
