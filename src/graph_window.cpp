#include "graph_window.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <numbers>

#include <imgui.h>

#include "app.h"
#include "dialog.h"
#include "glip_bridge.h"
#include "value.h"

namespace {

// Acima disso o desenho vira borrão e cada quadro custaria caro; grafo de
// imagem roda, mas não aparece.
constexpr std::size_t kMaxDrawn = 5000;

struct Rgb {
    unsigned char r = 0, g = 0, b = 0;
};

Rgb cor_rotulo(int32_t label) {
    Rgb c;
    unsigned char v[3];
    label_color(label, v);
    c.r = v[0];
    c.g = v[1];
    c.b = v[2];
    return c;
}

bool roda_ift(GraphRun r) {
    return r == GraphRun::Fmax || r == GraphRun::Fsum || r == GraphRun::Oift;
}

bool tem_passos(const GraphWindow& w) {
    return w.has_result && (roda_ift(w.run) || w.run == GraphRun::Path);
}

// Posição de cada vértice na ordem de saída da fila; quem não saiu fica no fim.
std::vector<int> ordem_de(const GraphWindow& w) {
    std::vector<int> o(w.graph.vertices.size(), INT_MAX);
    if (!tem_passos(w)) return o;
    for (std::size_t i = 0; i < w.forest.order.size(); ++i) {
        o[static_cast<std::size_t>(w.forest.order[i])] = static_cast<int>(i);
    }
    return o;
}

// O que pintar em cada vértice e aresta, igual na tela e no SVG.
struct Estilo {
    std::vector<Rgb> vertice;
    std::vector<bool> conquistado;
    std::vector<int> destaque;  // por aresta: 0 nada, 1 floresta/caminho/árvore, 2 corte
};

Estilo estilo(const GraphWindow& w) {
    const Graph& g = w.graph;
    Estilo e;
    const Rgb neutro{150, 150, 150};
    e.vertice.assign(g.vertices.size(), neutro);
    e.conquistado.assign(g.vertices.size(), false);
    e.destaque.assign(g.edges.size(), 0);
    const bool resultado = w.has_result && !w.stale;
    if (!resultado) {
        for (std::size_t i = 0; i < g.vertices.size(); ++i) {
            if (g.vertices[i].label > 0) e.vertice[i] = cor_rotulo(g.vertices[i].label);
        }
        return e;
    }
    const std::vector<int> ordem = ordem_de(w);
    const Rgb apagado{70, 70, 70};
    switch (w.run) {
        case GraphRun::Fmax:
        case GraphRun::Fsum:
        case GraphRun::Oift:
        case GraphRun::Path:
            for (std::size_t i = 0; i < g.vertices.size(); ++i) {
                e.conquistado[i] = ordem[i] < w.step;
                const int32_t l = w.run == GraphRun::Path ? 1 : w.vertex_label[i];
                e.vertice[i] = e.conquistado[i] && l > 0 ? cor_rotulo(l) : apagado;
            }
            for (std::size_t k = 0; k < g.edges.size(); ++k) {
                const int a = g.edges[k].from;
                const int b = g.edges[k].to;
                const bool arco = (w.forest.pred.data[b] == a && ordem[static_cast<std::size_t>(b)] < w.step)
                                  || (w.forest.pred.data[a] == b && ordem[static_cast<std::size_t>(a)] < w.step);
                if (w.run != GraphRun::Path && arco) e.destaque[k] = 1;
            }
            if (w.run == GraphRun::Path) {
                for (std::size_t i = 1; i < w.path_vertices.size(); ++i) {
                    const int a = w.path_vertices[i - 1];
                    const int b = w.path_vertices[i];
                    if (ordem[static_cast<std::size_t>(b)] >= w.step) break;
                    for (std::size_t k = 0; k < g.edges.size(); ++k) {
                        const Graph::Edge& ed = g.edges[k];
                        if (ed.from == a && ed.to == b && ed.weight == w.forest.cost.data[b] - w.forest.cost.data[a]) {
                            e.destaque[k] = 1;
                            break;
                        }
                        if (!g.directed && ed.from == b && ed.to == a
                            && ed.weight == w.forest.cost.data[b] - w.forest.cost.data[a]) {
                            e.destaque[k] = 1;
                            break;
                        }
                    }
                }
            }
            break;
        case GraphRun::Cut:
            for (std::size_t i = 0; i < g.vertices.size(); ++i) {
                e.vertice[i] = cor_rotulo(w.cut.source_side[i] ? 1 : 2);
            }
            for (int k : w.cut.edges) e.destaque[static_cast<std::size_t>(k)] = 2;
            break;
        case GraphRun::Tree:
            for (int k : w.tree_edges) e.destaque[static_cast<std::size_t>(k)] = 1;
            break;
        case GraphRun::Components:
            for (std::size_t i = 0; i < g.vertices.size(); ++i) e.vertice[i] = cor_rotulo(w.vertex_label[i]);
            break;
    }
    return e;
}

void marcar_mudanca(GraphWindow& w) {
    if (w.has_result) w.stale = true;
}

void remover_vertice(GraphWindow& w, int v) {
    Graph& g = w.graph;
    std::vector<Graph::Edge> restantes;
    for (Graph::Edge e : g.edges) {
        if (e.from == v || e.to == v) continue;
        if (e.from > v) --e.from;
        if (e.to > v) --e.to;
        restantes.push_back(e);
    }
    g.edges = std::move(restantes);
    g.vertices.erase(g.vertices.begin() + v);
    const auto ajusta = [v](int& i) { i = i == v ? -1 : (i > v ? i - 1 : i); };
    ajusta(w.source);
    ajusta(w.sink);
    w.selected_vertex = -1;
    w.selected_edge = -1;
    g.grid_width = g.grid_height = 0;
    marcar_mudanca(w);
}

void em_circulo(GraphWindow& w) {
    const std::size_t n = w.graph.vertices.size();
    const float raio = std::max(120.0f, static_cast<float>(n) * 40.0f / (2.0f * std::numbers::pi_v<float>));
    for (std::size_t i = 0; i < n; ++i) {
        const float a = 2.0f * std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(n)
                        - std::numbers::pi_v<float> / 2.0f;
        w.graph.vertices[i].x = raio + raio * std::cos(a);
        w.graph.vertices[i].y = raio + raio * std::sin(a);
    }
    w.graph.grid_width = w.graph.grid_height = 0;
    w.fit_request = true;
}

// Fruchterman-Reingold, partindo da posição atual: rodar de novo continua
// de onde parou em vez de embaralhar.
void por_forcas(GraphWindow& w) {
    Graph& g = w.graph;
    const std::size_t n = g.vertices.size();
    if (n < 2) return;
    const float lado = 60.0f * std::sqrt(static_cast<float>(n));
    const float k = lado / std::sqrt(static_cast<float>(n));
    float temperatura = lado / 10.0f;
    std::vector<float> dx(n), dy(n);
    for (int it = 0; it < 300; ++it) {
        std::fill(dx.begin(), dx.end(), 0.0f);
        std::fill(dy.begin(), dy.end(), 0.0f);
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t j = i + 1; j < n; ++j) {
                float ex = g.vertices[i].x - g.vertices[j].x;
                float ey = g.vertices[i].y - g.vertices[j].y;
                float d = std::sqrt(ex * ex + ey * ey);
                if (d < 0.01f) {
                    // Dois no mesmo lugar: empurra pra lados conhecidos.
                    ex = static_cast<float>(i) - static_cast<float>(j);
                    ey = 1.0f;
                    d = std::sqrt(ex * ex + ey * ey);
                }
                const float f = k * k / d;
                dx[i] += ex / d * f;
                dy[i] += ey / d * f;
                dx[j] -= ex / d * f;
                dy[j] -= ey / d * f;
            }
        }
        for (const Graph::Edge& e : g.edges) {
            const auto a = static_cast<std::size_t>(e.from);
            const auto b = static_cast<std::size_t>(e.to);
            if (a == b) continue;
            const float ex = g.vertices[a].x - g.vertices[b].x;
            const float ey = g.vertices[a].y - g.vertices[b].y;
            const float d = std::max(0.01f, std::sqrt(ex * ex + ey * ey));
            const float f = d * d / k;
            dx[a] -= ex / d * f;
            dy[a] -= ey / d * f;
            dx[b] += ex / d * f;
            dy[b] += ey / d * f;
        }
        for (std::size_t i = 0; i < n; ++i) {
            const float d = std::max(0.01f, std::sqrt(dx[i] * dx[i] + dy[i] * dy[i]));
            const float passo = std::min(d, temperatura);
            g.vertices[i].x += dx[i] / d * passo;
            g.vertices[i].y += dy[i] / d * passo;
        }
        temperatura *= 0.985f;
    }
    g.grid_width = g.grid_height = 0;
    w.fit_request = true;
}

