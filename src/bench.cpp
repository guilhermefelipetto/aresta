#include "bench.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>

#include "color.h"
#include "image.h"
#include "morphology.h"
#include "project.h"

namespace {

std::vector<std::string> campos_da_linha(const std::string& linha) {
    std::vector<std::string> campos;
    std::size_t i = 0;
    while (i < linha.size()) {
        while (i < linha.size() && (linha[i] == ' ' || linha[i] == '\t' || linha[i] == '\r')) ++i;
        if (i >= linha.size() || linha[i] == '#') break;
        std::string campo;
        if (linha[i] == '"') {
            ++i;
            while (i < linha.size() && linha[i] != '"') campo += linha[i++];
            ++i;
        } else {
            while (i < linha.size() && linha[i] != ' ' && linha[i] != '\t' && linha[i] != '\r') {
                campo += linha[i++];
            }
        }
        campos.push_back(campo);
    }
    return campos;
}

// Valor de 8 bits do primeiro canal, de volta pro que estava no arquivo.
int valor_8bits(const float* px) {
    return static_cast<int>(std::lround(255.0f * linear_to_srgb(std::clamp(px[0], 0.0f, 1.0f))));
}

Map<int32_t> mascara_do_arquivo(const std::string& caminho, std::string* erro, bool rotulos) {
    Image im = load_image(caminho, *erro);
    if (im.empty()) return {};
    Map<int32_t> m(im.width, im.height);
    const ImageView v = im.view();
    for (int y = 0; y < im.height; ++y) {
        for (int x = 0; x < im.width; ++x) {
            const float* px = v.at(x, y);
            if (rotulos) {
                m.view().at(x, y) = valor_8bits(px);
            } else {
                m.view().at(x, y) = (px[0] > 0.0f || px[1] > 0.0f || px[2] > 0.0f) ? 1 : 0;
            }
        }
    }
    return m;
}

Map<int32_t> borda(MapView<int32_t> m) {
    Map<int32_t> b(m.width, m.height);
    for (int y = 0; y < m.height; ++y) {
        for (int x = 0; x < m.width; ++x) {
            int32_t e = 0;
            if (m.at(x, y) != 0) {
                const bool fora = (x > 0 && m.at(x - 1, y) == 0) || (x + 1 < m.width && m.at(x + 1, y) == 0)
                                  || (y > 0 && m.at(x, y - 1) == 0) || (y + 1 < m.height && m.at(x, y + 1) == 0);
                e = fora ? 1 : 0;
            }
            b.view().at(x, y) = e;
        }
    }
    return b;
}

double fracao_perto(MapView<int32_t> de, MapView<int32_t> ate, float tolerancia, long long* total) {
    long long n = 0;
    long long perto = 0;
    bool ate_vazio = true;
    for (int y = 0; y < ate.height && ate_vazio; ++y) {
        for (int x = 0; x < ate.width; ++x) {
            if (ate.at(x, y)) {
                ate_vazio = false;
                break;
            }
        }
    }
    Map<float> d;
    if (!ate_vazio) d = distance_transform(ate, false);
    for (int y = 0; y < de.height; ++y) {
        for (int x = 0; x < de.width; ++x) {
            if (!de.at(x, y)) continue;
            ++n;
            if (!ate_vazio && (ate.at(x, y) || d.view().at(x, y) <= tolerancia)) ++perto;
        }
    }
    *total = n;
    return n > 0 ? static_cast<double>(perto) / n : 0.0;
}

}  // namespace

