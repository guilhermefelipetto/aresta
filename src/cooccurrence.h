#pragma once

#include "map.h"

// Os descritores da matriz de co-ocorrência na forma do Gonzalez. A
// homogeneidade divide por 1 + |i - j|; o scikit-image divide pelo quadrado e
// dá outro número.
struct CooccurrenceStats {
    double max_probability = 0.0;
    double correlation = 0.0;
    double contrast = 0.0;
    double uniformity = 0.0;
    double homogeneity = 0.0;
    double entropy = 0.0;  // em bits

    // Correlação não existe com desvio zero numa das margens (imagem de um
    // nível só), e aí ela sai zero com este aviso ligado.
    bool correlation_defined = true;
};

// Matriz L x L normalizada, contando o par (p, p + (dx, dy)) com p e o vizinho
// dentro da imagem. A intensidade cai em L faixas iguais entre `low` e `high`.
// Simétrica conta também o par ao contrário, o que equivale a juntar o
// deslocamento e o oposto.
Map<float> cooccurrence(MapView<float> image, int levels, int dx, int dy, float low, float high,
                        bool symmetric);

CooccurrenceStats cooccurrence_stats(MapView<float> matrix);
