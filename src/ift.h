#pragma once

#include <algorithm>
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
    // Quantos pixels saíram da fila na última execução. Na diferencial é o
    // tamanho da região que foi refeita.
    long long conquered = 0;
    // Ordem em que os pixels saíram da fila, pro passo a passo. Só é gravada
    // quando pedida.
    bool record_order = false;
    std::vector<int> order;
};

constexpr int32_t kInfiniteCost = INT32_MAX;

// FIFO e LIFO decidem quem sai primeiro entre os de mesmo custo. Com fmax em
// platô isso muda a fronteira, então é parâmetro e não detalhe.
enum class Tiebreak { Fifo, Lifo };

struct SeedChange {
    int pixel;
    int32_t label;
};

Forest empty_forest(int width, int height);

// O motor. Cada algoritmo da família entra com duas funções:
// `weight(p, q)` dá o peso inteiro do arco, entre 0 e `max_arc`, e
// `extend(custo, peso)` estende o custo do caminho até p pelo arco (p, q).
// A extensão não pode pular mais que `max_arc` acima do custo de partida, o
// que deixa a fila ser circular com max_arc + 1 baldes, O(1) por operação.
// Pode descer, como na OIFT, em que o custo é só o peso do último arco: aí o
// custo nunca passa de max_arc, a fila não dá a volta e o nível atual recua
// até quem entrou abaixo dele.
//
// A mesma função faz a IFT do zero e a diferencial. Do zero é a floresta vazia
// com todas as sementes em `added`. Na diferencial, `removed` são raízes que
// deixaram de ser semente: a árvore inteira de cada uma volta a custo
// infinito e a fronteira dela entra na fila com o custo que já tinha, pra as
// árvores vizinhas reconquistarem o espaço. Semente que só trocou de rótulo
// vem nas duas listas.
//
// `vizinhos(p, visita)` chama visita(q) pra cada vizinho de p, na ordem que o
// desempate FIFO vai seguir. Na imagem é a adjacência sobre a grade; no grafo
// em arquivo, a lista de arcos.
//
// `follow_children` é a regra da diferencial em que o filho segue o pai mesmo
// sem baixar de custo. Do zero ela só dispara com arco paralelo, dois arcos
// de p pra q, e aí faria o segundo sobrescrever o primeiro; o grafo em arquivo
// pode ter isso e desliga.
template <class Neighbors, class Weight, class Extend>
void ift_update_with(Forest& f, Neighbors vizinhos, const std::vector<int>& removed,
                     const std::vector<SeedChange>& added, int max_arc, Weight weight,
                     Extend extend, Tiebreak tiebreak, bool follow_children = true) {
    const std::size_t n = f.cost.count();
    int32_t* cost = f.cost.data.get();
    int32_t* root = f.root.data.get();
    int32_t* pred = f.pred.data.get();
    int32_t* label = f.label.data.get();

    // Entrada inicial da fila, com custo qualquer. A fila circular só aceita
    // até max_arc acima do nível atual, então essas esperam ordenadas e vão
    // sendo despejadas conforme o nível sobe.
    std::vector<std::pair<int32_t, int>> pendentes;

    if (!removed.empty()) {
        std::vector<unsigned char> tirado(n, 0);
        std::vector<int> pilha;
        for (int r : removed) {
            if (r >= 0 && static_cast<std::size_t>(r) < n && root[r] == r && !tirado[r]) {
                tirado[r] = 1;
                pilha.push_back(r);
            }
        }
        // A árvore se acha descendo pelos filhos, que são os vizinhos cujo
        // predecessor é o pixel; varrer a imagem atrás da raiz custaria tudo.
        std::vector<int> arvore;
        while (!pilha.empty()) {
            const int p = pilha.back();
            pilha.pop_back();
            arvore.push_back(p);
            vizinhos(p, [&](int q) {
                if (!tirado[q] && pred[q] == p) {
                    tirado[q] = 1;
                    pilha.push_back(q);
                }
            });
        }
        std::vector<unsigned char> na_fronteira(n, 0);
        for (int p : arvore) {
            vizinhos(p, [&](int q) {
                if (!tirado[q] && !na_fronteira[q] && cost[q] != kInfiniteCost) {
                    na_fronteira[q] = 1;
                    pendentes.push_back({cost[q], q});
                }
            });
        }
        for (int p : arvore) {
            cost[p] = kInfiniteCost;
            root[p] = -1;
            pred[p] = -1;
            label[p] = 0;
        }
    }

    for (const SeedChange& s : added) {
        if (s.pixel < 0 || static_cast<std::size_t>(s.pixel) >= n || s.label <= 0) continue;
        cost[s.pixel] = 0;
        root[s.pixel] = s.pixel;
        pred[s.pixel] = -1;
        label[s.pixel] = s.label;
        pendentes.push_back({0, s.pixel});
    }
    // Estável, pra entre iguais valer a ordem de chegada, que é o FIFO.
    std::stable_sort(pendentes.begin(), pendentes.end(),
                     [](const auto& a, const auto& b) { return a.first < b.first; });

    const std::size_t baldes = static_cast<std::size_t>(std::max(0, max_arc)) + 1;
    std::vector<std::deque<int>> fila(baldes);
    std::vector<unsigned char> feito(n, 0);
    std::size_t na_fila = 0;
    std::size_t proximo = 0;
    f.conquered = 0;

    int32_t atual = pendentes.empty() ? 0 : pendentes.front().first;
    const auto empurrar = [&](int32_t c, int p) {
        fila[static_cast<std::size_t>(c) % baldes].push_back(p);
        ++na_fila;
        atual = std::min(atual, c);
    };

    for (;;) {
        if (na_fila == 0) {
            if (proximo >= pendentes.size()) break;
            atual = std::max(atual, pendentes[proximo].first);
        }
        while (proximo < pendentes.size()
               && static_cast<long long>(pendentes[proximo].first) <= static_cast<long long>(atual) + max_arc) {
            empurrar(pendentes[proximo].first, pendentes[proximo].second);
            ++proximo;
        }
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
        if (feito[p] || cost[p] != atual) {
            continue;
        }
        feito[p] = 1;
        ++f.conquered;
        if (f.record_order) f.order.push_back(p);
        vizinhos(p, [&](int q) {
            if (follow_children && pred[q] == p) {
                // Filho de p segue p mesmo sem baixar de custo: é por aqui que
                // o rótulo novo desce pela árvore. Se o filho já tinha saído
                // da fila nesse nível, com o rótulo velho, ele volta.
                const int32_t novo = extend(atual, weight(p, q));
                if (novo != cost[q] || label[q] != label[p] || root[q] != root[p]) {
                    cost[q] = novo;
                    label[q] = label[p];
                    root[q] = root[p];
                    feito[q] = 0;
                    empurrar(novo, q);
                }
                return;
            }
            if (feito[q]) return;
            const int32_t novo = extend(atual, weight(p, q));
            if (novo < cost[q]) {
                cost[q] = novo;
                pred[q] = p;
                root[q] = root[p];
                label[q] = label[p];
                empurrar(novo, q);
            }
        });
    }
}

