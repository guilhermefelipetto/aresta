#pragma once

#include <climits>
#include <cstdint>
#include <deque>
#include <vector>

#include "adjacency.h"
#include "map.h"

// A floresta de caminhos ótimos. Raiz e predecessor são índices de pixel
// (y * largura + x), -1 onde não há. O custo é inteiro, que é o que deixa a
// fila ser de baldes.
struct Forest {
    Map<int32_t> cost;
    Map<int32_t> root;
    Map<int32_t> pred;
    Map<int32_t> label;
    long long conquered = 0;
};

constexpr int32_t kInfiniteCost = INT32_MAX;

// FIFO e LIFO decidem quem sai primeiro entre os de mesmo custo. Com fmax em
// platô isso muda a fronteira, então é parâmetro e não detalhe.
enum class Tiebreak { Fifo, Lifo };

// O motor. Cada algoritmo da família entra com duas funções:
// `weight(p, q)` dá o peso inteiro do arco, entre 0 e `max_arc`, e
// `extend(custo, peso)` estende o custo do caminho até p pelo arco (p, q).
// A extensão precisa ser monótona e não pular mais que `max_arc` acima do
// custo de partida, que vale pra fmax e fsum; é isso que deixa a fila ser
// circular com max_arc + 1 baldes, O(1) por operação.
//
// Semente é pixel de rótulo maior que zero, com custo zero.
template <class Weight, class Extend>
Forest ift(int width, int height, const Adjacency& adjacency, MapView<int32_t> seeds,
           int max_arc, Weight weight, Extend extend, Tiebreak tiebreak) {
    Forest f;
    f.cost = Map<int32_t>(width, height);
    f.root = Map<int32_t>(width, height);
    f.pred = Map<int32_t>(width, height);
    f.label = Map<int32_t>(width, height);
    const std::size_t n = static_cast<std::size_t>(width) * height;
    std::fill(f.cost.data.get(), f.cost.data.get() + n, kInfiniteCost);
    std::fill(f.root.data.get(), f.root.data.get() + n, -1);
    std::fill(f.pred.data.get(), f.pred.data.get() + n, -1);
    std::fill(f.label.data.get(), f.label.data.get() + n, 0);
    std::vector<unsigned char> feito(n, 0);

    const std::size_t baldes = static_cast<std::size_t>(std::max(0, max_arc)) + 1;
    std::vector<std::deque<int>> fila(baldes);
    std::size_t na_fila = 0;

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const int32_t s = seeds.at(x, y);
            if (s <= 0) continue;
            const int p = y * width + x;
            f.cost.data[p] = 0;
            f.root.data[p] = p;
            f.label.data[p] = s;
            fila[0].push_back(p);
            ++na_fila;
        }
    }

    int32_t atual = 0;
    while (na_fila > 0) {
        std::deque<int>& balde = fila[static_cast<std::size_t>(atual) % baldes];
        if (balde.empty()) {
            ++atual;
            continue;
        }
        const int p = tiebreak == Tiebreak::Fifo ? balde.front() : balde.back();
        if (tiebreak == Tiebreak::Fifo) balde.pop_front(); else balde.pop_back();
        --na_fila;
        // Remoção preguiçosa: quem baixou de custo entrou de novo noutro
        // balde, e a cópia velha só é descartada quando aparece.
        if (feito[p] || f.cost.data[p] != atual) {
            continue;
        }
        feito[p] = 1;
        ++f.conquered;
        const int px = p % width;
        const int py = p / width;
        for (const Adjacency::Offset& o : adjacency.offsets) {
            const int qx = px + o.dx;
            const int qy = py + o.dy;
            if (qx < 0 || qy < 0 || qx >= width || qy >= height) continue;
            const int q = qy * width + qx;
            if (feito[q]) continue;
            const int32_t novo = extend(atual, weight(p, q));
            if (novo < f.cost.data[q]) {
                f.cost.data[q] = novo;
                f.pred.data[q] = p;
                f.root.data[q] = f.root.data[p];
                f.label.data[q] = f.label.data[p];
                fila[static_cast<std::size_t>(novo) % baldes].push_back(q);
                ++na_fila;
            }
        }
    }
    return f;
}

enum class PathFunction { Fmax, Fsum };
enum class ArcWeight { Target, Mean, AbsDiff };

const char* path_function_name(PathFunction f);
const char* arc_weight_name(ArcWeight w);

// A IFT sobre a imagem: o escalar é quantizado em `levels` níveis entre o
// mínimo e o máximo dele, o peso do arco sai do nível no destino, da média
// dos dois lados ou da diferença absoluta, mais `base` por arco, e o custo
// estende por máximo ou por soma. Destino com fmax é o watershed por
// marcadores; diferença com fsum é distância geodésica pelo contraste.
Forest ift_on_image(MapView<float> image, MapView<int32_t> seeds, const Adjacency& adjacency,
                    PathFunction function, ArcWeight arc, int levels, int base,
                    Tiebreak tiebreak);
