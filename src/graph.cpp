#include "graph.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "image.h"
#include "morphology.h"

namespace {

constexpr char kMagic[8] = {'A', 'R', 'G', 'R', 'A', 'F', 'O', '\0'};
constexpr uint32_t kVersion = 1;
constexpr uint32_t kDirected = 1;
constexpr uint32_t kPositions = 2;
constexpr uint32_t kVertexWeights = 4;
constexpr uint32_t kLabels = 8;

bool falha(std::string* error, const std::string& texto) {
    if (error) *error = texto;
    return false;
}

void preencher_grade(Graph& g) {
    if (g.grid_width <= 0) return;
    for (std::size_t i = 0; i < g.vertices.size(); ++i) {
        g.vertices[i].x = static_cast<float>(i % static_cast<std::size_t>(g.grid_width));
        g.vertices[i].y = static_cast<float>(i / static_cast<std::size_t>(g.grid_width));
    }
}

bool conferir(const Graph& g, std::string* error) {
    const auto n = static_cast<int64_t>(g.vertices.size());
    if (g.grid_width > 0 && static_cast<int64_t>(g.grid_width) * g.grid_height != n) {
        return falha(error, "a grade não bate com o número de vértices");
    }
    for (std::size_t i = 0; i < g.edges.size(); ++i) {
        const Graph::Edge& e = g.edges[i];
        if (e.from < 0 || e.to < 0 || e.from >= n || e.to >= n) {
            return falha(error, "aresta " + std::to_string(i) + " aponta pra vértice que não existe");
        }
    }
    return true;
}

bool ler_texto(std::istream& entrada, Graph* out, std::string* error) {
    Graph g;
    std::string linha;
    int numero = 0;
    bool cabecalho = false;
    while (std::getline(entrada, linha)) {
        ++numero;
        const std::size_t comentario = linha.find('#');
        if (comentario != std::string::npos) linha.resize(comentario);
        std::istringstream fluxo(linha);
        std::string chave;
        if (!(fluxo >> chave)) continue;
        const auto erro = [&](const char* o_que) {
            return falha(error, "linha " + std::to_string(numero) + ": " + o_que);
        };
        if (!cabecalho) {
            int versao = 0;
            if (chave != "grafo" || !(fluxo >> versao)) return erro("o arquivo começa com 'grafo 1'");
            if (versao != 1) return erro("versão de grafo desconhecida");
            cabecalho = true;
        } else if (chave == "dirigido") {
            int d = 0;
            if (!(fluxo >> d)) return erro("dirigido espera 0 ou 1");
            g.directed = d != 0;
        } else if (chave == "grade") {
            if (!(fluxo >> g.grid_width >> g.grid_height) || g.grid_width <= 0 || g.grid_height <= 0) {
                return erro("grade espera largura e altura");
            }
        } else if (chave == "v") {
            long long indice = -1;
            Graph::Vertex v;
            if (!(fluxo >> indice >> v.x >> v.y >> v.weight >> v.label)) {
                return erro("vértice espera índice, x, y, peso e rótulo");
            }
            // Índice explícito pra quem lê o arquivo achar o vértice que a
            // aresta cita; fora de ordem confundiria mais do que ajuda.
            if (indice != static_cast<long long>(g.vertices.size())) {
                return erro("vértices vêm em ordem, a partir do 0");
            }
            g.vertices.push_back(v);
        } else if (chave == "a") {
            Graph::Edge e;
            if (!(fluxo >> e.from >> e.to >> e.weight)) return erro("aresta espera origem, destino e peso");
            g.edges.push_back(e);
        } else {
            return erro("linha desconhecida");
        }
    }
    if (!cabecalho) return falha(error, "arquivo vazio");
    if (!conferir(g, error)) return false;
    *out = std::move(g);
    return true;
}

template <class T>
bool ler_bloco(std::istream& entrada, std::vector<T>& v, std::size_t n) {
    v.resize(n);
    entrada.read(reinterpret_cast<char*>(v.data()), static_cast<std::streamsize>(n * sizeof(T)));
    return static_cast<std::size_t>(entrada.gcount()) == n * sizeof(T);
}

template <class T>
void escrever_bloco(std::ostream& saida, const std::vector<T>& v) {
    saida.write(reinterpret_cast<const char*>(v.data()),
                static_cast<std::streamsize>(v.size() * sizeof(T)));
}

// Colunas separadas, em little-endian, que é o que o x86 e o ARM daqui usam:
// um bloco por campo deixa ler e escrever sem converter elemento a elemento.
bool ler_binario(std::istream& entrada, uintmax_t tamanho, Graph* out, std::string* error) {
    char magia[8];
    uint32_t versao = 0;
    uint32_t flags = 0;
    int32_t grade[2] = {0, 0};
    uint64_t n = 0;
    uint64_t m = 0;
    entrada.read(magia, 8);
    entrada.read(reinterpret_cast<char*>(&versao), 4);
    entrada.read(reinterpret_cast<char*>(&flags), 4);
    entrada.read(reinterpret_cast<char*>(grade), 8);
    entrada.read(reinterpret_cast<char*>(&n), 8);
    entrada.read(reinterpret_cast<char*>(&m), 8);
    if (!entrada || std::memcmp(magia, kMagic, 8) != 0) return falha(error, "cabeçalho de grafo inválido");
    if (versao != kVersion) return falha(error, "versão de grafo desconhecida");
    // Antes de alocar: um n ou m corrompido pediria memória que o arquivo
    // nem tem como preencher.
    const uintmax_t por_vertice = ((flags & kPositions) ? 8 : 0) + ((flags & kVertexWeights) ? 4 : 0)
                                  + ((flags & kLabels) ? 4 : 0);
    if (n > INT32_MAX || m > tamanho / 12 || n * por_vertice + m * 12 > tamanho) {
        return falha(error, "o arquivo é menor do que o cabeçalho diz");
    }

    Graph g;
    g.directed = flags & kDirected;
    g.grid_width = grade[0];
    g.grid_height = grade[1];
    g.vertices.resize(n);
    std::vector<float> xs, ys;
    std::vector<int32_t> pesos, rotulos, de, para, peso_arco;
    bool ok = true;
    if (flags & kPositions) ok = ok && ler_bloco(entrada, xs, n) && ler_bloco(entrada, ys, n);
    if (flags & kVertexWeights) ok = ok && ler_bloco(entrada, pesos, n);
    if (flags & kLabels) ok = ok && ler_bloco(entrada, rotulos, n);
    ok = ok && ler_bloco(entrada, de, m) && ler_bloco(entrada, para, m) && ler_bloco(entrada, peso_arco, m);
    if (!ok) return falha(error, "o arquivo acaba antes do fim do grafo");
    for (std::size_t i = 0; i < n; ++i) {
        Graph::Vertex& v = g.vertices[i];
        if (!xs.empty()) {
            v.x = xs[i];
            v.y = ys[i];
        }
        if (!pesos.empty()) v.weight = pesos[i];
        if (!rotulos.empty()) v.label = rotulos[i];
    }
    if (xs.empty()) preencher_grade(g);
    g.edges.resize(m);
    for (std::size_t i = 0; i < m; ++i) g.edges[i] = {de[i], para[i], peso_arco[i]};
    if (!conferir(g, error)) return false;
    *out = std::move(g);
    return true;
}

}  // namespace