bool read_bench_list(const std::string& file, std::vector<BenchItem>* items, std::string* error) {
    std::ifstream entrada(file);
    if (!entrada) {
        if (error) *error = "não consegui abrir " + file;
        return false;
    }
    const std::filesystem::path pasta = std::filesystem::path(file).parent_path();
    const auto resolve = [&](const std::string& c) {
        const std::filesystem::path p(c);
        return (p.is_absolute() ? p : pasta / p).lexically_normal().string();
    };
    items->clear();
    std::string linha;
    int numero = 0;
    while (std::getline(entrada, linha)) {
        ++numero;
        const std::vector<std::string> c = campos_da_linha(linha);
        if (c.empty()) continue;
        if (c.size() > 3) {
            if (error) *error = file + ", linha " + std::to_string(numero) + ": mais de três caminhos";
            return false;
        }
        BenchItem item;
        item.image = resolve(c[0]);
        if (c.size() > 1) item.truth = resolve(c[1]);
        if (c.size() > 2) item.seeds = resolve(c[2]);
        items->push_back(std::move(item));
    }
    if (items->empty()) {
        if (error) *error = file + " não tem item nenhum";
        return false;
    }
    return true;
}

SegmentationScore score_masks(MapView<int32_t> prediction, MapView<int32_t> truth, float tolerance) {
    SegmentationScore s;
    long long inter = 0;
    long long p = 0;
    long long g = 0;
    for (int y = 0; y < truth.height; ++y) {
        for (int x = 0; x < truth.width; ++x) {
            const bool a = prediction.at(x, y) != 0;
            const bool b = truth.at(x, y) != 0;
            inter += a && b;
            p += a;
            g += b;
        }
    }
    const long long uniao = p + g - inter;
    // Dois vazios concordam por inteiro.
    s.iou = uniao > 0 ? static_cast<double>(inter) / uniao : 1.0;
    s.dice = p + g > 0 ? 2.0 * inter / (p + g) : 1.0;

    const Map<int32_t> bp = borda(prediction);
    const Map<int32_t> bg = borda(truth);
    long long np = 0;
    long long ng = 0;
    s.boundary_precision = fracao_perto(bp.view(), bg.view(), tolerance, &np);
    s.boundary_recall = fracao_perto(bg.view(), bp.view(), tolerance, &ng);
    if (np == 0 && ng == 0) {
        s.boundary_precision = s.boundary_recall = 1.0;
    }
    const double soma = s.boundary_precision + s.boundary_recall;
    s.boundary_f = soma > 0.0 ? 2.0 * s.boundary_precision * s.boundary_recall / soma : 0.0;
    return s;
}