void enquadrar(GraphWindow& w) {
    const Graph& g = w.graph;
    if (g.vertices.empty() || w.canvas_w <= 0.0f) return;
    float x0 = g.vertices[0].x, x1 = x0, y0 = g.vertices[0].y, y1 = y0;
    for (const Graph::Vertex& v : g.vertices) {
        x0 = std::min(x0, v.x);
        x1 = std::max(x1, v.x);
        y0 = std::min(y0, v.y);
        y1 = std::max(y1, v.y);
    }
    const float margem = 40.0f;
    const float sx = (w.canvas_w - 2.0f * margem) / std::max(1.0f, x1 - x0);
    const float sy = (w.canvas_h - 2.0f * margem) / std::max(1.0f, y1 - y0);
    w.zoom = std::clamp(std::min(sx, sy), 0.05f, 4.0f);
    w.pan_x = (w.canvas_w - (x1 - x0) * w.zoom) / 2.0f - x0 * w.zoom;
    w.pan_y = (w.canvas_h - (y1 - y0) * w.zoom) / 2.0f - y0 * w.zoom;
}

void rodar(GraphWindow& w) {
    const Graph& g = w.graph;
    w.has_result = false;
    w.stale = false;
    w.error.clear();
    w.note.clear();
    w.path_vertices.clear();
    w.tree_edges.clear();
    w.vertex_label.clear();
    w.forest = Forest{};
    char aviso[256];
    if (g.vertices.empty()) {
        w.error = "o grafo está vazio";
        return;
    }
    if (roda_ift(w.run) || w.run == GraphRun::Path) {
        const PathFunction fn = w.run == GraphRun::Fmax   ? PathFunction::Fmax
                                : w.run == GraphRun::Oift ? PathFunction::Oift
                                                          : PathFunction::Fsum;
        std::vector<int32_t> sementes = graph_seeds(g);
        if (w.run == GraphRun::Path) {
            if (w.source < 0 || w.sink < 0) {
                w.error = "escolha a fonte e o sumidouro no vértice selecionado";
                return;
            }
            std::fill(sementes.begin(), sementes.end(), 0);
            sementes[static_cast<std::size_t>(w.source)] = 1;
        } else if (std::none_of(sementes.begin(), sementes.end(), [](int32_t s) { return s > 0; })) {
            w.error = "marque sementes com a ferramenta de sementes";
            return;
        }
        const Tiebreak empate = w.run == GraphRun::Path ? Tiebreak::Fifo : w.tiebreak;
        if (!graph_ift(g, sementes, fn, empate, true, &w.forest, &w.error)) return;
        w.vertex_label.assign(w.forest.label.data.get(), w.forest.label.data.get() + g.vertices.size());
        w.step = static_cast<int>(w.forest.order.size());
        if (w.run == GraphRun::Path) {
            w.path_vertices = graph_path(w.forest, w.sink);
            if (w.path_vertices.empty()) {
                std::snprintf(aviso, sizeof(aviso), "o sumidouro não é alcançável da fonte");
            } else {
                std::snprintf(aviso, sizeof(aviso), "caminho de %zu arestas, custo %d",
                              w.path_vertices.size() - 1, w.forest.cost.data[w.sink]);
            }
            w.note = aviso;
        } else {
            std::snprintf(aviso, sizeof(aviso), "%s do aresta: %lld de %zu vértices alcançados",
                          path_function_name(fn), w.forest.conquered, g.vertices.size());
            w.note = aviso;
            // A glip devolve só rótulo (e custo, na fmax): o passo a passo e o
            // predecessor vêm da nossa, e aqui se confere que as duas batem.
            if (glip_available() && w.use_glip && empate == Tiebreak::Fifo && fn != PathFunction::Fsum) {
                std::vector<int32_t> rotulo, custo;
                glip_graph_ift(g, sementes, fn, &rotulo, &custo);
                long long diferem = 0;
                for (std::size_t p = 0; p < rotulo.size(); ++p) {
                    const int32_t a = w.vertex_label[p];
                    diferem += fn == PathFunction::Oift
                                   ? ((a == 1) != (rotulo[p] == 1) || (a > 0) != (rotulo[p] > 0))
                                   : (a != rotulo[p] || w.forest.cost.data[p] != custo[p]);
                }
                w.vertex_label = rotulo;
                if (diferem == 0) {
                    std::snprintf(aviso, sizeof(aviso),
                                  "rótulo da glip; o passo a passo é o da nossa, que bate com ela");
                } else {
                    std::snprintf(aviso, sizeof(aviso),
                                  "rótulo da glip, que difere da nossa em %lld vértices", diferem);
                }
                w.note = aviso;
            }
        }
    } else if (w.run == GraphRun::Cut) {
        if (!graph_min_cut(g, w.source, w.sink, &w.cut, &w.error)) return;
        std::snprintf(aviso, sizeof(aviso), "fluxo máximo %lld, %zu arestas no corte", w.cut.flow,
                      w.cut.edges.size());
        w.note = aviso;
    } else if (w.run == GraphRun::Tree) {
        long long total = 0;
        w.tree_edges = graph_mst(g, &total);
        std::snprintf(aviso, sizeof(aviso), "%zu arestas, peso total %lld%s", w.tree_edges.size(),
                      total, w.tree_edges.size() + 1 < g.vertices.size() ? " (floresta: o grafo não é conexo)" : "");
        w.note = aviso;
    } else {
        int k = 0;
        w.vertex_label = graph_components(g, &k);
        std::snprintf(aviso, sizeof(aviso), "%d componentes", k);
        w.note = aviso;
    }
    w.has_result = true;
}

