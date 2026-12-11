#pragma once

#include "image.h"
#include "map.h"

enum class Wavelet { Haar, Db2, Db4, Sym4 };
enum class PyramidKind { Gaussian, Laplacian };
enum class Shrink { Hard, Soft };

const char* wavelet_name(Wavelet w);

// Mosaico clássico: o nível 0 à esquerda e os menores empilhados à direita.
// Na laplaciana o último nível é a gaussiana que sobrou, que é o que fecha a
// ida e volta. `roundtrip` recebe o maior erro absoluto de refazer a imagem a
// partir dos níveis.
Map<float> pyramid(MapView<float> image, PyramidKind kind, int levels, double* roundtrip);
Image pyramid(ImageView image, PyramidKind kind, int levels, double* roundtrip);

// DWT 2D ortogonal com extensão periódica, no arranjo de sub-bandas: a
// aproximação no canto de cima à esquerda e, em volta dela, os detalhes de
// cada nível. Ortogonal quer dizer que a energia se conserva, e os dois totais
// saem pra conferir. O lado é estendido por espelho até um múltiplo de
// 2^níveis, então o mosaico pode sair maior que a entrada.
//
// `per_band` estica cada sub-banda pra 0..1 separada, que é o único jeito de
// enxergar detalhe ao lado de uma aproximação que ganha 2x por nível. Aí a
// saída deixa de ser coeficiente e vira figura.
Map<float> dwt(MapView<float> image, Wavelet w, int levels, bool per_band, double* energy_in,
               double* energy_out);
Image dwt(ImageView image, Wavelet w, int levels, bool per_band, double* energy_in,
          double* energy_out);

// Ida, corte dos detalhes e volta. A aproximação nunca é tocada. Limiar
// negativo pede o universal de Donoho, sigma vezes raiz de 2 ln N, com sigma
// estimado pela mediana do |HH| do primeiro nível sobre 0.6745. `used` recebe
// o limiar que valeu e `zeroed` a fração de detalhes zerados.
Map<float> wavelet_shrink(MapView<float> image, Wavelet w, int levels, Shrink shrink,
                          float threshold, float* used, double* zeroed);
Image wavelet_shrink(ImageView image, Wavelet w, int levels, Shrink shrink, float threshold,
                     float* used, double* zeroed);
