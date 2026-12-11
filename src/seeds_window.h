#pragma once

#include "seeds.h"
#include "texture.h"

struct App;

struct SeedsWindow {
    bool open = false;
    int editing = -1;

    bool painting = false;
    int label = 1;
    float radius = 4.0f;
    bool erase = false;
    float opacity = 0.6f;
    bool show = true;

    // Traço sendo feito agora. Ele só entra no estágio quando o botão solta,
    // pra cadeia não reavaliar a cada quadro do arrasto.
    SeedStroke current;
    bool stroking = false;

    Texture overlay;
    int overlay_revision = -1;
    int overlay_points = -1;
};

void attach_seeds_window(SeedsWindow& window, App& app, int stage_id);
void draw_seeds_window(SeedsWindow& window, App& app);

// Liga o modo pintura do canvas antes de ele ser desenhado.
void prepare_seed_painting(SeedsWindow& window, App& app);

// Lê o mouse do canvas e desenha o overlay por cima da imagem. Chamar logo
// depois do canvas, dentro da mesma janela.
void draw_seed_overlay(SeedsWindow& window, App& app);