BenchRow run_bench_item(Chain& chain, const BenchItem& item, const BenchSettings& settings) {
    BenchRow row;
    row.item = item;
    for (const std::string* c : {&item.image, &item.truth, &item.seeds}) {
        if (!c->empty() && !std::filesystem::exists(*c)) {
            row.error = "não existe: " + *c;
            return row;
        }
    }
    std::string erro;
    Image imagem = load_image(item.image, erro);
    if (imagem.empty()) {
        row.error = "imagem: " + erro;
        return row;
    }
    row.width = imagem.width;
    row.height = imagem.height;

    std::shared_ptr<const Map<int32_t>> sementes;
    if (!item.seeds.empty()) {
        Map<int32_t> m = mascara_do_arquivo(item.seeds, &erro, true);
        if (m.empty()) {
            row.error = "sementes: " + erro;
            return row;
        }
        if (m.width != imagem.width || m.height != imagem.height) {
            row.error = "sementes de tamanho diferente da imagem";
            return row;
        }
        sementes = std::make_shared<const Map<int32_t>>(std::move(m));
    }
    for (Stage& stage : chain.stages) {
        if (auto* op = std::get_if<SeedsOp>(&stage.params)) op->replacement = sementes;
    }

    const int n = static_cast<int>(chain.stages.size());
    const int indice = settings.stage_index < 0 ? n - 1 : settings.stage_index;
    if (indice < 0 || indice >= n) {
        row.error = "estágio " + std::to_string(indice) + " não existe";
        return row;
    }

    std::vector<double> tempos;
    std::vector<double> tempos_estagio;
    for (int r = 0; r < std::max(1, settings.repetitions); ++r) {
        // Sem isso a segunda repetição pegaria a IFT do cache e cronometraria
        // nada.
        for (Stage& stage : chain.stages) {
            if (auto* op = std::get_if<IftOp>(&stage.params)) op->cache = std::make_shared<IftCache>();
        }
        const auto t0 = std::chrono::steady_clock::now();
        chain.evaluate(imagem);
        const auto t1 = std::chrono::steady_clock::now();
        tempos.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
        tempos_estagio.push_back(chain.stages[static_cast<std::size_t>(indice)].ms_total);
    }
    std::sort(tempos.begin(), tempos.end());
    std::sort(tempos_estagio.begin(), tempos_estagio.end());
    row.ms_chain = tempos[tempos.size() / 2];
    row.ms_stage = tempos_estagio[tempos_estagio.size() / 2];

    const Stage& stage = chain.stages[static_cast<std::size_t>(indice)];
    const Value& saida = chain.outputs[static_cast<std::size_t>(indice)];
    if (!stage.error.empty()) {
        row.error = stage.error;
        return row;
    }
    if (item.truth.empty()) {
        return row;
    }
    Map<int32_t> gabarito = mascara_do_arquivo(item.truth, &erro, false);
    if (gabarito.empty()) {
        row.error = "gabarito: " + erro;
        return row;
    }
    if (gabarito.width != saida.width() || gabarito.height != saida.height()) {
        row.error = "gabarito de tamanho diferente da saída";
        return row;
    }
    Map<int32_t> mascara(saida.width(), saida.height());
    if (saida.kind == ValueKind::Label) {
        for (std::size_t i = 0; i < mascara.count(); ++i) {
            mascara.data[i] = saida.label.data[i] == settings.object_label ? 1 : 0;
        }
    } else if (saida.kind == ValueKind::Scalar) {
        for (std::size_t i = 0; i < mascara.count(); ++i) {
            mascara.data[i] = saida.scalar.data[i] >= 0.5f ? 1 : 0;
        }
    } else {
        row.error = "o estágio avaliado sai em cor, não dá pra comparar com o gabarito";
        return row;
    }
    row.score = score_masks(mascara.view(), gabarito.view(), settings.tolerance);
    row.scored = true;
    return row;
}

std::string bench_csv_header() {
    return "imagem,gabarito,largura,altura,ms_cadeia,ms_estagio,iou,dice,bf_precisao,"
           "bf_revocacao,bf,erro\n";
}

namespace {

std::string aspas(const std::string& s) {
    if (s.find_first_of(",\"\n") == std::string::npos) return s;
    std::string r = "\"";
    for (char c : s) {
        if (c == '"') r += '"';
        r += c;
    }
    return r + "\"";
}

}  // namespace

std::string bench_csv_row(const BenchRow& row) {
    char numeros[256];
    if (row.scored) {
        std::snprintf(numeros, sizeof(numeros), "%d,%d,%.3f,%.3f,%.6f,%.6f,%.6f,%.6f,%.6f", row.width,
                      row.height, row.ms_chain, row.ms_stage, row.score.iou, row.score.dice,
                      row.score.boundary_precision, row.score.boundary_recall, row.score.boundary_f);
    } else {
        std::snprintf(numeros, sizeof(numeros), "%d,%d,%.3f,%.3f,,,,,", row.width, row.height,
                      row.ms_chain, row.ms_stage);
    }
    return aspas(row.item.image) + "," + aspas(row.item.truth) + "," + numeros + "," +
           aspas(row.error) + "\n";
}

