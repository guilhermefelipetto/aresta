#pragma once

#include <cstdint>

#include "image.h"
#include "map.h"

// Superpixels SLIC do Achanta: k-médias em (L, a, b, x, y), com cada centro
// procurando só numa janela de 2S x 2S, S = raiz(N / K). `compactness` pesa a
// distância espacial contra a de cor: alto dá superpixel quadrado, baixo dá
// superpixel que segue a borda. No fim, pedaço solto de um rótulo é colado no
// vizinho, porque k-médias não garante região conexa e o grafo de regiões que
// vem depois precisa disso.
Map<int32_t> slic(ImageView image, int superpixels, float compactness, int iterations,
                  int* count);
