#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "chain.h"
#include "map.h"

// Um item do dataset: imagem, gabarito e, opcional, um mapa de sementes que
// substitui os traços dos estágios de sementes.
struct BenchItem {
    std::string image;
    std::string truth;
    std::string seeds;
};

// O arquivo de lista: um item por linha, caminhos separados por espaço ou
// tabulação, relativos à pasta da lista. Linha vazia e o que vem depois de #
// não contam. Caminho com espaço vai entre aspas.
bool read_bench_list(const std::string& file, std::vector<BenchItem>* items, std::string* error);

struct SegmentationScore {
    double iou = 0.0;
    double dice = 0.0;
    double boundary_precision = 0.0;
    double boundary_recall = 0.0;
    double boundary_f = 0.0;
};

// Máscaras de objeto (diferente de zero) do mesmo tamanho. A borda é o pixel
// de objeto com vizinho de 4 fora do objeto; um pixel de borda conta como
// acerto se houver borda do outro lado a até `tolerance` pixels.
SegmentationScore score_masks(MapView<int32_t> prediction, MapView<int32_t> truth,
                              float tolerance);

struct BenchSettings {
    int stage_index = -1;  // -1 é o último estágio
    int object_label = 1;
    float tolerance = 2.0f;
    int repetitions = 1;
};

struct BenchRow {
    BenchItem item;
    int width = 0;
    int height = 0;
    double ms_chain = 0.0;  // mediana das repetições, a cadeia inteira
    double ms_stage = 0.0;  // o que o estágio avaliado e as entradas dele custaram
    bool scored = false;
    SegmentationScore score;
    std::string error;
};

// Roda a cadeia sobre um item e mede. A cadeia é modificada (saídas e caches),
// então quem chama passa uma cópia, não a do documento aberto.
BenchRow run_bench_item(Chain& chain, const BenchItem& item, const BenchSettings& settings);

std::string bench_csv_header();
std::string bench_csv_row(const BenchRow& row);

// Médias das linhas que mediram, pra mostrar no fim.
std::string bench_summary(const std::vector<BenchRow>& rows);

// `aresta bench projeto lista [opções]`, sem janela. Devolve o código de saída.
int run_bench_cli(int argc, char** argv);