const std::vector<FileFilter> kFiltros = {{"Grafo", {"*.grafo", "*.grafob"}}};

void abrir(GraphWindow& w, const std::string& caminho);

}  // namespace

void open_graph_file(GraphWindow& w, const std::string& caminho) { abrir(w, caminho); }

namespace {

void abrir(GraphWindow& w, const std::string& caminho) {
    Graph g;
    if (!read_graph(caminho, &g, &w.error)) return;
    w.graph = std::move(g);
    std::snprintf(w.path, sizeof(w.path), "%s", caminho.c_str());
    w.selected_vertex = w.selected_edge = w.source = w.sink = -1;
    w.has_result = false;
    w.error.clear();
    w.fit_request = true;
}

void salvar(GraphWindow& w, const std::string& caminho) {
    const bool texto = caminho.size() < 7 || caminho.compare(caminho.size() - 7, 7, ".grafob") != 0;
    const bool ok = texto ? write_graph_text(w.graph, caminho, &w.error)
                          : write_graph_binary(w.graph, caminho, &w.error);
    if (ok) {
        std::snprintf(w.path, sizeof(w.path), "%s", caminho.c_str());
        w.error.clear();
    }
}

float raio_vertice(const GraphWindow& w) { return std::clamp(11.0f * w.zoom, 4.0f, 22.0f); }

float distancia_segmento(ImVec2 p, ImVec2 a, ImVec2 b) {
    const float vx = b.x - a.x, vy = b.y - a.y;
    const float l = vx * vx + vy * vy;
    float t = l > 0.0f ? ((p.x - a.x) * vx + (p.y - a.y) * vy) / l : 0.0f;
    t = std::clamp(t, 0.0f, 1.0f);
    const float dx = a.x + t * vx - p.x, dy = a.y + t * vy - p.y;
    return std::sqrt(dx * dx + dy * dy);
}

void painel(GraphWindow& w) {
    Graph& g = w.graph;
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##arquivo", "arquivo .grafo ou .grafob", w.path, sizeof(w.path));
    if (ImGui::Button("Abrir")) {
        std::string escolhido;
        if (pick_open_file("Abrir grafo", w.path, kFiltros, &escolhido) == PickResult::Chose) abrir(w, escolhido);
        else if (w.path[0]) abrir(w, w.path);
    }
    ImGui::SameLine();
    if (ImGui::Button("Salvar")) {
        std::string escolhido;
        const PickResult r = pick_save_file("Salvar grafo", w.path[0] ? w.path : "grafo.grafo", kFiltros, &escolhido);
        if (r == PickResult::Chose) salvar(w, escolhido);
        else if (r == PickResult::Unavailable && w.path[0]) salvar(w, w.path);
    }
    ImGui::SameLine();
    if (ImGui::Button("Novo")) {
        w.graph = Graph{};
        w.path[0] = '\0';
        w.selected_vertex = w.selected_edge = w.source = w.sink = -1;
        w.has_result = false;
    }
    if (ImGui::Checkbox("dirigido", &g.directed)) marcar_mudanca(w);
    ImGui::TextDisabled("%zu vértices, %zu arestas", g.vertices.size(), g.edges.size());
    ImGui::Separator();

    int ferramenta = static_cast<int>(w.tool);
    ImGui::RadioButton("editar", &ferramenta, 0);
    ImGui::SameLine();
    ImGui::RadioButton("sementes", &ferramenta, 1);
    w.tool = static_cast<GraphTool>(ferramenta);
    if (w.tool == GraphTool::Edit) {
        ImGui::TextDisabled("clique cria, arrasta move;\nbotão direito liga; Delete apaga");
        ImGui::SetNextItemWidth(-45.0f);
        ImGui::InputInt("##peso", &w.new_weight);
        ImGui::SameLine();
        ImGui::TextDisabled("peso");
    } else {
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::SliderInt("##rot", &w.seed_label, 0, 6, w.seed_label == 0 ? "apaga" : "rótulo %d");
        ImGui::TextDisabled("1 é o objeto na OIFT");
    }
    ImGui::Separator();

    if (w.selected_vertex >= 0 && w.selected_vertex < static_cast<int>(g.vertices.size())) {
        Graph::Vertex& v = g.vertices[static_cast<std::size_t>(w.selected_vertex)];
        ImGui::Text("vértice %d", w.selected_vertex);
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::InputInt("##vp", &v.weight)) marcar_mudanca(w);
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::SliderInt("##vr", &v.label, 0, 6, v.label == 0 ? "sem semente" : "semente %d")) marcar_mudanca(w);
        if (ImGui::Button("fonte")) w.source = w.selected_vertex;
        ImGui::SameLine();
        if (ImGui::Button("sumidouro")) w.sink = w.selected_vertex;
    } else if (w.selected_edge >= 0 && w.selected_edge < static_cast<int>(g.edges.size())) {
        Graph::Edge& e = g.edges[static_cast<std::size_t>(w.selected_edge)];
        ImGui::Text("aresta %d: %d %s %d", w.selected_edge, e.from, g.directed ? "->" : "--", e.to);
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::InputInt("##ep", &e.weight)) marcar_mudanca(w);
        if (g.directed && ImGui::Button("inverter")) {
            std::swap(e.from, e.to);
            marcar_mudanca(w);
        }
    } else {
        ImGui::TextDisabled("nada selecionado");
    }
    ImGui::TextDisabled("fonte %d, sumidouro %d", w.source, w.sink);
    if (ImGui::Button("círculo")) em_circulo(w);
    ImGui::SameLine();
    if (ImGui::Button("forças")) por_forcas(w);
    ImGui::SameLine();
    if (ImGui::Button("enquadrar")) w.fit_request = true;
    ImGui::Separator();

    int qual = static_cast<int>(w.run);
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::Combo("##alg", &qual,
                     "IFT fmax\0IFT fsum\0OIFT\0caminho mínimo\0corte mínimo\0árvore geradora\0"
                     "componentes\0")) {
        w.run = static_cast<GraphRun>(qual);
        w.has_result = false;
    }
    if (roda_ift(w.run)) {
        int empate = static_cast<int>(w.tiebreak);
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::Combo("##emp", &empate, "empate FIFO\0empate LIFO\0")) w.tiebreak = static_cast<Tiebreak>(empate);
    }
    if (w.run == GraphRun::Oift) ImGui::TextDisabled("a polaridade vai nos pesos dos arcos");
    if (glip_available() && (w.run == GraphRun::Fmax || w.run == GraphRun::Oift)) {
        ImGui::Checkbox("usar a da glip", &w.use_glip);
    }
    if (ImGui::Button("Rodar", ImVec2(-1.0f, 0.0f))) rodar(w);
    if (!w.error.empty()) ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.4f, 1.0f), "%s", w.error.c_str());
    if (w.has_result) {
        ImGui::TextWrapped("%s", w.note.c_str());
        if (w.stale) ImGui::TextDisabled("o grafo mudou; rode de novo");
    }
    if (tem_passos(w) && !w.stale) {
        const int total = static_cast<int>(w.forest.order.size());
        if (ImGui::Button("<")) w.step = std::max(0, w.step - 1);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-30.0f);
        ImGui::SliderInt("##passo", &w.step, 0, total, "passo %d");
        ImGui::SameLine();
        if (ImGui::Button(">")) w.step = std::min(total, w.step + 1);
        if (w.step > 0 && w.step <= total) {
            const int v = w.forest.order[static_cast<std::size_t>(w.step - 1)];
            ImGui::TextDisabled("saiu da fila: %d, custo %d", v, w.forest.cost.data[v]);
        }
    }
    ImGui::Separator();
    if (ImGui::Button("Exportar SVG")) {
        std::string escolhido;
        if (pick_save_file("Exportar figura", "grafo.svg", {{"SVG", {"*.svg"}}}, &escolhido) == PickResult::Chose) {
            if (!write_graph_svg(w, escolhido, &w.error)) return;
        }
    }
}

