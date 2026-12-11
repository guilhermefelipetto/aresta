#pragma once

#include <string>
#include <vector>

#include "graph.h"
#include "graph_algorithms.h"

struct App;

enum class GraphTool { Edit, Seed };
enum class GraphRun { Fmax, Fsum, Oift, Path, Cut, Tree, Components };

struct GraphWindow {
    bool open = false;
    Graph graph;
    char path[1024] = {};

    GraphTool tool = GraphTool::Edit;
    int seed_label = 1;
    int new_weight = 1;
    int selected_vertex = -1;
    int selected_edge = -1;
    int dragging = -1;
    int linking = -1;  // vértice de onde a aresta nova está saindo
    float pan_x = 40.0f;
    float pan_y = 40.0f;
    float zoom = 1.0f;
    float canvas_w = 0.0f;
    float canvas_h = 0.0f;
    bool fit_request = false;

    GraphRun run = GraphRun::Fmax;
    Tiebreak tiebreak = Tiebreak::Fifo;
    bool use_glip = true;
    int source = -1;
    int sink = -1;

    // Resultado da última execução. `stale` acende quando o grafo muda depois
    // dela, e o desenho deixa de mostrar o que não vale mais.
    bool has_result = false;
    bool stale = false;
    Forest forest;
    std::vector<int32_t> vertex_label;  // rótulo mostrado: o da glip, quando ela rodou
    std::vector<int> path_vertices;
    GraphCut cut;
    std::vector<int> tree_edges;
    int step = 0;  // quantos vértices já saíram da fila no passo a passo
    std::string note;
    std::string error;
};

void draw_graph_window(GraphWindow& window, App& app);

void open_graph_file(GraphWindow& window, const std::string& path);

// A figura do grafo como está desenhado, com o resultado por cima.
bool write_graph_svg(const GraphWindow& window, const std::string& path, std::string* error);
