#include "bench_window.h"

#include <filesystem>
#include <fstream>

#include <imgui.h>

#include "app.h"
#include "dialog.h"
#include "project.h"

namespace {

std::string csv(const std::vector<BenchRow>& rows) {
    std::string texto = bench_csv_header();
    for (const BenchRow& r : rows) texto += bench_csv_row(r);
    return texto;
}

void comecar(BenchWindow& w, App& app) {
    w.error.clear();
    w.rows.clear();
    w.next = 0;
    if (!read_bench_list(w.list, &w.items, &w.error)) return;
    ProjectChain copia;
    if (!read_project_text(project_text(app), "documento aberto", &copia, &w.error)) return;
    w.chain = std::make_unique<Chain>(std::move(copia.chain));
    w.settings.stage_index = w.stage;
    w.running = true;
}

}  // namespace

void draw_bench_window(BenchWindow& w, App& app) {
    if (!w.open) {
        return;
    }
    // Um item por quadro: a janela continua respondendo e o Parar funciona.
    if (w.running) {
        if (w.next < w.items.size()) {
            w.rows.push_back(run_bench_item(*w.chain, w.items[w.next], w.settings));
            ++w.next;
        }
        if (w.next >= w.items.size()) {
            w.running = false;
            w.chain.reset();
        }
    }

    ImGui::SetNextWindowSize(ImVec2(620.0f, 460.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Bench", &w.open)) {
        ImGui::End();
        return;
    }

    ImGui::BeginDisabled(w.running);
    ImGui::SetNextItemWidth(-90.0f);
    ImGui::InputTextWithHint("##lista", "arquivo de lista: imagem gabarito [sementes] por linha", w.list,
                             sizeof(w.list));
    ImGui::SameLine();
    if (ImGui::Button("escolher...")) {
        std::string escolhido;
        if (pick_open_file("Lista do dataset", w.list, {{"Lista", {"*.txt", "*.lst"}}, {"Tudo", {"*"}}},
                           &escolhido)
            == PickResult::Chose) {
            std::snprintf(w.list, sizeof(w.list), "%s", escolhido.c_str());
        }
    }

    const int n = static_cast<int>(app.chain.stages.size());
    if (w.stage >= n) w.stage = -1;
    std::string atual = "último estágio";
    if (w.stage >= 0) {
        atual = std::to_string(w.stage) + "  " + op_info(app.chain.stages[static_cast<std::size_t>(w.stage)].params).name;
    }
    ImGui::SetNextItemWidth(220.0f);
    if (ImGui::BeginCombo("avaliado", atual.c_str())) {
        if (ImGui::Selectable("último estágio", w.stage < 0)) w.stage = -1;
        for (int i = 0; i < n; ++i) {
            const std::string nome = std::to_string(i) + "  " + op_info(app.chain.stages[static_cast<std::size_t>(i)].params).name;
            if (ImGui::Selectable(nome.c_str(), w.stage == i)) w.stage = i;
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(90.0f);
    ImGui::InputInt("objeto", &w.settings.object_label);
    ImGui::SetNextItemWidth(220.0f);
    ImGui::SliderFloat("tolerância", &w.settings.tolerance, 0.0f, 10.0f, "%.1f px");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(90.0f);
    ImGui::InputInt("repetições", &w.settings.repetitions);
    w.settings.repetitions = std::max(1, w.settings.repetitions);
    ImGui::EndDisabled();
    ImGui::TextDisabled("rótulo igual ao objeto, ou escalar a partir de 0.5, conta como objeto; "
                        "a cadeia é a do documento aberto");

    if (!w.running) {
        ImGui::BeginDisabled(w.list[0] == 0 || app.chain.stages.empty());
        if (ImGui::Button("Rodar")) comecar(w, app);
        ImGui::EndDisabled();
    } else {
        if (ImGui::Button("Parar")) {
            w.running = false;
            w.chain.reset();
        }
        ImGui::SameLine();
        ImGui::ProgressBar(static_cast<float>(w.next) / std::max<std::size_t>(1, w.items.size()),
                           ImVec2(-1.0f, 0.0f),
                           (std::to_string(w.next) + " de " + std::to_string(w.items.size())).c_str());
    }
    if (!w.error.empty()) {
        ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.4f, 1.0f), "%s", w.error.c_str());
    }

    if (!w.rows.empty()) {
        ImGui::Separator();
        ImGui::TextUnformatted(bench_summary(w.rows).c_str());
        ImGui::BeginDisabled(w.running);
        if (ImGui::SmallButton("copiar CSV")) ImGui::SetClipboardText(csv(w.rows).c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("salvar CSV...")) {
            std::string escolhido;
            if (pick_save_file("Salvar resultado do bench", downloads_folder() + "/bench.csv",
                               {{"CSV", {"*.csv"}}}, &escolhido)
                == PickResult::Chose) {
                std::ofstream saida(escolhido);
                saida << csv(w.rows);
            }
        }
        ImGui::EndDisabled();

        const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY
                                      | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable;
        if (ImGui::BeginTable("##linhas", 6, flags, ImVec2(0.0f, -1.0f))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("imagem", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("IoU", ImGuiTableColumnFlags_WidthFixed, 60.0f);
            ImGui::TableSetupColumn("Dice", ImGuiTableColumnFlags_WidthFixed, 60.0f);
            ImGui::TableSetupColumn("BF", ImGuiTableColumnFlags_WidthFixed, 60.0f);
            ImGui::TableSetupColumn("ms", ImGuiTableColumnFlags_WidthFixed, 60.0f);
            ImGui::TableSetupColumn("erro", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableHeadersRow();
            for (const BenchRow& r : w.rows) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(std::filesystem::path(r.item.image).filename().string().c_str());
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", r.item.image.c_str());
                ImGui::TableNextColumn();
                if (r.scored) ImGui::Text("%.4f", r.score.iou);
                ImGui::TableNextColumn();
                if (r.scored) ImGui::Text("%.4f", r.score.dice);
                ImGui::TableNextColumn();
                if (r.scored) ImGui::Text("%.4f", r.score.boundary_f);
                ImGui::TableNextColumn();
                if (r.error.empty()) ImGui::Text("%.1f", r.ms_chain);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(r.error.c_str());
            }
            ImGui::EndTable();
        }
    }
    ImGui::End();
}

