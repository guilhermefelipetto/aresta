#pragma once

#include <cstdint>
#include <vector>

#include "adjacency.h"
#include "map.h"

// Ponte com a glip, a biblioteca do grupo de pesquisa. Ela só entra no build
// quando a máquina tem a biblioteca (./build.sh --glip); sem ela as funções
// existem, mas não são chamadas, e o aresta usa a implementação própria.
#ifdef ARESTA_WITH_GLIP
constexpr bool glip_available() { return true; }

// A OIFT da glip sobre pesos e intensidades já quantizados, com as sementes no
// formato do aresta (rótulo 1 é o objeto, os outros positivos são fundo).
Map<int32_t> glip_oift(int width, int height, const std::vector<int32_t>& weight,
                       const std::vector<int32_t>& intensity, float percent,
                       MapView<int32_t> seeds, const Adjacency& adjacency);

// aresta comparar-glip: roda a implementação própria e a da glip nos mesmos
// casos e conta os pixels que diferem.
int run_glip_comparison(int argc, char** argv);
#else
constexpr bool glip_available() { return false; }

inline Map<int32_t> glip_oift(int, int, const std::vector<int32_t>&, const std::vector<int32_t>&,
                              float, MapView<int32_t>, const Adjacency&) {
    return {};
}
#endif