bool read_graph(const std::string& path, Graph* out, std::string* error) {
    std::error_code ec;
    const uintmax_t tamanho = std::filesystem::file_size(path, ec);
    if (ec) return falha(error, "não existe: " + path);
    std::ifstream entrada(path, std::ios::binary);
    if (!entrada) return falha(error, "não abre: " + path);
    char inicio[8] = {};
    entrada.read(inicio, 8);
    const bool binario = entrada.gcount() == 8 && std::memcmp(inicio, kMagic, 8) == 0;
    entrada.clear();
    entrada.seekg(0);
    return binario ? ler_binario(entrada, tamanho, out, error) : ler_texto(entrada, out, error);
}

bool write_graph_text(const Graph& g, const std::string& path, std::string* error) {
    if (!conferir(g, error)) return false;
    std::FILE* f = std::fopen(path.c_str(), "w");
    if (!f) return falha(error, "não abre pra escrever: " + path);
    std::fprintf(f, "grafo 1\ndirigido %d\n", g.directed ? 1 : 0);
    if (g.grid_width > 0) std::fprintf(f, "grade %d %d\n", g.grid_width, g.grid_height);
    std::fprintf(f, "# v índice x y peso rótulo\n");
    for (std::size_t i = 0; i < g.vertices.size(); ++i) {
        const Graph::Vertex& v = g.vertices[i];
        std::fprintf(f, "v %zu %.6g %.6g %d %d\n", i, static_cast<double>(v.x),
                     static_cast<double>(v.y), v.weight, v.label);
    }
    std::fprintf(f, "# a origem destino peso\n");
    for (const Graph::Edge& e : g.edges) {
        std::fprintf(f, "a %d %d %d\n", e.from, e.to, e.weight);
    }
    const bool ok = std::fclose(f) == 0;
    return ok ? true : falha(error, "falhou ao escrever " + path);
}