void canvas(GraphWindow& w) {
    Graph& g = w.graph;
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const ImVec2 tam = ImGui::GetContentRegionAvail();
    w.canvas_w = tam.x;
    w.canvas_h = tam.y;
    if (w.fit_request) {
        enquadrar(w);
        w.fit_request = false;
    }
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(o, ImVec2(o.x + tam.x, o.y + tam.y), IM_COL32(24, 24, 28, 255));
    ImGui::InvisibleButton("##canvas", ImVec2(std::max(tam.x, 1.0f), std::max(tam.y, 1.0f)),
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight
                               | ImGuiButtonFlags_MouseButtonMiddle);
    const bool sobre = ImGui::IsItemHovered();

    if (g.vertices.size() > kMaxDrawn) {
        char t[128];
        std::snprintf(t, sizeof(t), "%zu vértices: grande demais pra desenhar, mas roda", g.vertices.size());
        d->AddText(ImVec2(o.x + 12.0f, o.y + 12.0f), IM_COL32(200, 200, 200, 255), t);
        return;
    }

    ImGuiIO& io = ImGui::GetIO();
    const auto na_tela = [&](const Graph::Vertex& v) {
        return ImVec2(o.x + w.pan_x + v.x * w.zoom, o.y + w.pan_y + v.y * w.zoom);
    };
    const float r = raio_vertice(w);
    const ImVec2 mouse = io.MousePos;
    int sob_mouse = -1;
    for (int i = static_cast<int>(g.vertices.size()) - 1; i >= 0 && sobre; --i) {
        const ImVec2 p = na_tela(g.vertices[static_cast<std::size_t>(i)]);
        if ((p.x - mouse.x) * (p.x - mouse.x) + (p.y - mouse.y) * (p.y - mouse.y) <= (r + 3.0f) * (r + 3.0f)) {
            sob_mouse = i;
            break;
        }
    }
    int aresta_sob = -1;
    if (sobre && sob_mouse < 0) {
        for (std::size_t k = 0; k < g.edges.size(); ++k) {
            const ImVec2 a = na_tela(g.vertices[static_cast<std::size_t>(g.edges[k].from)]);
            const ImVec2 b = na_tela(g.vertices[static_cast<std::size_t>(g.edges[k].to)]);
            if (distancia_segmento(mouse, a, b) < 5.0f) {
                aresta_sob = static_cast<int>(k);
                break;
            }
        }
    }

    if (sobre && io.MouseWheel != 0.0f) {
        const float gx = (mouse.x - o.x - w.pan_x) / w.zoom;
        const float gy = (mouse.y - o.y - w.pan_y) / w.zoom;
        w.zoom = std::clamp(w.zoom * std::pow(1.15f, io.MouseWheel), 0.05f, 8.0f);
        w.pan_x = mouse.x - o.x - gx * w.zoom;
        w.pan_y = mouse.y - o.y - gy * w.zoom;
    }
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) {
        w.pan_x += io.MouseDelta.x;
        w.pan_y += io.MouseDelta.y;
    }

    if (sobre && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        if (w.tool == GraphTool::Seed) {
            if (sob_mouse >= 0) {
                g.vertices[static_cast<std::size_t>(sob_mouse)].label = w.seed_label;
                marcar_mudanca(w);
            }
        } else if (sob_mouse >= 0) {
            w.selected_vertex = sob_mouse;
            w.selected_edge = -1;
            w.dragging = sob_mouse;
        } else if (aresta_sob >= 0) {
            w.selected_edge = aresta_sob;
            w.selected_vertex = -1;
        } else {
            Graph::Vertex v;
            v.x = (mouse.x - o.x - w.pan_x) / w.zoom;
            v.y = (mouse.y - o.y - w.pan_y) / w.zoom;
            g.vertices.push_back(v);
            g.grid_width = g.grid_height = 0;
            w.selected_vertex = static_cast<int>(g.vertices.size()) - 1;
            w.selected_edge = -1;
            w.dragging = w.selected_vertex;
            marcar_mudanca(w);
        }
    }
    if (w.dragging >= 0) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f) {
                Graph::Vertex& v = g.vertices[static_cast<std::size_t>(w.dragging)];
                v.x += io.MouseDelta.x / w.zoom;
                v.y += io.MouseDelta.y / w.zoom;
                g.grid_width = g.grid_height = 0;
            }
        } else {
            w.dragging = -1;
        }
    }
    if (w.tool == GraphTool::Edit && sobre && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && sob_mouse >= 0) {
        w.linking = sob_mouse;
    }
    if (w.linking >= 0 && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        if (sob_mouse >= 0 && sob_mouse != w.linking) {
            g.edges.push_back({w.linking, sob_mouse, w.new_weight});
            w.selected_edge = static_cast<int>(g.edges.size()) - 1;
            w.selected_vertex = -1;
            marcar_mudanca(w);
        }
        w.linking = -1;
    }
    if (ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Delete)) {
        if (w.selected_vertex >= 0) {
            remover_vertice(w, w.selected_vertex);
        } else if (w.selected_edge >= 0) {
            g.edges.erase(g.edges.begin() + w.selected_edge);
            w.selected_edge = -1;
            marcar_mudanca(w);
        }
    }

    d->PushClipRect(o, ImVec2(o.x + tam.x, o.y + tam.y), true);
    const Estilo e = estilo(w);
    for (std::size_t k = 0; k < g.edges.size(); ++k) {
        const Graph::Edge& ed = g.edges[k];
        const ImVec2 a = na_tela(g.vertices[static_cast<std::size_t>(ed.from)]);
        const ImVec2 b = na_tela(g.vertices[static_cast<std::size_t>(ed.to)]);
        ImU32 cor = IM_COL32(120, 120, 130, 255);
        float espessura = 1.5f;
        if (e.destaque[k] == 1) {
            cor = IM_COL32(240, 200, 90, 255);
            espessura = 3.5f;
        } else if (e.destaque[k] == 2) {
            cor = IM_COL32(240, 80, 70, 255);
            espessura = 3.5f;
        }
        if (static_cast<int>(k) == w.selected_edge) cor = IM_COL32(120, 200, 255, 255);
        const float vx = b.x - a.x, vy = b.y - a.y;
        const float len = std::sqrt(vx * vx + vy * vy);
        if (len < 1.0f) continue;
        const float ux = vx / len, uy = vy / len;
        const ImVec2 fim(b.x - ux * r, b.y - uy * r);
        d->AddLine(a, fim, cor, espessura);
        if (g.directed) {
            const float s = 7.0f + espessura;
            d->AddTriangleFilled(fim, ImVec2(fim.x - ux * s - uy * s * 0.5f, fim.y - uy * s + ux * s * 0.5f),
                                 ImVec2(fim.x - ux * s + uy * s * 0.5f, fim.y - uy * s - ux * s * 0.5f), cor);
        }
        char peso[16];
        std::snprintf(peso, sizeof(peso), "%d", ed.weight);
        d->AddText(ImVec2((a.x + b.x) / 2.0f - uy * 10.0f - 4.0f, (a.y + b.y) / 2.0f + ux * 10.0f - 7.0f),
                   IM_COL32(210, 210, 210, 255), peso);
    }
    if (w.linking >= 0) {
        d->AddLine(na_tela(g.vertices[static_cast<std::size_t>(w.linking)]), mouse, IM_COL32(120, 200, 255, 200), 2.0f);
    }
    const int atual = tem_passos(w) && !w.stale && w.step > 0 ? w.forest.order[static_cast<std::size_t>(w.step - 1)] : -1;
    for (std::size_t i = 0; i < g.vertices.size(); ++i) {
        const ImVec2 p = na_tela(g.vertices[i]);
        const Rgb c = e.vertice[i];
        d->AddCircleFilled(p, r, IM_COL32(c.r, c.g, c.b, 255));
        if (g.vertices[i].label > 0) d->AddCircle(p, r + 2.0f, IM_COL32(255, 255, 255, 255), 0, 2.0f);
        if (static_cast<int>(i) == w.selected_vertex) d->AddCircle(p, r + 5.0f, IM_COL32(120, 200, 255, 255), 0, 2.0f);
        if (static_cast<int>(i) == atual) d->AddCircle(p, r + 5.0f, IM_COL32(240, 200, 90, 255), 0, 3.0f);
        char t[24];
        std::snprintf(t, sizeof(t), "%zu", i);
        const ImVec2 ts = ImGui::CalcTextSize(t);
        d->AddText(ImVec2(p.x - ts.x / 2.0f, p.y - ts.y / 2.0f), IM_COL32(15, 15, 15, 255), t);
        if (e.conquistado[i]) {
            std::snprintf(t, sizeof(t), "%d", w.forest.cost.data[i]);
            d->AddText(ImVec2(p.x + r, p.y + r * 0.4f), IM_COL32(240, 200, 90, 255), t);
        }
        const char* papel = static_cast<int>(i) == w.source ? "s" : static_cast<int>(i) == w.sink ? "t" : nullptr;
        if (papel) d->AddText(ImVec2(p.x - r - 10.0f, p.y - r - 10.0f), IM_COL32(120, 200, 255, 255), papel);
    }
    d->PopClipRect();
}

}  // namespace