template <class Weight, class Extend>
void ift_update(Forest& f, const Adjacency& adjacency, const std::vector<int>& removed,
                const std::vector<SeedChange>& added, int max_arc, Weight weight, Extend extend,
                Tiebreak tiebreak) {
    const int width = f.cost.width;
    const int height = f.cost.height;
    const auto vizinhos = [&](int p, auto&& visita) {
        const int px = p % width;
        const int py = p / width;
        for (const Adjacency::Offset& o : adjacency.offsets) {
            const int qx = px + o.dx;
            const int qy = py + o.dy;
            if (qx >= 0 && qy >= 0 && qx < width && qy < height) {
                visita(qy * width + qx);
            }
        }
    };
    ift_update_with(f, vizinhos, removed, added, max_arc, weight, extend, tiebreak);
}

template <class Weight, class Extend>
Forest ift(int width, int height, const Adjacency& adjacency, MapView<int32_t> seeds,
           int max_arc, Weight weight, Extend extend, Tiebreak tiebreak) {
    Forest f = empty_forest(width, height);
    std::vector<SeedChange> sementes;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            if (seeds.at(x, y) > 0) sementes.push_back({y * width + x, seeds.at(x, y)});
        }
    }
    ift_update(f, adjacency, {}, sementes, max_arc, weight, extend, tiebreak);
    return f;
}