std::string bench_summary(const std::vector<BenchRow>& rows) {
    int medidos = 0;
    int com_erro = 0;
    int cronometrados = 0;
    double iou = 0, dice = 0, bf = 0, ms = 0;
    for (const BenchRow& r : rows) {
        if (!r.error.empty()) {
            ++com_erro;
            continue;
        }
        ++cronometrados;
        ms += r.ms_chain;
        if (!r.scored) continue;
        ++medidos;
        iou += r.score.iou;
        dice += r.score.dice;
        bf += r.score.boundary_f;
    }
    char texto[256];
    if (medidos > 0) {
        std::snprintf(texto, sizeof(texto),
                      "%zu itens, %d medidos, %d com erro: IoU %.4f, Dice %.4f, BF %.4f, %.1f ms por imagem",
                      rows.size(), medidos, com_erro, iou / medidos, dice / medidos, bf / medidos,
                      ms / std::max(1, cronometrados));
    } else {
        std::snprintf(texto, sizeof(texto), "%zu itens, nenhum medido, %d com erro, %.1f ms por imagem",
                      rows.size(), com_erro, ms / std::max(1, cronometrados));
    }
    return texto;
}

namespace {

void uso() {
    std::fprintf(stderr,
                 "uso: aresta bench projeto.aresta lista.txt [opções]\n"
                 "  --estagio N      estágio avaliado, pelo número na cadeia (padrão: o último)\n"
                 "  --saida A.csv    grava o CSV em A.csv em vez da saída padrão\n"
                 "  --tolerancia T   pixels de folga na borda (padrão 2)\n"
                 "  --repeticoes R   roda R vezes e fica com a mediana do tempo (padrão 1)\n"
                 "  --objeto L       rótulo que conta como objeto (padrão 1)\n");
}

}  // namespace

int run_bench_cli(int argc, char** argv) {
    if (argc < 4) {
        uso();
        return 2;
    }
    const std::string projeto = argv[2];
    const std::string lista = argv[3];
    BenchSettings ajustes;
    std::string saida;
    for (int i = 4; i < argc; ++i) {
        const std::string a = argv[i];
        if (i + 1 >= argc) {
            uso();
            return 2;
        }
        const std::string v = argv[++i];
        if (a == "--estagio") ajustes.stage_index = std::atoi(v.c_str());
        else if (a == "--saida") saida = v;
        else if (a == "--tolerancia") ajustes.tolerance = static_cast<float>(std::atof(v.c_str()));
        else if (a == "--repeticoes") ajustes.repetitions = std::max(1, std::atoi(v.c_str()));
        else if (a == "--objeto") ajustes.object_label = std::atoi(v.c_str());
        else {
            uso();
            return 2;
        }
    }

    ProjectChain lido;
    std::string erro;
    if (!read_project_chain(projeto, &lido, &erro)) {
        std::fprintf(stderr, "%s\n", erro.c_str());
        return 1;
    }
    std::vector<BenchItem> itens;
    if (!read_bench_list(lista, &itens, &erro)) {
        std::fprintf(stderr, "%s\n", erro.c_str());
        return 1;
    }

    std::FILE* destino = stdout;
    if (!saida.empty()) {
        destino = std::fopen(saida.c_str(), "w");
        if (!destino) {
            std::fprintf(stderr, "não consegui escrever em %s\n", saida.c_str());
            return 1;
        }
    }
    std::fputs(bench_csv_header().c_str(), destino);
    std::vector<BenchRow> linhas;
    for (std::size_t k = 0; k < itens.size(); ++k) {
        BenchRow r = run_bench_item(lido.chain, itens[k], ajustes);
        std::fputs(bench_csv_row(r).c_str(), destino);
        std::fflush(destino);
        if (r.error.empty()) {
            std::fprintf(stderr, "[%zu/%zu] %s: %.1f ms%s\n", k + 1, itens.size(), itens[k].image.c_str(),
                         r.ms_chain, r.scored ? "" : ", sem gabarito");
        } else {
            std::fprintf(stderr, "[%zu/%zu] %s: %s\n", k + 1, itens.size(), itens[k].image.c_str(),
                         r.error.c_str());
        }
        linhas.push_back(std::move(r));
    }
    if (destino != stdout) std::fclose(destino);
    std::fprintf(stderr, "%s\n", bench_summary(linhas).c_str());
    return 0;
}
