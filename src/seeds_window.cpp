#include "seeds_window.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include <imgui.h>

#include "app.h"
#include "chain.h"

namespace {

SeedsOp* op_of(SeedsWindow& window, App& app) {
    const int index = app.chain.index_of(window.editing);
    if (index < 0) {
        return nullptr;
    }
    return std::get_if<SeedsOp>(&app.chain.stages[static_cast<std::size_t>(index)].params);
}

const char* nome_do_rotulo(int label) {
    switch (label) {
        case 1: return "1 objeto";
        case 2: return "2 fundo";
        default: return nullptr;
    }
}

}  // namespace

void attach_seeds_window(SeedsWindow& window, App& app, int stage_id) {
    const int index = app.chain.index_of(stage_id);
    if (index < 0 || !std::get_if<SeedsOp>(&app.chain.stages[static_cast<std::size_t>(index)].params)) {
        return;
    }
    window.editing = stage_id;
    window.open = true;
    window.painting = true;
    window.overlay_revision = -1;
}

void prepare_seed_painting(SeedsWindow& window, App& app) {
    app.canvas.paint_mode = window.open && window.painting && op_of(window, app) != nullptr;
}

void draw_seeds_window(SeedsWindow& window, App& app) {
    if (!window.open) {
        window.painting = false;
        return;
    }
    ImGui::SetNextWindowSize(ImVec2(300.0f, 330.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Sementes", &window.open)) {
        ImGui::End();
        return;
    }

    SeedsOp* op = op_of(window, app);
    if (!op) {
        // Sem ligação, pega o primeiro estágio de sementes que existir.
        for (const Stage& stage : app.chain.stages) {
            if (std::get_if<SeedsOp>(&stage.params)) {
                window.editing = stage.id;
                op = op_of(window, app);
                break;
            }
        }
    }
    if (!op) {
        ImGui::TextDisabled("Nenhum estágio de sementes na cadeia.");
        ImGui::TextDisabled("Operações > Binário > sementes cria um.");
        ImGui::End();
        return;
    }

    ImGui::Checkbox("pintar no canvas", &window.painting);
    ImGui::TextDisabled(window.painting ? "botão esquerdo pinta, o do meio arrasta"
                                        : "o canvas arrasta como sempre");
    ImGui::Spacing();

    for (int k = 1; k <= 6; ++k) {
        const uint32_t cor = seed_color(k);
        const ImVec4 c = ImGui::ColorConvertU32ToFloat4(cor);
        ImGui::PushID(k);
        ImGui::PushStyleColor(ImGuiCol_Button, c);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, c);
        if (ImGui::Button(window.label == k && !window.erase ? "*" : " ", ImVec2(24.0f, 24.0f))) {
            window.label = k;
            window.erase = false;
        }
        ImGui::PopStyleColor(2);
        if (ImGui::IsItemHovered()) {
            const char* nome = nome_do_rotulo(k);
            ImGui::SetTooltip("%s", nome ? nome : ("rótulo " + std::to_string(k)).c_str());
        }
        ImGui::PopID();
        ImGui::SameLine();
    }
    ImGui::Checkbox("apagar", &window.erase);
    const char* nome = nome_do_rotulo(window.label);
    ImGui::TextDisabled("%s", window.erase ? "apagando" : nome ? nome : "rótulo extra");

    ImGui::SetNextItemWidth(-1.0f);
    ImGui::SliderFloat("##raio", &window.radius, 0.5f, 40.0f, "raio %.1f px",
                       ImGuiSliderFlags_Logarithmic);
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::SliderFloat("##opac", &window.opacity, 0.05f, 1.0f, "opacidade %.2f");
    ImGui::Checkbox("mostrar por cima", &window.show);

    ImGui::Separator();
    ImGui::Text("%d traços valendo", op->seeds.active);
    ImGui::SameLine();
    ImGui::TextDisabled("de %zu", op->seeds.strokes.size());

    bool mudou = false;
    ImGui::BeginDisabled(op->seeds.active <= 0);
    if (ImGui::Button("Desfazer")) {
        mudou |= op->seeds.undo();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(op->seeds.active >= static_cast<int>(op->seeds.strokes.size()));
    if (ImGui::Button("Refazer")) {
        mudou |= op->seeds.redo();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(op->seeds.strokes.empty());
    if (ImGui::Button("Limpar")) {
        // Limpar zera a lista inteira, e o desfazer não traz de volta.
        op->seeds = SeedSet{};
        mudou = true;
    }
    ImGui::EndDisabled();

    if (ImGui::IsWindowFocused() || app.canvas.hovering) {
        const ImGuiIO& io = ImGui::GetIO();
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
            mudou |= io.KeyShift ? op->seeds.redo() : op->seeds.undo();
        }
    }

    if (mudou) {
        app.evaluate();
    }
    ImGui::End();
}

void draw_seed_overlay(SeedsWindow& window, App& app) {
    SeedsOp* op = op_of(window, app);
    const Canvas& canvas = app.canvas;
    if (!op || !window.open || !app.texture.valid()) {
        window.stroking = false;
        return;
    }

    if (canvas.paint_mode) {
        if (canvas.paint_down) {
            if (!window.stroking) {
                window.current = SeedStroke{};
                window.current.label = window.label;
                window.current.radius = window.radius;
                window.current.erase = window.erase;
                window.stroking = true;
            }
            const std::size_t n = window.current.points.size();
            const bool longe = n < 2 || std::hypot(canvas.paint_x - window.current.points[n - 2],
                                                   canvas.paint_y - window.current.points[n - 1]) >= 0.5f;
            if (longe) {
                window.current.points.push_back(canvas.paint_x);
                window.current.points.push_back(canvas.paint_y);
            }
        } else if (window.stroking) {
            window.stroking = false;
            if (!window.current.points.empty()) {
                op->seeds.add(std::move(window.current));
                app.evaluate();
            }
            window.current = SeedStroke{};
        }
    }

    if (!window.show) {
        return;
    }

    // O overlay sai do mesmo carimbo da cadeia, com o traço em andamento por
    // cima. Desenhar os traços como vetor erraria o apagar.
    const int pontos = static_cast<int>(window.current.points.size());
    if (window.overlay_revision != app.revision || window.overlay_points != pontos
        || window.stroking) {
        SeedSet preview = op->seeds;
        if (window.stroking && !window.current.points.empty()) {
            preview.add(window.current);
        }
        const Map<int32_t> mapa = rasterize_seeds(preview, app.texture.width, app.texture.height);
        std::vector<unsigned char> rgba(mapa.count() * 4, 0);
        const unsigned char alfa = static_cast<unsigned char>(std::clamp(window.opacity, 0.0f, 1.0f) * 255.0f);
        for (std::size_t i = 0; i < mapa.count(); ++i) {
            const uint32_t cor = seed_color(mapa.data[i]);
            if (cor == 0) continue;
            rgba[i * 4 + 0] = static_cast<unsigned char>(cor & 0xff);
            rgba[i * 4 + 1] = static_cast<unsigned char>((cor >> 8) & 0xff);
            rgba[i * 4 + 2] = static_cast<unsigned char>((cor >> 16) & 0xff);
            rgba[i * 4 + 3] = alfa;
        }
        upload_rgba8(window.overlay, rgba.data(), mapa.width, mapa.height);
        window.overlay_revision = app.revision;
        window.overlay_points = pontos;
    }

    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 a(canvas.area_x0, canvas.area_y0);
    draw->PushClipRect(a, ImVec2(a.x + canvas.view_w, a.y + canvas.view_h), true);
    const ImVec2 p0(canvas.image_x0, canvas.image_y0);
    const ImVec2 p1(p0.x + app.texture.width * canvas.zoom, p0.y + app.texture.height * canvas.zoom);
    draw->AddImage(static_cast<ImTextureID>(window.overlay.id), p0, p1);

    // Contorno do pincel no cursor, pra saber o tamanho antes de pintar.
    if (canvas.paint_mode && canvas.hovering) {
        const ImVec2 c(p0.x + canvas.paint_x * canvas.zoom, p0.y + canvas.paint_y * canvas.zoom);
        draw->AddCircle(c, window.radius * canvas.zoom,
                        window.erase ? IM_COL32(240, 240, 240, 220) : seed_color(window.label), 32,
                        1.5f);
    }
    draw->PopClipRect();
}