void draw_graph_window(GraphWindow& w, App&) {
    if (!w.open) return;
    ImGui::SetNextWindowSize(ImVec2(900.0f, 600.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Grafo", &w.open)) {
        ImGui::End();
        return;
    }
    ImGui::BeginChild("##painel", ImVec2(250.0f, 0.0f), ImGuiChildFlags_None);
    painel(w);
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("##desenho", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    canvas(w);
    ImGui::EndChild();
    ImGui::End();
}

bool write_graph_svg(const GraphWindow& w, const std::string& path, std::string* error) {
    const Graph& g = w.graph;
    if (g.vertices.empty()) {
        if (error) *error = "o grafo está vazio";
        return false;
    }
    float x0 = g.vertices[0].x, x1 = x0, y0 = g.vertices[0].y, y1 = y0;
    for (const Graph::Vertex& v : g.vertices) {
        x0 = std::min(x0, v.x);
        x1 = std::max(x1, v.x);
        y0 = std::min(y0, v.y);
        y1 = std::max(y1, v.y);
    }
    const float m = 30.0f;
    const float r = 11.0f;
    std::FILE* f = std::fopen(path.c_str(), "w");
    if (!f) {
        if (error) *error = "não abre pra escrever: " + path;
        return false;
    }
    // Fundo branco e traço escuro: é figura pra artigo, não a tela.
    std::fprintf(f, "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"%.1f %.1f %.1f %.1f\" "
                    "font-family=\"sans-serif\" font-size=\"11\">\n",
                 x0 - m, y0 - m, x1 - x0 + 2 * m, y1 - y0 + 2 * m);
    std::fprintf(f, "<rect x=\"%.1f\" y=\"%.1f\" width=\"%.1f\" height=\"%.1f\" fill=\"white\"/>\n", x0 - m,
                 y0 - m, x1 - x0 + 2 * m, y1 - y0 + 2 * m);
    // Uma ponta de seta por cor: o context-stroke do SVG 2 resolveria com uma
    // só, mas os conversores de figura pra LaTeX não conhecem.
    static const char* cores[] = {"#555555", "#d08a00", "#d03020"};
    std::fprintf(f, "<defs>");
    for (int c = 0; c < 3; ++c) {
        std::fprintf(f, "<marker id=\"seta%d\" viewBox=\"0 0 10 10\" refX=\"10\" refY=\"5\" "
                        "markerWidth=\"7\" markerHeight=\"7\" orient=\"auto\">"
                        "<path d=\"M0,0 L10,5 L0,10 z\" fill=\"%s\"/></marker>",
                     c, cores[c]);
    }
    std::fprintf(f, "</defs>\n");
    const Estilo e = estilo(w);
    for (std::size_t k = 0; k < g.edges.size(); ++k) {
        const Graph::Edge& ed = g.edges[k];
        const Graph::Vertex& a = g.vertices[static_cast<std::size_t>(ed.from)];
        const Graph::Vertex& b = g.vertices[static_cast<std::size_t>(ed.to)];
        const float vx = b.x - a.x, vy = b.y - a.y;
        const float len = std::sqrt(vx * vx + vy * vy);
        if (len < 1.0f) continue;
        const float ux = vx / len, uy = vy / len;
        const int c = e.destaque[k];
        const float largura = c ? 3.0f : 1.3f;
        char seta[48] = "";
        if (g.directed) std::snprintf(seta, sizeof(seta), " marker-end=\"url(#seta%d)\"", c);
        std::fprintf(f, "<line x1=\"%.1f\" y1=\"%.1f\" x2=\"%.1f\" y2=\"%.1f\" stroke=\"%s\" stroke-width=\"%.1f\"%s/>\n",
                     a.x, a.y, b.x - ux * r, b.y - uy * r, cores[c], largura, seta);
        std::fprintf(f, "<text x=\"%.1f\" y=\"%.1f\" text-anchor=\"middle\" fill=\"#333\">%d</text>\n",
                     (a.x + b.x) / 2.0f - uy * 10.0f, (a.y + b.y) / 2.0f + ux * 10.0f + 4.0f, ed.weight);
    }
    for (std::size_t i = 0; i < g.vertices.size(); ++i) {
        const Graph::Vertex& v = g.vertices[i];
        const Rgb c = e.vertice[i];
        std::fprintf(f, "<circle cx=\"%.1f\" cy=\"%.1f\" r=\"%.1f\" fill=\"rgb(%d,%d,%d)\" stroke=\"#222\" stroke-width=\"%.1f\"/>\n",
                     v.x, v.y, r, c.r, c.g, c.b, v.label > 0 ? 2.5f : 1.0f);
        std::fprintf(f, "<text x=\"%.1f\" y=\"%.1f\" text-anchor=\"middle\">%zu</text>\n", v.x, v.y + 4.0f, i);
    }
    std::fprintf(f, "</svg>\n");
    const bool ok = std::fclose(f) == 0;
    if (!ok && error) *error = "falhou ao escrever " + path;
    return ok;
}
