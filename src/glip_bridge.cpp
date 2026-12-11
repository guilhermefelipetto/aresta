#include "glip_bridge.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <random>
#include <string>

#include "ift.h"
#include "morphology.h"

// Por último: a glip define macros como NIL, GRAY, MAX e PI, que não podem
// vazar pros nossos cabeçalhos.
#include <glip.h>

namespace {

using glip::AdjRel::sAdjRel;
using glip::Image32::sImage32;

sImage32* para_glip(int width, int height, const std::vector<int32_t>& v) {
    sImage32* img = glip::Image32::Create(width, height);
    std::copy(v.begin(), v.end(), img->data);
    return img;
}

// Os mesmos deslocamentos e na mesma ordem dos nossos: a ordem dos vizinhos
// decide o desempate FIFO, e o Circular da glip arredonda o raio de outro
// jeito em alguns valores.
sAdjRel* adjacencia_glip(const Adjacency& adjacency) {
    sAdjRel* A = glip::AdjRel::Create(static_cast<int>(adjacency.offsets.size()) + 1);
    A->dx[0] = 0;
    A->dy[0] = 0;
    for (std::size_t i = 0; i < adjacency.offsets.size(); ++i) {
        A->dx[i + 1] = adjacency.offsets[i].dx;
        A->dy[i + 1] = adjacency.offsets[i].dy;
    }
    return A;
}

}  // namespace

Map<int32_t> glip_oift(int width, int height, const std::vector<int32_t>& weight,
                       const std::vector<int32_t>& intensity, float percent,
                       MapView<int32_t> seeds, const Adjacency& adjacency) {
    percent = std::clamp(percent, -100.0f, 100.0f);
    sImage32* W = para_glip(width, height, weight);
    sImage32* img = para_glip(width, height, intensity);
    sImage32* label = glip::Image32::Create(width, height);
    sAdjRel* A = adjacencia_glip(adjacency);

    // Na glip o objeto é rótulo positivo, o fundo é zero ou negativo e NIL é
    // sem semente. O fundo vai negativo, -L, pra o rótulo de cada árvore de
    // fundo voltar inteiro; -1 seria NIL, mas aqui o fundo começa no 2.
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const int32_t s = seeds.at(x, y);
            label->data[y * width + x] = s <= 0 ? NIL : (s == 1 ? 1 : -s);
        }
    }
    glip::ift::OIFT(W, A, img, percent, nullptr, label);

    Map<int32_t> out(width, height);
    for (int i = 0; i < width * height; ++i) {
        const int v = label->data[i];
        out.data[i] = v == NIL ? 0 : (v > 0 ? v : -v);
    }
    glip::Image32::Destroy(&W);
    glip::Image32::Destroy(&img);
    glip::Image32::Destroy(&label);
    glip::AdjRel::Destroy(&A);
    return out;
}

namespace {

struct Caso {
    std::string nome;
    int width = 0;
    int height = 0;
    std::vector<int32_t> peso;
    std::vector<int32_t> intensidade;
    Map<int32_t> sementes;
};

struct Resultado {
    long long diferentes = 0;
    long long energia_aresta = 0;
    long long energia_glip = 0;
    double ms_aresta = 0.0;
    double ms_glip = 0.0;
};

Resultado comparar(const Caso& c, float percent, float raio) {
    const Adjacency adj = adjacency_by_radius(raio);
    Resultado r;
    const auto t0 = std::chrono::steady_clock::now();
    const Forest nosso =
        oift(c.width, c.height, c.peso, c.intensidade, percent, c.sementes.view(), adj,
             Tiebreak::Fifo);
    const auto t1 = std::chrono::steady_clock::now();
    const Map<int32_t> dela =
        glip_oift(c.width, c.height, c.peso, c.intensidade, percent, c.sementes.view(), adj);
    const auto t2 = std::chrono::steady_clock::now();
    r.ms_aresta = std::chrono::duration<double, std::milli>(t1 - t0).count();
    r.ms_glip = std::chrono::duration<double, std::milli>(t2 - t1).count();
    for (std::size_t i = 0; i < dela.count(); ++i) {
        r.diferentes += nosso.label.data[i] != dela.data[i];
    }
    r.energia_aresta = oift_energy(nosso.label.view(), c.peso, c.intensidade, percent, adj);
    r.energia_glip = oift_energy(dela.view(), c.peso, c.intensidade, percent, adj);
    return r;
}

// Gradiente morfológico: o maior salto até um dos 8 vizinhos. É o peso usual
// da OIFT sobre uma imagem em tons de cinza.
std::vector<int32_t> gradiente(int width, int height, const std::vector<int32_t>& v) {
    std::vector<int32_t> g(v.size(), 0);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            int32_t maior = 0;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const int qx = x + dx;
                    const int qy = y + dy;
                    if (qx < 0 || qy < 0 || qx >= width || qy >= height) continue;
                    maior = std::max(maior, std::abs(v[y * width + x] - v[qy * width + qx]));
                }
            }
            g[y * width + x] = maior;
        }
    }
    return g;
}

