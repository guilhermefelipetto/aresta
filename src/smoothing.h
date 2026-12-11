#pragma once

#include "image.h"
#include "map.h"

// Os três decidem o peso de cada vizinho olhando a imagem, e em cor olham o
// valor com gama, que é onde a diferença de tom bate com o olho e com a
// literatura. A média em si continua sendo feita no linear.

// Bilateral: peso gaussiano na distância (sigma_s, em pixels) vezes peso
// gaussiano na diferença de valor (sigma_r). Janela de raio 2 sigma_s.
Map<float> bilateral(MapView<float> image, float sigma_s, float sigma_r);
Image bilateral(ImageView image, float sigma_s, float sigma_r);

// Non-local means do Buades: o peso de um vizinho vem da distância entre o
// pedaço em volta dele e o pedaço em volta do pixel, não da distância entre os
// dois pixels. A conta é feita por deslocamento, com a distância de pedaço
// saindo de uma soma em caixa separável, o que custa O(N S^2) em vez de
// O(N S^2 P^2). O próprio pixel entra com o maior peso que algum vizinho teve,
// senão ele sempre ganha com peso 1 e o filtro quase não age.
Map<float> nonlocal_means(MapView<float> image, float h, int patch_radius, int search_radius);
Image nonlocal_means(ImageView image, float h, int patch_radius, int search_radius);

// Filtro guiado do He, Sun e Tang: dentro de cada janela a saída é afim no
// guia, q = a I + b, com a e b por mínimos quadrados e `eps` segurando o a
// onde o guia é liso. Em escalar o guia é a própria entrada; em cor é a
// luminância, e cada canal é filtrado contra ela.
Map<float> guided_filter(MapView<float> image, int radius, float eps);
Image guided_filter(ImageView image, int radius, float eps);