// OIFT é a IFT orientada do Miranda e Mansilla: o custo é o peso do último
// arco, orientado sempre do objeto pro fundo, e o rótulo 1 é o objeto. Ela não
// passa pelo ImageCost: tem entrada de intensidade própria, ver `oift`.
enum class PathFunction { Fmax, Fsum, Oift };
enum class ArcWeight { Target, Mean, AbsDiff, Sum };

const char* path_function_name(PathFunction f);
const char* arc_weight_name(ArcWeight w);

// O escalar quantizado em `levels` níveis entre o mínimo e o máximo dele.
std::vector<int32_t> quantize_levels(MapView<float> image, int levels);

struct ImageCost {
    PathFunction function = PathFunction::Fmax;
    ArcWeight arc = ArcWeight::Target;
    int levels = 1024;
    int base = 0;
};

// Peso do arco de p pra q sobre os níveis. Diferença com base 1 é o grafo
// ByEuclideanDistance da glip, e soma com base 1 é o ByWeightImage.
int32_t arc_weight(const std::vector<int32_t>& level, ArcWeight arc, int base, int p, int q);
int max_arc_weight(ArcWeight arc, int levels, int base);

// A IFT sobre a imagem: o peso do arco sai do nível no destino, da média dos
// dois lados ou da diferença absoluta, mais `base` por arco, e o custo estende
// por máximo ou por soma. Destino com fmax é o watershed por marcadores;
// diferença com fsum é distância geodésica pelo contraste.
void ift_update_on_levels(Forest& f, const std::vector<int32_t>& level, const ImageCost& c,
                          const Adjacency& adjacency, const std::vector<int>& removed,
                          const std::vector<SeedChange>& added, Tiebreak tiebreak);

Forest ift_on_image(MapView<float> image, MapView<int32_t> seeds, const Adjacency& adjacency,
                    PathFunction function, ArcWeight arc, int levels, int base,
                    Tiebreak tiebreak);

// Peso do arco de p pra q na OIFT, na convenção da glip: a soma dos pesos das
// duas pontas, multiplicada por (1 + per/100) quando a intensidade desce de p
// pra q e por (1 - per/100) quando sobe, truncado pra inteiro. `object` diz se
// p está na árvore do objeto; na de fundo a polaridade troca de sinal, que é o
// mesmo que medir o arco ao contrário. Per vai de -100 a 100: positivo prefere
// objeto claro sobre fundo escuro, zero é a IFT-SC.
int32_t oift_weight(const std::vector<int32_t>& weight, const std::vector<int32_t>& intensity,
                    float percent, bool object, int p, int q);

Forest oift(int width, int height, const std::vector<int32_t>& weight,
            const std::vector<int32_t>& intensity, float percent, MapView<int32_t> seeds,
            const Adjacency& adjacency, Tiebreak tiebreak);

// O que a OIFT maximiza: o menor peso entre os arcos que saem do objeto
// (rótulo 1) pro resto. -1 quando não há arco assim.
long long oift_energy(MapView<int32_t> label, const std::vector<int32_t>& weight,
                      const std::vector<int32_t>& intensity, float percent,
                      const Adjacency& adjacency);

// O que muda entre dois mapas de sementes: raiz que saiu ou trocou de rótulo,
// e semente que entrou ou trocou.
void seed_changes(MapView<int32_t> before, MapView<int32_t> after, std::vector<int>& removed,
                  std::vector<SeedChange>& added);