bool ler_par(const std::string& imagem, const std::string& sementes, Caso& c) {
    if (!std::filesystem::exists(imagem) || !std::filesystem::exists(sementes)) {
        std::fprintf(stderr, "não existe: %s ou %s\n", imagem.c_str(), sementes.c_str());
        return false;
    }
    sImage32* img = glip::Image32::Read(const_cast<char*>(imagem.c_str()));
    sImage32* sem = glip::Image32::Read(const_cast<char*>(sementes.c_str()));
    const bool ok = img && sem && img->ncols == sem->ncols && img->nrows == sem->nrows;
    if (ok) {
        c.nome = std::filesystem::path(imagem).filename().string();
        c.width = img->ncols;
        c.height = img->nrows;
        c.intensidade.assign(img->data, img->data + img->n);
        c.peso = gradiente(c.width, c.height, c.intensidade);
        c.sementes = Map<int32_t>(c.width, c.height);
        std::copy(sem->data, sem->data + sem->n, c.sementes.data.get());
    } else {
        std::fprintf(stderr, "imagem e sementes de tamanhos diferentes: %s\n", imagem.c_str());
    }
    if (img) glip::Image32::Destroy(&img);
    if (sem) glip::Image32::Destroy(&sem);
    return ok;
}

// Imagem pequena com poucos níveis, pra ter platô e empate de sobra: é onde
// a ordem da fila e o truncamento do peso aparecem.
Caso caso_aleatorio(std::mt19937& gerador, int indice) {
    std::uniform_int_distribution<int> lado(4, 48);
    Caso c;
    c.nome = "aleatório " + std::to_string(indice);
    c.width = lado(gerador);
    c.height = lado(gerador);
    const int n = c.width * c.height;
    const int niveis[] = {2, 3, 8, 64, 1024};
    std::uniform_int_distribution<int> qual(0, 4);
    const int L = niveis[qual(gerador)];
    std::uniform_int_distribution<int> valor(0, L - 1);
    c.intensidade.resize(static_cast<std::size_t>(n));
    for (int32_t& v : c.intensidade) v = valor(gerador);
    if (gerador() % 2) {
        c.peso = gradiente(c.width, c.height, c.intensidade);
    } else {
        c.peso.resize(static_cast<std::size_t>(n));
        for (int32_t& v : c.peso) v = valor(gerador);
    }
    c.sementes = Map<int32_t>(c.width, c.height);
    c.sementes.fill(0);
    std::uniform_int_distribution<int> pixel(0, n - 1);
    std::uniform_int_distribution<int> rotulo(1, 3);
    const int quantas = 1 + static_cast<int>(gerador() % 12);
    for (int k = 0; k < quantas; ++k) {
        c.sementes.data[pixel(gerador)] = k == 0 ? 1 : (k == 1 ? 2 : rotulo(gerador));
    }
    return c;
}

}  // namespace

int run_glip_comparison(int argc, char** argv) {
    std::vector<Caso> casos;
    for (int i = 2; i + 1 < argc; i += 2) {
        Caso c;
        if (!ler_par(argv[i], argv[i + 1], c)) return 1;
        casos.push_back(std::move(c));
    }
    if (casos.empty()) {
        const std::string dat = GLIP_DATA_DIR;
        for (const char* nome : {"foot", "shapes"}) {
            Caso c;
            if (ler_par(dat + "/" + nome + ".pgm", dat + "/" + nome + "_seeds.pgm", c)) {
                casos.push_back(std::move(c));
            }
        }
    }

    long long falhas = 0;
    std::printf("%-14s %6s %5s %10s %10s %10s %9s %9s\n", "caso", "per", "raio", "diferem",
                "energia", "glip", "ms", "ms glip");
    for (const Caso& c : casos) {
        for (float raio : {1.0f, 1.5f}) {
            for (float per : {-100.0f, -50.0f, -12.5f, 0.0f, 33.3f, 50.0f, 100.0f}) {
                const Resultado r = comparar(c, per, raio);
                falhas += r.diferentes > 0;
                std::printf("%-14s %6.1f %5.1f %10lld %10lld %10lld %9.2f %9.2f\n", c.nome.c_str(),
                            per, raio, r.diferentes, r.energia_aresta, r.energia_glip, r.ms_aresta,
                            r.ms_glip);
            }
        }
    }

    std::mt19937 gerador(20261211);
    std::uniform_real_distribution<float> per_aleatorio(-100.0f, 100.0f);
    const float raios[] = {1.0f, 1.5f, 2.0f, 2.3f};
    const int sorteados = 500;
    long long falhas_sorteadas = 0;
    for (int i = 0; i < sorteados; ++i) {
        const Caso c = caso_aleatorio(gerador, i);
        // Metade com polaridade inteira, metade quebrada, que é onde o
        // truncamento pega.
        float per = per_aleatorio(gerador);
        if (i % 2 == 0) per = std::round(per);
        const float raio = raios[gerador() % 4];
        const Resultado r = comparar(c, per, raio);
        if (r.diferentes > 0) {
            if (falhas_sorteadas < 5) {
                std::printf("%s (%dx%d, per %.3f, raio %.1f): %lld pixels diferem, energia %lld e %lld\n",
                            c.nome.c_str(), c.width, c.height, per, raio, r.diferentes,
                            r.energia_aresta, r.energia_glip);
            }
            ++falhas_sorteadas;
        }
    }
    std::printf("%d casos sorteados, %lld com diferença\n", sorteados, falhas_sorteadas);
    falhas += falhas_sorteadas;
    if (falhas == 0) {
        std::printf("a OIFT do aresta bate com a da glip em todos os casos\n");
    } else {
        std::printf("%lld casos com diferença\n", falhas);
    }
    return falhas == 0 ? 0 : 1;
}
