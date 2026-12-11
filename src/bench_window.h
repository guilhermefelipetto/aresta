#pragma once

#include <memory>
#include <string>
#include <vector>

#include "bench.h"

struct App;

struct BenchWindow {
    bool open = false;
    char list[1024] = {};
    int stage = -1;  // -1 é o último
    BenchSettings settings;

    // Cópia da cadeia do documento, refeita a cada rodada pelo texto do
    // projeto: o bench troca imagem e sementes, e isso não pode vazar pra tela.
    std::unique_ptr<Chain> chain;
    std::vector<BenchItem> items;
    std::vector<BenchRow> rows;
    std::size_t next = 0;
    bool running = false;
    std::string error;
};

void draw_bench_window(BenchWindow& window, App& app);
