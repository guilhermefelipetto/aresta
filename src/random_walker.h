#pragma once

#include <cstdint>
#include <string>

#include "adjacency.h"
#include "map.h"

struct RandomWalkerResult {
    Map<int32_t> label;
    Map<float> probability;  // de o passeio sair do pixel e chegar primeiro numa semente 1
    int labels = 0;
    std::string error;
};

// Random walker do Grady: o peso do arco é exp(-beta d^2), com as diferenças
// d^2 normalizadas pela maior, e a probabilidade de cada rótulo é a solução
// do problema de Dirichlet na laplaciana com as sementes como contorno. Um
// sistema esparso por rótulo, todos com a mesma matriz, então a fatoração é
// feita uma vez só.
RandomWalkerResult random_walker(MapView<float> image, MapView<int32_t> seeds,
                                 const Adjacency& adjacency, float beta);