bool write_graph_binary(const Graph& g, const std::string& path, std::string* error) {
    if (!conferir(g, error)) return false;
    const std::size_t n = g.vertices.size();
    bool tem_peso = false;
    bool tem_rotulo = false;
    for (const Graph::Vertex& v : g.vertices) {
        tem_peso = tem_peso || v.weight != 0;
        tem_rotulo = tem_rotulo || v.label != 0;
    }
    const bool tem_posicao = g.grid_width <= 0;
    const uint32_t flags = (g.directed ? kDirected : 0) | (tem_posicao ? kPositions : 0)
                           | (tem_peso ? kVertexWeights : 0) | (tem_rotulo ? kLabels : 0);

    std::ofstream saida(path, std::ios::binary);
    if (!saida) return falha(error, "não abre pra escrever: " + path);
    const int32_t grade[2] = {g.grid_width, g.grid_height};
    const uint64_t contagem[2] = {n, g.edges.size()};
    saida.write(kMagic, 8);
    saida.write(reinterpret_cast<const char*>(&kVersion), 4);
    saida.write(reinterpret_cast<const char*>(&flags), 4);
    saida.write(reinterpret_cast<const char*>(grade), 8);
    saida.write(reinterpret_cast<const char*>(contagem), 16);

    std::vector<int32_t> coluna(n);
    if (tem_posicao) {
        std::vector<float> xs(n), ys(n);
        for (std::size_t i = 0; i < n; ++i) {
            xs[i] = g.vertices[i].x;
            ys[i] = g.vertices[i].y;
        }
        escrever_bloco(saida, xs);
        escrever_bloco(saida, ys);
    }
    if (tem_peso) {
        for (std::size_t i = 0; i < n; ++i) coluna[i] = g.vertices[i].weight;
        escrever_bloco(saida, coluna);
    }
    if (tem_rotulo) {
        for (std::size_t i = 0; i < n; ++i) coluna[i] = g.vertices[i].label;
        escrever_bloco(saida, coluna);
    }
    coluna.resize(g.edges.size());
    for (std::size_t i = 0; i < g.edges.size(); ++i) coluna[i] = g.edges[i].from;
    escrever_bloco(saida, coluna);
    for (std::size_t i = 0; i < g.edges.size(); ++i) coluna[i] = g.edges[i].to;
    escrever_bloco(saida, coluna);
    for (std::size_t i = 0; i < g.edges.size(); ++i) coluna[i] = g.edges[i].weight;
    escrever_bloco(saida, coluna);
    saida.close();
    return saida ? true : falha(error, "falhou ao escrever " + path);
}

Graph graph_from_levels(const std::vector<int32_t>& level, int width, int height,
                        const Adjacency& adjacency, ArcWeight arc, int base) {
    Graph g;
    g.directed = true;
    g.grid_width = width;
    g.grid_height = height;
    g.vertices.resize(static_cast<std::size_t>(width) * height);
    for (std::size_t i = 0; i < g.vertices.size(); ++i) g.vertices[i].weight = level[i];
    preencher_grade(g);
    g.edges.reserve(g.vertices.size() * adjacency.offsets.size());
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const int p = y * width + x;
            for (const Adjacency::Offset& o : adjacency.offsets) {
                const int qx = x + o.dx;
                const int qy = y + o.dy;
                if (qx < 0 || qy < 0 || qx >= width || qy >= height) continue;
                const int q = qy * width + qx;
                g.edges.push_back({p, q, arc_weight(level, arc, base, p, q)});
            }
        }
    }
    return g;
}

