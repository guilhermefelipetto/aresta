#pragma once

#include <cstdint>
#include <vector>

#include "map.h"

// Um traço do pincel: rótulo, raio e a sequência de pontos em coordenada de
// pixel. Apagar é um traço que escreve zero. O conjunto de sementes é a lista
// de traços na ordem em que foram feitos, e não uma imagem pintada, porque é
// essa ordem que a IFT diferencial consome: cada traço novo diz o que entrou e
// o que saiu desde a última execução.
struct SeedStroke {
    int32_t label = 1;
    float radius = 4.0f;
    bool erase = false;
    std::vector<float> points;  // x0 y0 x1 y1 ...
};

struct SeedSet {
    std::vector<SeedStroke> strokes;
    // Quantos traços valem. Desfazer só desce esse número, e refazer sobe; um
    // traço novo depois de desfazer descarta o que estava acima.
    int active = 0;

    void add(SeedStroke stroke);
    bool undo();
    bool redo();
};

// Carimba os traços valendo, em ordem, sobre um mapa w x h zerado. Entre dois
// pontos o disco é arrastado a passos de meio raio, senão mouse rápido deixa
// contas soltas em vez de linha.
Map<int32_t> rasterize_seeds(const SeedSet& seeds, int width, int height);

// A cor que o canvas dá pro rótulo, no formato de cor do ImGui.
uint32_t seed_color(int32_t label);
