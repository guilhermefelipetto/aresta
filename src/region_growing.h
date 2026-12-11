#pragma once

#include <cstdint>

#include "adjacency.h"
#include "map.h"

enum class GrowRule { SeedMean, RunningMean };

// Cada componente conexo de semente (pixels vizinhos com o mesmo rótulo) vira
// uma região e cresce pela adjacência enquanto o pixel estiver a no máximo
// `threshold` da referência. A referência é a média da semente, fixa, ou a
// média da região até ali, que anda junto e por isso vaza devagar por uma
// rampa suave. Quem chega primeiro num pixel fica com ele.
//
// A saída é o índice do componente, ou o rótulo que a semente trazia quando
// `keep_seed_label` está ligado, que é o que o pincel de objeto e fundo quer.
Map<int32_t> region_grow(MapView<float> image, MapView<int32_t> seeds, const Adjacency& adj,
                         float threshold, GrowRule rule, bool keep_seed_label, int* regions);

// Divide em quadrantes enquanto o bloco não passar no predicado (desvio padrão
// até `max_sigma`) e for maior que `min_size`, depois junta folhas vizinhas
// enquanto a união continuar passando. A junção começa pelos pares de média
// mais próxima, senão a ordem da varredura decide quem engole quem.
Map<int32_t> split_merge(MapView<float> image, float max_sigma, int min_size, int* leaves,
                         int* regions);
