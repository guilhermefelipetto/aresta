#pragma once

#include <cstdint>
#include <vector>

#include "adjacency.h"
#include "map.h"

enum class Morph { Erode, Dilate, Open, Close, Gradient, TopHat, BlackHat };

const char* morph_name(Morph operation);

// Morfologia de tom contínuo: erosão é mínimo na vizinhança, dilatação é
// máximo. Sobre um mapa 0/1 isso recai na morfologia binária de sempre.
Map<float> morphology(MapView<float> src, const Adjacency& adjacency, Morph operation);
Map<int32_t> morphology(MapView<int32_t> src, const Adjacency& adjacency, Morph operation);

// Elemento não-plano: uma calota esférica de altura `height` sobre a mesma
// vizinhança, b(s) = height * raiz(1 - (|s|/r)^2), que vale height no centro e
// zero na borda. Erosão é min f(x+s) - b(s), dilatação é max f(x-s) + b(s).
// Com altura zero recai na plana.
Map<float> morphology(MapView<float> src, const Adjacency& adjacency, Morph operation,
                      float height);

// Aberturas com o elemento crescendo de um em um, até `max_size`. O elemento
// de tamanho n é a dilatação n vezes do elementar, alternando cruz e quadrado,
// o que dá um octógono perto do disco e custa n passadas de 3x3 em vez de uma
// de n ao quadrado. `surface` recebe a soma dos valores depois de cada
// abertura, do tamanho 0 (a própria imagem) a max_size; a queda entre dois
// tamanhos é quanto da imagem tinha aquele tamanho. O mapa devolvido diz, por
// pixel, em que tamanho ele mais caiu.
Map<float> granulometry(MapView<float> src, int max_size, std::vector<double>* surface);

// Renumera cada componente conexa a partir de 1, mantendo o fundo em 0. Dois
// pixels só entram na mesma componente se tiverem o mesmo rótulo de entrada.
Map<int32_t> connected_components(MapView<int32_t> src, const Adjacency& adjacency, int* count);

// Distância euclidiana exata até o pixel de fundo mais próximo, pelo algoritmo
// separável do Felzenszwalb e Huttenlocher: uma passada por eixo, sem
// aproximação de chanfro.
//
// Com `inside` ligado mede de dentro do objeto até o fundo; desligado mede do
// fundo até o objeto.
enum class Metric { Euclidean, CityBlock, Chessboard };

const char* metric_name(Metric metric);

Map<float> distance_transform(MapView<int32_t> labels, bool inside,
                              Metric metric = Metric::Euclidean);

// Dilatação geodésica repetida até parar de mudar: o marcador cresce mas nunca
// escapa da máscara. É a peça de onde saem preenchimento de buraco e abertura
// por reconstrução.
Map<int32_t> reconstruct(MapView<int32_t> marker, MapView<int32_t> mask,
                         const Adjacency& adjacency);

// Reconstrói a partir da borda e inverte: o que sobra são os buracos.
Map<int32_t> fill_holes(MapView<int32_t> labels, const Adjacency& adjacency);

enum class Thin { Thin, Thicken, Skeleton };

const char* thin_name(Thin kind);

// Afinamento pelos oito gabaritos girados, aplicados em sequência. Esqueleto é
// afinar até não mudar mais.
Map<int32_t> thinning(MapView<int32_t> labels, Thin kind, int iterations);

// Casa onde o gabarito bate: 1 exige objeto, 0 exige fundo, -1 não olha.
Map<int32_t> hit_or_miss(MapView<int32_t> labels, const int pattern[9]);