namespace {

bool termina_com(const std::string& s, const char* fim) {
    const std::size_t n = std::strlen(fim);
    return s.size() >= n && s.compare(s.size() - n, n, fim) == 0;
}

bool e_grafo(const std::string& caminho) {
    return termina_com(caminho, ".grafo") || termina_com(caminho, ".grafob");
}

}  // namespace

int run_graph_cli(int argc, char** argv) {
    const char* uso =
        "uso: aresta grafo entrada saida [--raio R] [--arco destino|media|diferenca|soma]\n"
        "                  [--niveis N] [--base B]\n"
        "entrada é imagem ou grafo; saida .grafo é texto, qualquer outra é binário\n";
    std::vector<std::string> posicionais;
    float raio = 1.5f;
    ArcWeight arco = ArcWeight::AbsDiff;
    int niveis = 256;
    int base = 1;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        const bool tem_valor = i + 1 < argc;
        if (a == "--raio" && tem_valor) {
            raio = std::strtof(argv[++i], nullptr);
        } else if (a == "--niveis" && tem_valor) {
            niveis = std::atoi(argv[++i]);
        } else if (a == "--base" && tem_valor) {
            base = std::atoi(argv[++i]);
        } else if (a == "--arco" && tem_valor) {
            const std::string v = argv[++i];
            if (v == "destino") arco = ArcWeight::Target;
            else if (v == "media") arco = ArcWeight::Mean;
            else if (v == "diferenca") arco = ArcWeight::AbsDiff;
            else if (v == "soma") arco = ArcWeight::Sum;
            else {
                std::fprintf(stderr, "arco desconhecido: %s\n%s", v.c_str(), uso);
                return 1;
            }
        } else if (a.rfind("--", 0) == 0) {
            std::fprintf(stderr, "opção desconhecida: %s\n%s", a.c_str(), uso);
            return 1;
        } else {
            posicionais.push_back(a);
        }
    }
    if (posicionais.size() != 2) {
        std::fprintf(stderr, "%s", uso);
        return 1;
    }
    const std::string& entrada = posicionais[0];
    const std::string& saida = posicionais[1];

    const auto t0 = std::chrono::steady_clock::now();
    Graph g;
    std::string erro;
    if (e_grafo(entrada)) {
        if (!read_graph(entrada, &g, &erro)) {
            std::fprintf(stderr, "%s\n", erro.c_str());
            return 1;
        }
    } else {
        Image imagem = load_image(entrada, erro);
        if (imagem.empty()) {
            std::fprintf(stderr, "%s\n", erro.c_str());
            return 1;
        }
        const Map<float> luma = imagem.luma();
        g = graph_from_levels(quantize_levels(luma.view(), niveis), imagem.width, imagem.height,
                              adjacency_by_radius(raio), arco, std::max(0, base));
    }
    const auto t1 = std::chrono::steady_clock::now();
    const bool ok = termina_com(saida, ".grafo") ? write_graph_text(g, saida, &erro)
                                                 : write_graph_binary(g, saida, &erro);
    if (!ok) {
        std::fprintf(stderr, "%s\n", erro.c_str());
        return 1;
    }
    const auto t2 = std::chrono::steady_clock::now();
    std::error_code ec;
    const uintmax_t bytes = std::filesystem::file_size(saida, ec);
    std::printf("%zu vértices, %zu %s, %.1f MB; leitura %.0f ms, escrita %.0f ms\n",
                g.vertices.size(), g.edges.size(), g.directed ? "arcos" : "arestas",
                static_cast<double>(bytes) / 1e6,
                std::chrono::duration<double, std::milli>(t1 - t0).count(),
                std::chrono::duration<double, std::milli>(t2 - t1).count());
    return 0;
}
