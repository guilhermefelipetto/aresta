#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "adjacency.h"
#include "ift.h"
#include "map.h"

// Grafo como objeto, não como a vizinhança implícita dos pixels. É o modelo da
// glip: arcos dirigidos com peso inteiro, e peso inteiro também no vértice.
// Grafo não dirigido guarda cada aresta uma vez e vale nos dois sentidos.
struct Graph {
    struct Vertex {
        float x = 0.0f;
        float y = 0.0f;
        int32_t weight = 0;
        int32_t label = 0;  // semente: 0 é nenhuma, como no estágio de sementes
    };
    struct Edge {
        int32_t from = 0;
        int32_t to = 0;
        int32_t weight = 0;
    };

    bool directed = false;
    // Grafo tirado de imagem: o vértice i é o pixel (i % largura, i / largura)
    // e a posição não precisa ir pro arquivo binário.
    int grid_width = 0;
    int grid_height = 0;
    std::vector<Vertex> vertices;
    // A ordem importa: é a ordem em que o algoritmo visita os vizinhos, e com
    // ela o desempate FIFO.
    std::vector<Edge> edges;
};

// Lê os dois formatos; o binário se reconhece pelos primeiros bytes.
bool read_graph(const std::string& path, Graph* out, std::string* error);

// Texto pra grafo de estudo, que se edita e se compara em diff; binário pra
// grafo de imagem, com milhões de vértices.
bool write_graph_text(const Graph& graph, const std::string& path, std::string* error);
bool write_graph_binary(const Graph& graph, const std::string& path, std::string* error);

// O grafo implícito da IFT, escrito por extenso: um vértice por pixel, com o
// nível dele de peso, e um arco por vizinho na ordem da adjacência, pesado
// como no estágio IFT.
Graph graph_from_levels(const std::vector<int32_t>& level, int width, int height,
                        const Adjacency& adjacency, ArcWeight arc, int base);

// aresta grafo entrada saida: imagem pra grafo, ou de um formato pro outro.
int run_graph_cli(int argc, char** argv);
