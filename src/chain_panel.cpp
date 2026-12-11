#include "chain_panel.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

#include <imgui.h>

#include "app.h"
#include "chain.h"
#include "glip_bridge.h"

namespace {

// Onde cada estágio ficou na tela, pra desenhar os fios depois que a lista
// inteira já foi submetida.
struct Row {
    int id;
    float y;
};

// Um fio por ligação. `lane` é a coluna que ele ocupa na margem: ligação entre
// estágios vizinhos fica rente, ligação que pula gente sai mais pra fora pra
// não passar por cima dos pontos do meio.
struct Link {
    int from;
    int to;
    int lane;
    bool highlight;
};

std::vector<Link> build_links(const Chain& chain, int viewed) {
    std::vector<Link> links;
    for (std::size_t i = 0; i < chain.stages.size(); ++i) {
        for (int input : chain.stages[i].inputs) {
            const int from = chain.index_of(input);
            if (from < 0) {
                continue;
            }
            links.push_back({from, static_cast<int>(i), 0,
                             static_cast<int>(i) == viewed || from == viewed});
        }
    }

    // Guloso: cada fio pega a coluna mais interna que ninguém sobreposto usa.
    std::sort(links.begin(), links.end(), [](const Link& a, const Link& b) {
        return (a.to - a.from) < (b.to - b.from);
    });
    for (std::size_t i = 0; i < links.size(); ++i) {
        for (int lane = 0;; ++lane) {
            bool livre = true;
            for (std::size_t j = 0; j < i && livre; ++j) {
                livre = links[j].lane != lane || links[j].to <= links[i].from ||
                        links[j].from >= links[i].to;
            }
            if (livre) {
                links[i].lane = lane;
                break;
            }
        }
    }
    return links;
}

void draw_links(const std::vector<Link>& links, const std::vector<Row>& rows, float dot_x) {
    ImDrawList* draw = ImGui::GetWindowDrawList();

    for (const Link& link : links) {
        if (link.from >= static_cast<int>(rows.size()) ||
            link.to >= static_cast<int>(rows.size())) {
            continue;
        }
        const float y0 = rows[static_cast<std::size_t>(link.from)].y;
        const float y1 = rows[static_cast<std::size_t>(link.to)].y;
        const ImU32 tint = link.highlight ? IM_COL32(120, 170, 240, 255) : IM_COL32(80, 80, 92, 255);

        if (link.lane == 0) {
            draw->AddLine(ImVec2(dot_x, y0), ImVec2(dot_x, y1), tint, 1.6f);
            continue;
        }
        const float bow = dot_x - 7.0f * static_cast<float>(link.lane);
        const float pull = std::min(24.0f, (y1 - y0) * 0.35f);
        draw->AddBezierCubic(ImVec2(dot_x, y0), ImVec2(bow, y0 + pull), ImVec2(bow, y1 - pull),
                             ImVec2(dot_x, y1), tint, 1.6f);
    }

    for (const Row& row : rows) {
        draw->AddCircleFilled(ImVec2(dot_x, row.y), 3.5f, IM_COL32(150, 150, 165, 255));
    }
}

}  // namespace

namespace {

// Texto de apoio quebra linha conforme o painel: a nota do Otsu e o resumo de
// uma convolução passam fácil da largura, e TextDisabled não envolve.
void apoio(const char* texto) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", texto);
    ImGui::PopStyleColor();
}

void aviso(const char* texto) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.9f, 0.45f, 0.45f, 1.0f));
    ImGui::TextWrapped("%s", texto);
    ImGui::PopStyleColor();
}

struct Entry {
    const char* group;  // nullptr fica solto na raiz
    const char* label;
    OpParams params;
    const char* needs;
};

// Uma entrada. Devolve true se acrescentou.
bool draw_entry(App& app, const Entry& entry, int viewed_id) {
    const bool ready = app.chain.can_add(entry.params);
    OpParams bridge = SourceOp{};
    const bool bridged = !ready && bridge_for(app.chain, entry.params, &bridge);
    const char* via = bridged ? op_info(bridge).name : nullptr;
    char shortcut[48] = {};
    if (via) {
        std::snprintf(shortcut, sizeof(shortcut), "via %s", via);
    }

    bool added = false;
    if (ImGui::MenuItem(entry.label, via ? shortcut : nullptr, false, ready || bridged)) {
        // Entra logo depois do que está selecionado, não no fim: quem
        // acrescenta operação quer continuar dali.
        int depois = app.viewed + 1;
        int input = viewed_id;
        if (bridged) {
            input = app.chain.add(bridge, viewed_id, depois);
            ++depois;
        }
        app.viewed = app.chain.index_of(app.chain.add(entry.params, input, depois));
        added = true;
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        if (bridged) {
            ImGui::SetTooltip("acrescenta um estágio de %s antes, e deixa ele na cadeia\n"
                              "pra você trocar o canal ou o limiar depois",
                              via);
        } else if (!ready) {
            ImGui::SetTooltip("precisa de %s antes", entry.needs);
        }
    }
    return added;
}

}  // namespace

bool draw_operation_items(App& app) {
    static const Entry entries[] = {
        {"Tom", "exposição", ExposureOp{}, "um estágio de cor"},
        {"Tom", "contraste", ContrastOp{}, "um estágio de cor"},
        {"Tom", "gama", GammaOp{}, "um estágio de cor"},
        {"Tom", "inverter", InvertOp{}, "um estágio qualquer"},
        {"Tom", "curva", CurveOp{}, "um estágio de cor ou escalar"},
        {"Tom", "plano de bit", BitPlaneOp{}, "um estágio de cor ou escalar"},

        {"Histograma", "equalizar", EqualizeOp{}, "um estágio de cor ou escalar"},
        {"Histograma", "clahe", ClaheOp{}, "um estágio de cor ou escalar"},
        {"Histograma", "alongar", StretchOp{}, "um estágio de cor ou escalar"},
        {"Histograma", "casar histograma", MatchOp{}, "dois estágios de cor ou escalar"},

        {"Vizinhança", "convolução", ConvolveOp{}, "um estágio de cor ou escalar"},
        {"Vizinhança", "média", MeanOp{}, "um estágio de cor ou escalar"},
        {"Vizinhança", "filtro de ordem", RankOp{}, "um estágio de cor ou escalar"},
        {"Vizinhança", "redução adaptativa", AdaptiveOp{}, "um estágio de cor ou escalar"},
        {"Vizinhança", "mediana adaptativa", AdaptiveMedianOp{}, "um estágio de cor ou escalar"},
        {"Vizinhança", "bilateral", BilateralOp{}, "um estágio de cor ou escalar"},
        {"Vizinhança", "non-local means", NonLocalMeansOp{}, "um estágio de cor ou escalar"},
        {"Vizinhança", "filtro guiado", GuidedOp{}, "um estágio de cor ou escalar"},

        {"Frequência", "espectro", SpectrumOp{}, "um estágio de cor ou escalar"},
        {"Frequência", "filtro de frequência", FreqFilterOp{}, "um estágio de cor ou escalar"},
        {"Frequência", "notch", NotchOp{}, "um estágio de cor ou escalar"},
        {"Frequência", "degradar", DegradeOp{}, "um estágio de cor ou escalar"},
        {"Frequência", "restaurar", RestoreOp{}, "um estágio de cor ou escalar"},

        {"Wavelets", "pirâmide", PyramidOp{}, "um estágio de cor ou escalar"},
        {"Wavelets", "DWT", DwtOp{}, "um estágio de cor ou escalar"},
        {"Wavelets", "limiar de wavelet", WaveletShrinkOp{}, "um estágio de cor ou escalar"},

        {"Cor", "canal", ChannelOp{}, "um estágio de cor"},
        {"Cor", "compor", ComposeOp{}, "três estágios escalares"},
        {"Cor", "gradiente de cor", ColorGradientOp{}, "um estágio de cor"},
        {"Cor", "distância de cor", ColorDistanceOp{}, "um estágio de cor"},
        {"Cor", "distância à amostra", SampleDistanceOp{}, "uma imagem de cor e uma amostra de rótulo"},
        {"Cor", "pseudo-cor", PseudoColorOp{}, "um estágio escalar"},

        {"Binário", "threshold", ThresholdOp{}, "um estágio escalar, tipo canal"},
        {"Binário", "limiar local", AdaptiveThresholdOp{}, "um estágio escalar"},
        {"Binário", "multi-Otsu", MultiOtsuOp{}, "um estágio escalar"},
        {"Binário", "canny", CannyOp{}, "um estágio escalar"},
        {"Binário", "zero-crossings", LogEdgeOp{}, "um estágio escalar"},
        {"Binário", "acumulador de Hough", HoughAccumulatorOp{}, "um estágio de rótulo"},
        {"Binário", "retas de Hough", HoughLinesOp{}, "um estágio de rótulo"},
        {"Binário", "círculos de Hough", HoughCirclesOp{}, "um estágio de rótulo"},
        {"Binário", "watershed", WatershedOp{}, "um relevo escalar, marcadores e máscara"},
        {"Binário", "crescer região", RegionGrowOp{}, "uma imagem escalar e sementes de rótulo"},
        {"Binário", "dividir e fundir", SplitMergeOp{}, "um estágio escalar"},
        {"Binário", "morfologia", MorphologyOp{}, "um estágio escalar ou de rótulo"},
        {"Binário", "hit-or-miss", HitMissOp{}, "um estágio de rótulo"},
        {"Binário", "afinar", ThinOp{}, "um estágio de rótulo"},
        {"Binário", "preencher buracos", FillHolesOp{}, "um estágio de rótulo"},
        {"Binário", "reconstruir", ReconstructOp{}, "dois estágios de rótulo"},
        {"Binário", "componentes", ComponentsOp{}, "um estágio de rótulo, tipo threshold"},
        {"Binário", "distância", DistanceOp{}, "um estágio de rótulo"},
        {"Binário", "granulometria", GranulometryOp{}, "um estágio escalar"},
        {"Binário", "SLIC", SlicOp{}, "um estágio de cor"},
        {"Binário", "sementes", SeedsOp{}, "um estágio qualquer, só pelo tamanho"},
        {"Binário", "IFT", IftOp{}, "um peso escalar e sementes de rótulo"},
        {"Binário", "graph cut", GraphCutOp{}, "um escalar e sementes de rótulo"},
        {"Binário", "random walker", RandomWalkerOp{}, "um escalar e sementes de rótulo"},
        {"Binário", "Felzenszwalb", FelzenszwalbOp{}, "um estágio de cor"},

        {"Geometria", "redimensionar", ResizeOp{}, "um estágio qualquer"},
        {"Geometria", "girar", RotateOp{}, "um estágio qualquer"},
        {"Geometria", "recortar", CropOp{}, "um estágio qualquer"},
        {"Geometria", "espelhar", FlipOp{}, "um estágio qualquer"},
        {"Geometria", "quantizar", QuantizeOp{}, "um estágio de cor ou escalar"},

        {nullptr, "combinar", CombineOp{}, "dois estágios do mesmo tipo"},
        {nullptr, "métricas", MetricsOp{}, "dois estágios do mesmo tipo"},
        {nullptr, "co-ocorrência", CooccurrenceOp{}, "um estágio escalar"},
        {nullptr, "correlação", TemplateMatchOp{}, "imagem e gabarito escalares"},
        {nullptr, "overlay", OverlayOp{}, "um estágio de cor e um de rótulo"},
        {nullptr, "ruído", NoiseOp{}, "um estágio de cor ou escalar"},
    };

    const int viewed_id = (app.viewed >= 0 &&
                           app.viewed < static_cast<int>(app.chain.stages.size()))
                              ? app.chain.stages[app.viewed].id
                              : -1;

    bool added = false;
    const char* grupo = nullptr;
    bool aberto = false;
    bool primeiro_solto = true;

    const auto fechar = [&] {
        if (aberto) {
            ImGui::EndMenu();
            aberto = false;
        }
        grupo = nullptr;
    };

    for (const Entry& entry : entries) {
        if (entry.group) {
            // Guardar o grupo separado de "o submenu abriu" importa: submenu
            // fechado devolve false, e sem isso cada item pediria um submenu
            // novo com o mesmo nome.
            if (!grupo || std::strcmp(grupo, entry.group) != 0) {
                fechar();
                grupo = entry.group;
                aberto = ImGui::BeginMenu(entry.group);
            }
            if (aberto) {
                added |= draw_entry(app, entry, viewed_id);
            }
            continue;
        }

        fechar();
        if (primeiro_solto) {
            ImGui::Separator();
            primeiro_solto = false;
        }
        added |= draw_entry(app, entry, viewed_id);
    }
    fechar();
    return added;
}

void draw_chain_panel(App& app, bool dirty_from_outside) {
    ImGui::Begin("Cadeia");
    if (app.source.empty()) {
        ImGui::TextDisabled("Nenhuma imagem.");
    } else {
        bool dirty = dirty_from_outside;

        if (ImGui::Button("Adicionar operação", ImVec2(-1.0f, 0.0f))) {
            ImGui::OpenPopup("adicionar");
        }
        if (ImGui::BeginPopup("adicionar")) {
            if (draw_operation_items(app)) {
                dirty = true;
            }
            ImGui::EndPopup();
        }

        ImGui::Checkbox("abrir só o selecionado", &app.chain_compact);

        ImGui::Spacing();
        int to_remove = -1;

        const std::vector<Link> links = build_links(app.chain, app.viewed);
        int lanes = 0;
        for (const Link& link : links) {
            lanes = std::max(lanes, link.lane);
        }
        const float gutter = 14.0f + 7.0f * static_cast<float>(lanes);
        const float panel_x = ImGui::GetCursorScreenPos().x;
        std::vector<Row> rows;
        rows.reserve(app.chain.stages.size());

        for (std::size_t i = 0; i < app.chain.stages.size(); ++i) {
            Stage& stage = app.chain.stages[i];
            const OpInfo info = op_info(stage.params);
            ImGui::PushID(stage.id);

            const ValueKind produced = (i < app.chain.outputs.size() &&
                                        !app.chain.outputs[i].empty())
                                           ? app.chain.outputs[i].kind
                                           : info.output;
            char label[160];
            std::snprintf(label, sizeof(label), "%zu   %-11s -> %s", i, info.name,
                          kind_name(produced));
            ImGui::Indent(gutter);

            const bool is_viewed = app.viewed == static_cast<int>(i);
            const bool is_pinned = app.pinned == stage.id;
            const float pin_width = 38.0f;

            if (ImGui::Selectable(label, is_viewed,
                                  ImGuiSelectableFlags_None,
                                  ImVec2(ImGui::GetContentRegionAvail().x - pin_width, 0.0f))) {
                app.viewed = static_cast<int>(i);
                app.upload_view();
            }
            if (is_viewed && dirty) {
                ImGui::SetScrollHereY(0.6f);
            }
            rows.push_back({stage.id,
                            (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f});

            // Tempo colado na direita da linha, apagado. Desenhado direto na
            // lista em vez de virar widget: assim não empurra o layout nem
            // rouba clique do Selectable que está embaixo. Abaixo de 0.05 ms
            // não aparece, senão a cadeia vira parede de "0.0 ms" sem dizer
            // nada, e o número deixa de chamar atenção justo onde ele importa.
            char tempo[32] = {};
            bool tempo_pendente = stage.ms >= 0.05;
            if (tempo_pendente) {
                std::snprintf(tempo, sizeof(tempo), "%.1f ms", stage.ms);
                const ImVec2 canto_min = ImGui::GetItemRectMin();
                const ImVec2 canto_max = ImGui::GetItemRectMax();
                const float x = canto_max.x - ImGui::CalcTextSize(tempo).x - 4.0f;

                // Nome comprido em painel estreito chegaria embaixo do número.
                // Aí o tempo desce pra linha do resumo, que é curta e quase
                // sempre tem folga. Texto encavalado não se lê.
                if (x > canto_min.x + ImGui::CalcTextSize(label).x + 12.0f) {
                    ImGui::GetWindowDrawList()->AddText(
                        ImVec2(x, canto_min.y + (canto_max.y - canto_min.y
                                                 - ImGui::GetTextLineHeight()) * 0.5f),
                        ImGui::GetColorU32(ImGuiCol_TextDisabled), tempo);
                    tempo_pendente = false;
                }
            }

            ImGui::SameLine();
            if (is_pinned) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_HeaderActive));
            }
            if (ImGui::SmallButton("ver")) {
                app.pinned = is_pinned ? -1 : stage.id;
                app.upload_view();
            }
            if (is_pinned) {
                ImGui::PopStyleColor();
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip(is_pinned ? "solta a tela, ela volta a seguir a seleção"
                                            : "prende a tela neste estágio");
            }

            ImGui::Indent();
            const bool aberto = is_viewed || !app.chain_compact;

            // No estágio aberto vale o detalhe, porque ali você já está
            // olhando um de cada vez.
            if (aberto && stage.ms_total >= 0.05) {
                char detalhe[96];
                std::snprintf(detalhe, sizeof(detalhe), "%.2f ms nessa, %.2f ms até aqui",
                              stage.ms, stage.ms_total);
                apoio(detalhe);
            }

            const std::string resumo = stage_summary(stage.params);
            if (tempo_pendente && !resumo.empty()) {
                apoio(resumo.c_str());
                const ImVec2 canto_min = ImGui::GetItemRectMin();
                ImGui::GetWindowDrawList()->AddText(
                    ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x
                               - ImGui::CalcTextSize(tempo).x - 4.0f,
                           canto_min.y),
                    ImGui::GetColorU32(ImGuiCol_TextDisabled), tempo);
            } else if (!resumo.empty()) {
                apoio(resumo.c_str());
            }

            for (int k = 0; aberto && k < info.input_count; ++k) {
                const int current =
                    (k < static_cast<int>(stage.inputs.size())) ? stage.inputs[k] : -1;
                const int current_idx = app.chain.index_of(current);
                const char* slot = input_label(stage.params, k);

                char preview[128];
                if (current_idx >= 0) {
                    std::snprintf(preview, sizeof(preview), "%s: %d %s", slot, current_idx,
                                  op_info(app.chain.stages[current_idx].params).name);
                } else {
                    std::snprintf(preview, sizeof(preview), "%s: (nada)", slot);
                }

                ImGui::PushID(k);
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::BeginCombo("##entrada", preview)) {
                    for (std::size_t j = 0; j < i; ++j) {
                        if (!app.chain.can_feed(info, k, static_cast<int>(j))) {
                            continue;
                        }

                        std::string detalhe = stage_summary(app.chain.stages[j].params);
                        if (detalhe.empty() && app.chain.stages[j].inputs.size() == 1) {
                            const int veio = app.chain.index_of(app.chain.stages[j].inputs[0]);
                            if (veio >= 0) {
                                detalhe = "de " + std::to_string(veio) + " " +
                                          op_info(app.chain.stages[veio].params).name;
                            }
                        }

                        char option[192];
                        std::snprintf(option, sizeof(option), "%zu %s%s%s", j,
                                      op_info(app.chain.stages[j].params).name,
                                      detalhe.empty() ? "" : "   ", detalhe.c_str());
                        if (ImGui::Selectable(option, app.chain.stages[j].id == current)) {
                            if (k < static_cast<int>(stage.inputs.size())) {
                                stage.inputs[k] = app.chain.stages[j].id;
                                dirty = true;
                            }
                        }
                    }
                    ImGui::EndCombo();
                }
                ImGui::PopID();
            }

            if (aberto) {
                ImGui::SetNextItemWidth(-1.0f);
                if (auto* op = std::get_if<ConvolveOp>(&stage.params)) {
                    int caminho = static_cast<int>(op->path);
                    if (ImGui::Combo("##p", &caminho,
                                     "automático\0espacial\0frequência\0")) {
                        op->path = static_cast<ConvPath>(caminho);
                        dirty = true;
                    }
                    apoio("o kernel se edita em Ferramentas > Kernel");
                } else if (auto* op = std::get_if<ExposureOp>(&stage.params)) {
                    dirty |= ImGui::SliderFloat("##p", &op->stops, -3.0f, 3.0f, "%.2f EV");
                } else if (auto* op = std::get_if<ContrastOp>(&stage.params)) {
                    dirty |= ImGui::SliderFloat("##p", &op->amount, -0.9f, 2.0f, "%.2f");
                } else if (auto* op = std::get_if<GammaOp>(&stage.params)) {
                    dirty |= ImGui::SliderFloat("##p", &op->gamma, 0.2f, 4.0f, "%.2f");
                } else if (auto* op = std::get_if<ThresholdOp>(&stage.params)) {
                    // Faixa da entrada, pra converter entre unidades sem mover
                    // o corte de lugar.
                    float lo = 0.0f;
                    float hi = 1.0f;
                    if (!stage.inputs.empty()) {
                        const int fonte = app.chain.index_of(stage.inputs[0]);
                        if (fonte >= 0 && fonte < static_cast<int>(app.chain.outputs.size()) &&
                            app.chain.outputs[fonte].kind == ValueKind::Scalar &&
                            !app.chain.outputs[fonte].empty()) {
                            scalar_range(app.chain.outputs[fonte].scalar.view(), &lo, &hi);
                        }
                    }
                    const float span = (hi > lo) ? (hi - lo) : 1.0f;
                    const float maximo = static_cast<float>((1 << op->bits) - 1);

                    ImGui::BeginDisabled(op->otsu);
                    int unit = static_cast<int>(op->unit);
                    if (ImGui::Combo("##p", &unit, "absoluto\0fração\0nível\0")) {
                        const float absoluto = threshold_absolute(*op, lo, hi);
                        op->unit = static_cast<ThresholdUnit>(unit);
                        switch (op->unit) {
                            case ThresholdUnit::Absolute:
                                op->level = absoluto;
                                break;
                            case ThresholdUnit::Fraction:
                                op->level = (absoluto - lo) / span;
                                break;
                            default:
                                op->level = (absoluto - lo) / span * maximo;
                                break;
                        }
                        dirty = true;
                    }

                    ImGui::SetNextItemWidth(-1.0f);
                    switch (op->unit) {
                        case ThresholdUnit::Absolute:
                            dirty |= ImGui::DragFloat("##l", &op->level, 0.002f, -1000.0f, 1000.0f,
                                                      "%.4f");
                            break;
                        case ThresholdUnit::Fraction:
                            dirty |= ImGui::SliderFloat("##l", &op->level, 0.0f, 1.0f,
                                                        "%.4f da faixa");
                            break;
                        default: {
                            dirty |= ImGui::SliderFloat("##l", &op->level, 0.0f, maximo,
                                                        "nível %.0f");
                            static const int tabela[4] = {8, 10, 12, 16};
                            int escolha = 0;
                            for (int i = 0; i < 4; ++i) {
                                if (tabela[i] == op->bits) {
                                    escolha = i;
                                }
                            }
                            ImGui::SetNextItemWidth(-1.0f);
                            if (ImGui::Combo("##bits", &escolha,
                                             "8 bits\0 10 bits\0 12 bits\0 16 bits\0")) {
                                // Reescala junto, senão nível 128 de 255 vira
                                // 128 de 1023 e o corte pula de lugar.
                                const float fracao = op->level / maximo;
                                op->bits = tabela[escolha];
                                op->level = fracao * static_cast<float>((1 << op->bits) - 1);
                                dirty = true;
                            }
                            break;
                        }
                    }
                    ImGui::EndDisabled();

                    if (!op->otsu) {
                        char resolvido[96];
                        std::snprintf(resolvido, sizeof(resolvido),
                                      "corta em %.4f, mapa de %.4f a %.4f",
                                      threshold_absolute(*op, lo, hi), lo, hi);
                        apoio(resolvido);
                    }
                    dirty |= ImGui::Checkbox("Otsu", &op->otsu);
                } else if (auto* op = std::get_if<OverlayOp>(&stage.params)) {
                    dirty |= ImGui::SliderFloat("##p", &op->opacity, 0.0f, 1.0f, "%.2f");
                } else if (auto* op = std::get_if<ChannelOp>(&stage.params)) {
                    int space = static_cast<int>(op->space);
                    if (ImGui::Combo("##p", &space, "RGB\0HSV\0HSI\0Lab\0YCbCr\0CMY\0")) {
                        op->space = static_cast<Space>(space);
                        if (op->space != Space::RGB && op->component == channel_luma) {
                            op->component = 0;
                        }
                        dirty = true;
                    }

                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::BeginCombo("##comp",
                                          op->component == channel_luma
                                              ? "luminância"
                                              : component_name(op->space, op->component))) {
                        for (int i = 0; i < 3; ++i) {
                            if (ImGui::Selectable(component_name(op->space, i),
                                                  op->component == i)) {
                                op->component = i;
                                dirty = true;
                            }
                        }
                        if (op->space == Space::RGB &&
                            ImGui::Selectable("luminância", op->component == channel_luma)) {
                            op->component = channel_luma;
                            dirty = true;
                        }
                        ImGui::EndCombo();
                    }

                    if (op->space == Space::RGB && op->component == channel_luma) {
                        struct Preset {
                            const char* label;
                            float weight[3];
                            bool on_srgb;
                        };
                        static const Preset presets[] = {
                            {"Rec. 709 (linear)", {0.2126f, 0.7152f, 0.0722f}, false},
                            {"Rec. 601 (gama)", {0.299f, 0.587f, 0.114f}, true},
                            {"Rec. 2020 (linear)", {0.2627f, 0.6780f, 0.0593f}, false},
                            {"média simples", {1.0f / 3, 1.0f / 3, 1.0f / 3}, false},
                        };
                        int chosen = -1;
                        for (int p = 0; p < 4; ++p) {
                            if (op->on_srgb == presets[p].on_srgb &&
                                std::fabs(op->weight[0] - presets[p].weight[0]) < 1e-4f &&
                                std::fabs(op->weight[1] - presets[p].weight[1]) < 1e-4f &&
                                std::fabs(op->weight[2] - presets[p].weight[2]) < 1e-4f) {
                                chosen = p;
                                break;
                            }
                        }
                        ImGui::SetNextItemWidth(-1.0f);
                        if (ImGui::BeginCombo("##pesos",
                                              chosen >= 0 ? presets[chosen].label : "à mão")) {
                            for (int p = 0; p < 4; ++p) {
                                if (ImGui::Selectable(presets[p].label, chosen == p)) {
                                    for (int ch = 0; ch < 3; ++ch) {
                                        op->weight[ch] = presets[p].weight[ch];
                                    }
                                    op->on_srgb = presets[p].on_srgb;
                                    dirty = true;
                                }
                            }
                            ImGui::EndCombo();
                        }
                        ImGui::SetNextItemWidth(-1.0f);
                        dirty |= ImGui::DragFloat3("##w", op->weight, 0.002f, -2.0f, 2.0f, "%.4f");
                        dirty |= ImGui::Checkbox("sobre sRGB", &op->on_srgb);
                        ImGui::SameLine();
                        ImGui::TextDisabled("soma %.4f",
                                            op->weight[0] + op->weight[1] + op->weight[2]);
                    } else {
                        float lo = 0.0f;
                        float hi = 1.0f;
                        component_range(op->space, op->component, &lo, &hi);
                        char faixa[64];
                        std::snprintf(faixa, sizeof(faixa), "faixa natural %.0f a %.0f", lo, hi);
                        apoio(faixa);
                    }
                } else if (auto* op = std::get_if<ComposeOp>(&stage.params)) {
                    int space = static_cast<int>(op->space);
                    if (ImGui::Combo("##p", &space, "RGB\0HSV\0HSI\0Lab\0YCbCr\0CMY\0")) {
                        op->space = static_cast<Space>(space);
                        dirty = true;
                    }
                    char partes[128];
                    std::snprintf(partes, sizeof(partes), "%s, %s, %s",
                                  component_name(op->space, 0), component_name(op->space, 1),
                                  component_name(op->space, 2));
                    apoio(partes);
                } else if (auto* op = std::get_if<ColorGradientOp>(&stage.params)) {
                    int space = static_cast<int>(op->space);
                    if (ImGui::Combo("##p", &space, "RGB\0HSV\0HSI\0Lab\0YCbCr\0CMY\0")) {
                        op->space = static_cast<Space>(space);
                        dirty = true;
                    }
                } else if (auto* op = std::get_if<ColorDistanceOp>(&stage.params)) {
                    int space = static_cast<int>(op->space);
                    if (ImGui::Combo("##p", &space, "RGB\0HSV\0HSI\0Lab\0YCbCr\0CMY\0")) {
                        op->space = static_cast<Space>(space);
                        dirty = true;
                    }
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::ColorEdit3("##alvo", op->reference,
                                               ImGuiColorEditFlags_NoInputs |
                                                   ImGuiColorEditFlags_PickerHueWheel);
                    apoio("a cor de referência é dada em sRGB");
                } else if (auto* op = std::get_if<PseudoColorOp>(&stage.params)) {
                    int map = static_cast<int>(op->map);
                    if (ImGui::Combo("##p", &map, "cinza\0viridis\0magma\0turbo\0quente\0")) {
                        op->map = static_cast<Colormap>(map);
                        dirty = true;
                    }
                } else if (auto* op = std::get_if<StretchOp>(&stage.params)) {
                    dirty |= ImGui::DragFloatRange2("##p", &op->low, &op->high, 0.05f, 0.0f, 100.0f,
                                                    "%.2f", "%.2f");
                } else if (auto* op = std::get_if<SampleDistanceOp>(&stage.params)) {
                    int metrica = static_cast<int>(op->metric);
                    if (ImGui::Combo("##p", &metrica, "euclidiana\0caixa\0Mahalanobis\0")) {
                        op->metric = static_cast<SampleMetric>(metrica);
                        dirty = true;
                    }
                    ImGui::SetNextItemWidth(-1.0f);
                    const Space espacos[] = {Space::RGB, Space::Lab, Space::YCbCr};
                    int atual = op->space == Space::Lab ? 1 : op->space == Space::YCbCr ? 2 : 0;
                    if (ImGui::Combo("##e", &atual, "RGB\0Lab\0YCbCr\0")) {
                        op->space = espacos[atual];
                        dirty = true;
                    }
                    apoio(op->metric == SampleMetric::Euclidean
                              ? "esfera em volta da média, na unidade do espaço"
                              : op->metric == SampleMetric::Box
                                    ? "maior desvio por eixo, em sigmas: a caixa do livro"
                                    : "elipsoide da covariância, em sigmas");
                } else if (auto* op = std::get_if<RegionGrowOp>(&stage.params)) {
                    dirty |= ImGui::SliderFloat("##p", &op->threshold, 0.001f, 1.0f,
                                                "até %.3f da referência",
                                                ImGuiSliderFlags_Logarithmic);
                    ImGui::SetNextItemWidth(-1.0f);
                    int rule = static_cast<int>(op->rule);
                    if (ImGui::Combo("##r", &rule, "média da semente\0média corrente\0")) {
                        op->rule = static_cast<GrowRule>(rule);
                        dirty = true;
                    }
                    apoio(op->rule == GrowRule::SeedMean
                              ? "a referência é fixa: a região para onde a intensidade se afasta"
                              : "a referência anda junto e vaza devagar por uma rampa suave");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderFloat("##v", &op->radius, 1.0f, 3.0f, "raio %.2f");
                    dirty |= ImGui::Checkbox("manter o rótulo da semente", &op->keep_seed_label);
                    apoio(op->keep_seed_label
                              ? "sementes de mesmo rótulo saem com o mesmo rótulo"
                              : "cada componente de semente vira uma região própria");
                } else if (auto* op = std::get_if<SplitMergeOp>(&stage.params)) {
                    dirty |= ImGui::SliderFloat("##p", &op->max_sigma, 0.001f, 0.5f,
                                                "desvio até %.3f", ImGuiSliderFlags_Logarithmic);
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderInt("##m", &op->min_size, 1, 64, "bloco mínimo %d");
                    apoio("divide em quadrantes até o desvio passar, depois junta vizinhos "
                          "pela média mais próxima");
                } else if (auto* op = std::get_if<NotchOp>(&stage.params)) {
                    NotchSet& n = op->notches;
                    dirty |= ImGui::SliderInt("##p", &n.count, 1, kMaxNotches, "%d pares");
                    for (int k = 0; k < n.count; ++k) {
                        ImGui::PushID(k);
                        ImGui::SetNextItemWidth(-1.0f);
                        float centro[2] = {n.u[k], n.v[k]};
                        if (ImGui::DragFloat2("##c", centro, 0.1f, -512.0f, 512.0f, "%.1f")) {
                            n.u[k] = centro[0];
                            n.v[k] = centro[1];
                            dirty = true;
                        }
                        ImGui::PopID();
                    }
                    apoio("centro em ciclos pela imagem, a unidade do ruído periódico; o "
                          "simétrico entra junto");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderFloat("##r", &n.radius, 0.2f, 40.0f, "raio %.1f ciclos",
                                                ImGuiSliderFlags_Logarithmic);
                    ImGui::SetNextItemWidth(-1.0f);
                    int shape = static_cast<int>(n.shape);
                    if (ImGui::Combo("##f", &shape, "ideal\0Butterworth\0gaussiano\0")) {
                        n.shape = static_cast<FreqShape>(shape);
                        dirty = true;
                    }
                    if (n.shape == FreqShape::Butterworth) {
                        ImGui::SetNextItemWidth(-1.0f);
                        dirty |= ImGui::SliderInt("##o", &n.order, 1, 8, "ordem %d");
                    }
                    dirty |= ImGui::Checkbox("passar em vez de rejeitar", &n.pass);
                    if (n.pass) {
                        apoio("sobra só o padrão que a rejeição tiraria");
                    }
                    ImGui::SetNextItemWidth(-1.0f);
                    int pad = static_cast<int>(op->pad);
                    if (ImGui::Combo("##pad", &pad, "borda: espelhar\0borda: zero\0")) {
                        op->pad = static_cast<Pad>(pad);
                        dirty = true;
                    }
                } else if (auto* op = std::get_if<TemplateMatchOp>(&stage.params)) {
                    dirty |= ImGui::SliderInt("##p", &op->peaks, 1, 20, "%d picos no resumo");
                    apoio("o gabarito sai de um recorte; um pico apaga em volta a área do "
                          "gabarito");
                } else if (auto* op = std::get_if<PyramidOp>(&stage.params)) {
                    int kind = static_cast<int>(op->kind);
                    if (ImGui::Combo("##p", &kind, "gaussiana\0laplaciana\0")) {
                        op->kind = static_cast<PyramidKind>(kind);
                        dirty = true;
                    }
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderInt("##n", &op->levels, 1, 8, "%d níveis");
                } else if (auto* op = std::get_if<DwtOp>(&stage.params)) {
                    int w = static_cast<int>(op->wavelet);
                    if (ImGui::Combo("##p", &w, "Haar\0db2\0db4\0sym4\0")) {
                        op->wavelet = static_cast<Wavelet>(w);
                        dirty = true;
                    }
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderInt("##n", &op->levels, 1, 8, "%d níveis");
                    dirty |= ImGui::Checkbox("esticar cada sub-banda", &op->per_band);
                    apoio(op->per_band ? "cada sub-banda vai pra 0 a 1 separada: é figura, não "
                                         "coeficiente"
                                       : "coeficientes crus; a aproximação ganha 2x por nível "
                                         "e apaga o resto na tela");
                } else if (auto* op = std::get_if<WaveletShrinkOp>(&stage.params)) {
                    int w = static_cast<int>(op->wavelet);
                    if (ImGui::Combo("##p", &w, "Haar\0db2\0db4\0sym4\0")) {
                        op->wavelet = static_cast<Wavelet>(w);
                        dirty = true;
                    }
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderInt("##n", &op->levels, 1, 8, "%d níveis");
                    ImGui::SetNextItemWidth(-1.0f);
                    int s = static_cast<int>(op->shrink);
                    if (ImGui::Combo("##s", &s, "corte duro\0corte suave\0")) {
                        op->shrink = static_cast<Shrink>(s);
                        dirty = true;
                    }
                    dirty |= ImGui::Checkbox("limiar universal", &op->universal);
                    if (op->universal) {
                        apoio("sigma pela mediana do HH do primeiro nível, vezes raiz de 2 ln N");
                    } else {
                        ImGui::SetNextItemWidth(-1.0f);
                        dirty |= ImGui::SliderFloat("##t", &op->threshold, 0.0005f, 1.0f,
                                                    "limiar %.4f", ImGuiSliderFlags_Logarithmic);
                    }
                } else if (auto* op = std::get_if<CooccurrenceOp>(&stage.params)) {
                    dirty |= ImGui::SliderInt("##p", &op->levels, 2, 256, "%d níveis",
                                              ImGuiSliderFlags_Logarithmic);
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderInt("##dx", &op->dx, -8, 8, "dx %d");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderInt("##dy", &op->dy, -8, 8, "dy %d");
                    dirty |= ImGui::Checkbox("simétrica", &op->symmetric);
                    dirty |= ImGui::Checkbox("faixa da entrada", &op->range_from_input);
                    apoio(op->range_from_input
                              ? "os níveis cobrem do mínimo ao máximo da entrada"
                              : "os níveis cobrem de 0 a 1");
                } else if (auto* op = std::get_if<HoughAccumulatorOp>(&stage.params)) {
                    dirty |= ImGui::SliderInt("##p", &op->thetas, 64, 720, "%d ângulos");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderInt("##r", &op->rhos, 64, 720, "%d distâncias");
                } else if (auto* op = std::get_if<HoughLinesOp>(&stage.params)) {
                    dirty |= ImGui::SliderFloat("##p", &op->threshold, 0.05f, 1.0f, "corte %.2f");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderInt("##n", &op->max_lines, 1, 60, "até %d retas");
                } else if (auto* op = std::get_if<HoughCirclesOp>(&stage.params)) {
                    dirty |= ImGui::DragFloatRange2("##p", &op->min_radius, &op->max_radius, 0.5f,
                                                    2.0f, 300.0f, "raio %.0f", "a %.0f");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderFloat("##s", &op->step, 0.5f, 10.0f, "passo %.1f");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderFloat("##t", &op->threshold, 0.1f, 1.0f, "corte %.2f");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderInt("##n", &op->max_circles, 1, 40, "até %d círculos");
                } else if (auto* op = std::get_if<WatershedOp>(&stage.params)) {
                    dirty |= ImGui::SliderFloat("##p", &op->radius, 1.0f, 2.5f, "raio %.2f");
                    dirty |= ImGui::Checkbox("marcar divisores", &op->lines);
                } else if (auto* op = std::get_if<CannyOp>(&stage.params)) {
                    dirty |= ImGui::SliderFloat("##p", &op->sigma, 0.0f, 5.0f, "sigma %.2f");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::DragFloatRange2("##lim", &op->low, &op->high, 0.002f, 0.0f,
                                                    1.0f, "fraco %.3f", "forte %.3f");
                } else if (auto* op = std::get_if<LogEdgeOp>(&stage.params)) {
                    dirty |= ImGui::SliderFloat("##p", &op->sigma, 0.5f, 6.0f, "sigma %.2f");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderFloat("##s", &op->slope, 0.0f, 0.3f, "corte %.3f");
                } else if (auto* op = std::get_if<AdaptiveThresholdOp>(&stage.params)) {
                    int kind = static_cast<int>(op->kind);
                    if (ImGui::Combo("##p", &kind, "média\0gaussiana\0Sauvola\0")) {
                        op->kind = static_cast<LocalThreshold>(kind);
                        dirty = true;
                    }
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderFloat("##r", &op->radius, 1.0f, 30.0f, "raio %.0f");
                    ImGui::SetNextItemWidth(-1.0f);
                    if (op->kind == LocalThreshold::Sauvola) {
                        dirty |= ImGui::SliderFloat("##k", &op->k, 0.0f, 1.0f, "k %.2f");
                    } else {
                        dirty |= ImGui::DragFloat("##o", &op->offset, 0.001f, -0.5f, 0.5f,
                                                  "desconta %.3f");
                    }
                } else if (auto* op = std::get_if<MultiOtsuOp>(&stage.params)) {
                    dirty |= ImGui::SliderInt("##p", &op->classes, 2, 4, "%d classes");
                } else if (auto* op = std::get_if<RankOp>(&stage.params)) {
                    int kind = static_cast<int>(op->kind);
                    if (ImGui::Combo("##p", &kind,
                                     "mediana\0mínimo\0máximo\0ponto médio\0"
                                     "média alfa-cortada\0")) {
                        op->kind = static_cast<Rank>(kind);
                        dirty = true;
                    }
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderFloat("##raio", &op->radius, 1.0f, 5.0f, "raio %.2f");
                    if (op->kind == Rank::AlphaTrimmed) {
                        ImGui::SetNextItemWidth(-1.0f);
                        dirty |= ImGui::SliderFloat("##alfa", &op->alpha, 0.0f, 0.9f,
                                                    "corta %.0f%%");
                    }
                } else if (auto* op = std::get_if<SpectrumOp>(&stage.params)) {
                    int pad = static_cast<int>(op->pad);
                    if (ImGui::Combo("##p", &pad, "espelhar\0zero\0")) {
                        op->pad = static_cast<Pad>(pad);
                        dirty = true;
                    }
                    dirty |= ImGui::Checkbox("escala log", &op->logarithmic);
                } else if (auto* op = std::get_if<FreqFilterOp>(&stage.params)) {
                    int shape = static_cast<int>(op->shape);
                    if (ImGui::Combo("##p", &shape, "ideal\0Butterworth\0gaussiano\0")) {
                        op->shape = static_cast<FreqShape>(shape);
                        dirty = true;
                    }
                    ImGui::SetNextItemWidth(-1.0f);
                    int kind = static_cast<int>(op->kind);
                    if (ImGui::Combo("##k", &kind,
                                     "passa-baixa\0passa-alta\0passa-faixa\0rejeita-faixa\0")) {
                        op->kind = static_cast<FreqKind>(kind);
                        dirty = true;
                    }
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderFloat("##corte", &op->cutoff, 0.005f, 1.0f,
                                                "corte %.3f", ImGuiSliderFlags_Logarithmic);
                    if (op->shape == FreqShape::Butterworth) {
                        ImGui::SetNextItemWidth(-1.0f);
                        dirty |= ImGui::SliderInt("##ordem", &op->order, 1, 8, "ordem %d");
                    }
                    if (op->kind == FreqKind::BandPass || op->kind == FreqKind::BandReject) {
                        ImGui::SetNextItemWidth(-1.0f);
                        dirty |= ImGui::SliderFloat("##larg", &op->width, 0.005f, 0.5f,
                                                    "largura %.3f", ImGuiSliderFlags_Logarithmic);
                    }
                    ImGui::SetNextItemWidth(-1.0f);
                    int pad = static_cast<int>(op->pad);
                    if (ImGui::Combo("##pad", &pad, "borda: espelhar\0borda: zero\0")) {
                        op->pad = static_cast<Pad>(pad);
                        dirty = true;
                    }
                } else if (auto* op = std::get_if<NoiseOp>(&stage.params)) {
                    int kind = static_cast<int>(op->kind);
                    if (ImGui::Combo("##p", &kind,
                                     "gaussiano\0rayleigh\0gama\0exponencial\0uniforme\0"
                                     "sal e pimenta\0periódico\0")) {
                        op->kind = static_cast<Noise>(kind);
                        dirty = true;
                    }
                    ImGui::SetNextItemWidth(-90.0f);
                    switch (op->kind) {
                        case Noise::Gaussian:
                            dirty |= ImGui::DragFloat("média", &op->a, 0.002f, -1.0f, 1.0f, "%.3f");
                            ImGui::SetNextItemWidth(-90.0f);
                            dirty |= ImGui::DragFloat("desvio", &op->b, 0.002f, 0.0f, 1.0f, "%.3f");
                            break;
                        case Noise::SaltPepper:
                            dirty |= ImGui::DragFloat("pimenta", &op->a, 0.002f, 0.0f, 0.5f, "%.3f");
                            ImGui::SetNextItemWidth(-90.0f);
                            dirty |= ImGui::DragFloat("sal", &op->b, 0.002f, 0.0f, 0.5f, "%.3f");
                            break;
                        case Noise::Periodic:
                            dirty |= ImGui::DragFloat("amplitude", &op->a, 0.002f, 0.0f, 1.0f, "%.3f");
                            ImGui::SetNextItemWidth(-90.0f);
                            dirty |= ImGui::DragFloat("ciclos x", &op->b, 0.2f, 0.0f, 128.0f, "%.0f");
                            ImGui::SetNextItemWidth(-90.0f);
                            dirty |= ImGui::DragFloat("ciclos y", &op->c, 0.2f, 0.0f, 128.0f, "%.0f");
                            break;
                        default:
                            dirty |= ImGui::DragFloat("a", &op->a, 0.01f, 0.0f, 40.0f, "%.3f");
                            ImGui::SetNextItemWidth(-90.0f);
                            dirty |= ImGui::DragFloat("b", &op->b, 0.01f, 0.0f, 40.0f, "%.3f");
                            break;
                    }
                    if (op->kind != Noise::Periodic) {
                        ImGui::SetNextItemWidth(-90.0f);
                        dirty |= ImGui::DragInt("semente", &op->seed, 0.2f, 1, 9999);
                    }
                } else if (auto* op = std::get_if<MeanOp>(&stage.params)) {
                    int kind = static_cast<int>(op->kind);
                    if (ImGui::Combo("##p", &kind,
                                     "aritmética\0geométrica\0harmônica\0contra-harmônica\0")) {
                        op->kind = static_cast<Mean>(kind);
                        dirty = true;
                    }
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderFloat("##raio", &op->radius, 1.0f, 5.0f, "raio %.2f");
                    if (op->kind == Mean::Contraharmonic) {
                        ImGui::SetNextItemWidth(-1.0f);
                        dirty |= ImGui::SliderFloat("##q", &op->q, -4.0f, 4.0f, "Q %+.2f");
                        apoio("Q > 0 tira pimenta, Q < 0 tira sal");
                    }
                } else if (auto* op = std::get_if<AdaptiveOp>(&stage.params)) {
                    dirty |= ImGui::SliderFloat("##p", &op->radius, 1.0f, 5.0f, "raio %.2f");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::DragFloat("##var", &op->noise_variance, 0.0002f, 0.0f, 1.0f,
                                              "variância %.5f");
                } else if (auto* op = std::get_if<AdaptiveMedianOp>(&stage.params)) {
                    dirty |= ImGui::SliderFloat("##p", &op->max_radius, 1.5f, 6.0f,
                                                "raio máximo %.2f");
                } else if (auto* op = std::get_if<DegradeOp>(&stage.params)) {
                    int kind = static_cast<int>(op->kind);
                    if (ImGui::Combo("##p", &kind, "movimento\0turbulência\0")) {
                        op->kind = static_cast<Degradation>(kind);
                        dirty = true;
                    }
                    if (op->kind == Degradation::Motion) {
                        ImGui::SetNextItemWidth(-90.0f);
                        dirty |= ImGui::DragFloat("px em x", &op->dx, 0.2f, -100.0f, 100.0f, "%.1f");
                        ImGui::SetNextItemWidth(-90.0f);
                        dirty |= ImGui::DragFloat("px em y", &op->dy, 0.2f, -100.0f, 100.0f, "%.1f");
                    } else {
                        ImGui::SetNextItemWidth(-90.0f);
                        dirty |= ImGui::DragFloat("k", &op->k, 0.05f, 0.0f, 60.0f, "%.2f");
                    }
                } else if (auto* op = std::get_if<RestoreOp>(&stage.params)) {
                    int method = static_cast<int>(op->method);
                    if (ImGui::Combo("##p", &method,
                                     "inverso\0Wiener\0mínimos quadrados\0")) {
                        op->method = static_cast<Restoration>(method);
                        dirty = true;
                    }
                    if (op->method == Restoration::Inverse) {
                        ImGui::SetNextItemWidth(-90.0f);
                        dirty |= ImGui::SliderFloat("corte", &op->limit, 0.01f, 1.5f, "%.3f",
                                                    ImGuiSliderFlags_Logarithmic);
                    } else {
                        ImGui::SetNextItemWidth(-90.0f);
                        dirty |= ImGui::DragFloat(
                            op->method == Restoration::Wiener ? "K" : "gama", &op->parameter,
                            0.0002f, 0.0f, 2.0f, "%.5f");
                    }
                    ImGui::Spacing();
                    apoio("degradação suposta");
                    int kind = static_cast<int>(op->kind);
                    ImGui::SetNextItemWidth(-90.0f);
                    if (ImGui::Combo("modelo", &kind, "movimento\0turbulência\0")) {
                        op->kind = static_cast<Degradation>(kind);
                        dirty = true;
                    }
                    if (op->kind == Degradation::Motion) {
                        ImGui::SetNextItemWidth(-90.0f);
                        dirty |= ImGui::DragFloat("px em x", &op->dx, 0.2f, -100.0f, 100.0f, "%.1f");
                        ImGui::SetNextItemWidth(-90.0f);
                        dirty |= ImGui::DragFloat("px em y", &op->dy, 0.2f, -100.0f, 100.0f, "%.1f");
                    } else {
                        ImGui::SetNextItemWidth(-90.0f);
                        dirty |= ImGui::DragFloat("k", &op->k, 0.05f, 0.0f, 60.0f, "%.2f");
                    }
                } else if (auto* op = std::get_if<BitPlaneOp>(&stage.params)) {
                    dirty |= ImGui::SliderInt("##p", &op->plane, 0, 7, "bit %d");
                } else if (auto* op = std::get_if<MetricsOp>(&stage.params)) {
                    int mapa = static_cast<int>(op->map);
                    if (ImGui::Combo("##p", &mapa,
                                     "erro absoluto\0erro ao quadrado\0mapa SSIM\0")) {
                        op->map = static_cast<MetricMap>(mapa);
                        dirty = true;
                    }
                    dirty |= ImGui::Checkbox("pico da referência", &op->peak_from_reference);
                    apoio(op->peak_from_reference
                              ? "PSNR e SSIM contra a faixa que a referência ocupa"
                              : "PSNR e SSIM contra o pico 1.0, que é a convenção");
                    // O sRGB só faz sentido se a entrada for cor, e quem manda
                    // é o que entra, não o que sai: a saída é sempre escalar.
                    const int entrada =
                        stage.inputs.empty() ? -1 : app.chain.index_of(stage.inputs[0]);
                    if (entrada >= 0 && app.chain.kind_of(entrada) == ValueKind::Color) {
                        dirty |= ImGui::Checkbox("medir sobre sRGB", &op->on_srgb);
                        apoio("a literatura de PSNR e SSIM mede com gama. No linear o "
                              "número não bate com paper nenhum");
                    }
                } else if (auto* op = std::get_if<CombineOp>(&stage.params)) {
                    int operation = static_cast<int>(op->operation);
                    if (ImGui::Combo("##p", &operation,
                                     "somar\0subtrair\0diferença absoluta\0multiplicar\0"
                                     "dividir\0mínimo\0máximo\0média\0")) {
                        op->operation = static_cast<Combine>(operation);
                        dirty = true;
                    }
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::DragFloat("##escala", &op->scale, 0.01f, -8.0f, 8.0f,
                                              "escala %.3f");
                } else if (auto* op = std::get_if<CurveOp>(&stage.params)) {
                    dirty |= ImGui::InputText("##p", op->expression, sizeof(op->expression));
                    ImGui::SetNextItemWidth(-90.0f);
                    dirty |= ImGui::DragFloat("a", &op->a, 0.01f, -8.0f, 8.0f, "%.3f");
                    ImGui::SetNextItemWidth(-90.0f);
                    dirty |= ImGui::DragFloat("b", &op->b, 0.01f, -8.0f, 8.0f, "%.3f");
                    ImGui::SetNextItemWidth(-90.0f);
                    dirty |= ImGui::DragFloat("c", &op->c, 0.01f, -8.0f, 8.0f, "%.3f");
                    const int entrada =
                        stage.inputs.empty() ? -1 : app.chain.index_of(stage.inputs[0]);
                    if (entrada >= 0 && app.chain.kind_of(entrada) == ValueKind::Color) {
                        ImGui::SetNextItemWidth(-1.0f);
                        int alvo = static_cast<int>(op->target);
                        if (ImGui::Combo("##alvo", &alvo,
                                         "em: canais RGB\0em: L* do Lab\0em: I do HSI\0"
                                         "em: V do HSV\0em: Y do YCbCr\0")) {
                            op->target = static_cast<CurveTarget>(alvo);
                            dirty = true;
                        }
                        if (op->target == CurveTarget::Rgb) {
                            dirty |= ImGui::Checkbox("sobre sRGB", &op->on_srgb);
                        } else {
                            apoio("só a luminosidade muda; matiz e saturação ficam");
                        }
                    }
                } else if (auto* op = std::get_if<ClaheOp>(&stage.params)) {
                    dirty |= ImGui::SliderInt("##p", &op->tiles, 2, 32, "%d pedaços por lado");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderFloat("##clip", &op->clip, 1.0f, 8.0f, "recorte %.2f");
                } else if (auto* op = std::get_if<ResizeOp>(&stage.params)) {
                    int modo = op->by_scale ? 0 : 1;
                    if (ImGui::Combo("##p", &modo, "por fator\0por tamanho\0")) {
                        op->by_scale = modo == 0;
                        dirty = true;
                    }
                    ImGui::SetNextItemWidth(-1.0f);
                    if (op->by_scale) {
                        dirty |= ImGui::SliderFloat("##f", &op->scale, 0.05f, 8.0f, "fator %.3f",
                                                    ImGuiSliderFlags_Logarithmic);
                    } else {
                        dirty |= ImGui::DragInt("##w", &op->width, 1.0f, 1, 16384, "%d de largura");
                        ImGui::SetNextItemWidth(-1.0f);
                        dirty |= ImGui::DragInt("##h", &op->height, 1.0f, 1, 16384, "%d de altura");
                    }
                    ImGui::SetNextItemWidth(-1.0f);
                    int interp = static_cast<int>(op->interp);
                    if (ImGui::Combo("##i", &interp, "vizinho\0bilinear\0bicúbica\0")) {
                        op->interp = static_cast<Interp>(interp);
                        dirty = true;
                    }
                } else if (auto* op = std::get_if<RotateOp>(&stage.params)) {
                    dirty |= ImGui::DragFloat("##p", &op->degrees, 0.2f, -360.0f, 360.0f,
                                              "%.1f graus");
                    ImGui::SetNextItemWidth(-1.0f);
                    int interp = static_cast<int>(op->interp);
                    if (ImGui::Combo("##i", &interp, "vizinho\0bilinear\0bicúbica\0")) {
                        op->interp = static_cast<Interp>(interp);
                        dirty = true;
                    }
                    dirty |= ImGui::Checkbox("crescer pra caber", &op->expand);
                } else if (auto* op = std::get_if<CropOp>(&stage.params)) {
                    dirty |= ImGui::DragInt("##x", &op->x, 1.0f, 0, 16384, "x %d");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::DragInt("##y", &op->y, 1.0f, 0, 16384, "y %d");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::DragInt("##w", &op->width, 1.0f, 1, 16384, "%d de largura");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::DragInt("##h", &op->height, 1.0f, 1, 16384, "%d de altura");
                } else if (auto* op = std::get_if<FlipOp>(&stage.params)) {
                    dirty |= ImGui::Checkbox("horizontal", &op->horizontal);
                    dirty |= ImGui::Checkbox("vertical", &op->vertical);
                    dirty |= ImGui::Checkbox("transpor", &op->transpose);
                } else if (auto* op = std::get_if<QuantizeOp>(&stage.params)) {
                    dirty |= ImGui::SliderInt("##p", &op->levels, 2, 256, "%d níveis",
                                              ImGuiSliderFlags_Logarithmic);
                } else if (auto* op = std::get_if<DistanceOp>(&stage.params)) {
                    int metric = static_cast<int>(op->metric);
                    if (ImGui::Combo("##p", &metric, "euclidiana\0D4\0D8\0")) {
                        op->metric = static_cast<Metric>(metric);
                        dirty = true;
                    }
                    dirty |= ImGui::Checkbox("medir de dentro", &op->inside);
                } else if (auto* op = std::get_if<FillHolesOp>(&stage.params)) {
                    dirty |= ImGui::SliderFloat("##p", &op->radius, 1.0f, 3.0f, "raio %.2f");
                } else if (auto* op = std::get_if<ReconstructOp>(&stage.params)) {
                    dirty |= ImGui::SliderFloat("##p", &op->radius, 1.0f, 3.0f, "raio %.2f");
                } else if (auto* op = std::get_if<ThinOp>(&stage.params)) {
                    int kind = static_cast<int>(op->kind);
                    if (ImGui::Combo("##p", &kind, "afinar\0engrossar\0esqueleto\0")) {
                        op->kind = static_cast<Thin>(kind);
                        dirty = true;
                    }
                    if (op->kind != Thin::Skeleton) {
                        ImGui::SetNextItemWidth(-1.0f);
                        dirty |= ImGui::SliderInt("##it", &op->iterations, 1, 20, "%d rodadas");
                    }
                } else if (auto* op = std::get_if<HitMissOp>(&stage.params)) {
                    apoio("1 exige objeto, 0 exige fundo, . não olha");
                    for (int j = 0; j < 3; ++j) {
                        for (int i = 0; i < 3; ++i) {
                            if (i > 0) {
                                ImGui::SameLine();
                            }
                            ImGui::PushID(j * 3 + i);
                            int& cell = op->pattern[j * 3 + i];
                            const char* rotulo = cell < 0 ? "." : (cell == 0 ? "0" : "1");
                            if (ImGui::Button(rotulo, ImVec2(28.0f, 0.0f))) {
                                cell = cell < 0 ? 0 : (cell == 0 ? 1 : -1);
                                dirty = true;
                            }
                            ImGui::PopID();
                        }
                    }
                } else if (auto* op = std::get_if<ComponentsOp>(&stage.params)) {
                    dirty |= ImGui::SliderFloat("##p", &op->radius, 1.0f, 3.0f, "raio %.2f");
                    apoio("filtrar em Ferramentas > Componentes");
                } else if (auto* op = std::get_if<MorphologyOp>(&stage.params)) {
                    int operation = static_cast<int>(op->operation);
                    if (ImGui::Combo("##p", &operation,
                                     "erosão\0dilatação\0abertura\0fechamento\0gradiente\0"
                                     "top-hat\0black-hat\0")) {
                        op->operation = static_cast<Morph>(operation);
                        dirty = true;
                    }
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderFloat("##raio", &op->radius, 1.0f, 6.0f, "raio %.2f");
                    const int entrada =
                        stage.inputs.empty() ? -1 : app.chain.index_of(stage.inputs[0]);
                    if (entrada >= 0 && app.chain.kind_of(entrada) == ValueKind::Scalar) {
                        ImGui::SetNextItemWidth(-1.0f);
                        dirty |= ImGui::SliderFloat("##altura", &op->height, 0.0f, 1.0f,
                                                    op->height > 0.0f ? "calota %.3f"
                                                                      : "elemento plano");
                        if (op->height > 0.0f) {
                            apoio("calota esférica: vale a altura no centro e zero na borda");
                        }
                    }
                } else if (auto* op = std::get_if<FelzenszwalbOp>(&stage.params)) {
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderFloat("##k", &op->k, 10.0f, 5000.0f, "k %.0f",
                                                ImGuiSliderFlags_Logarithmic);
                    apoio("k maior dá região maior; 300 a 500 é o do artigo");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderFloat("##s", &op->sigma, 0.0f, 3.0f, "sigma %.2f");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderInt("##m", &op->min_size, 1, 2000, "mínimo %d px",
                                              ImGuiSliderFlags_Logarithmic);
                } else if (auto* op = std::get_if<GraphCutOp>(&stage.params)) {
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderFloat("##s", &op->sigma, 0.002f, 0.5f, "sigma %.3f",
                                                ImGuiSliderFlags_Logarithmic);
                    apoio("diferença de intensidade que ainda conta como mesma região");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderFloat("##l", &op->lambda, 0.0f, 2.0f, "lambda %.3f",
                                                ImGuiSliderFlags_Logarithmic);
                    apoio(op->lambda > 0.0f ? "termo regional pelos histogramas das sementes"
                                            : "só borda: o corte mínimo prefere fronteira curta");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderFloat("##r", &op->radius, 1.0f, 2.0f, "raio %.2f");
                    apoio("rótulo 1 é o objeto, o resto é fundo");
                } else if (auto* op = std::get_if<RandomWalkerOp>(&stage.params)) {
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderFloat("##b", &op->beta, 1.0f, 5000.0f, "beta %.0f",
                                                ImGuiSliderFlags_Logarithmic);
                    apoio("beta alto segue borda fraca; 90 é o do artigo");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderFloat("##r", &op->radius, 1.0f, 2.0f, "raio %.2f");
                    dirty |= ImGui::Checkbox("probabilidade do rótulo 1", &op->probability);
                } else if (auto* op = std::get_if<IftOp>(&stage.params)) {
                    int fn = static_cast<int>(op->function);
                    if (ImGui::Combo("##p", &fn, "fmax\0fsum\0OIFT\0")) {
                        op->function = static_cast<PathFunction>(fn);
                        // A OIFT tem a entrada de intensidade; ao trocar, ela
                        // nasce ligada no mesmo estágio do peso.
                        const std::size_t quantas = op->function == PathFunction::Oift ? 3 : 2;
                        if (stage.inputs.size() < quantas && !stage.inputs.empty()) {
                            stage.inputs.resize(quantas, stage.inputs[0]);
                        } else if (stage.inputs.size() > quantas) {
                            stage.inputs.resize(quantas);
                        }
                        dirty = true;
                    }
                    if (op->function == PathFunction::Oift) {
                        ImGui::SetNextItemWidth(-1.0f);
                        dirty |= ImGui::SliderFloat("##pol", &op->polarity, -100.0f, 100.0f,
                                                    "polaridade %.1f%%");
                        apoio(op->polarity > 0.0f   ? "objeto mais claro que o fundo"
                              : op->polarity < 0.0f ? "objeto mais escuro que o fundo"
                                                    : "sem orientação: IFT-SC");
                        apoio("rótulo 1 é o objeto, o resto é fundo; o arco pesa a soma do "
                              "peso nas duas pontas, orientado pela intensidade");
                    } else {
                        ImGui::SetNextItemWidth(-1.0f);
                        int arc = static_cast<int>(op->arc);
                        if (ImGui::Combo("##a", &arc,
                                         "arco: valor no destino\0arco: média dos dois\0"
                                         "arco: diferença\0arco: soma dos dois\0")) {
                            op->arc = static_cast<ArcWeight>(arc);
                            dirty = true;
                        }
                        apoio(op->function == PathFunction::Fmax && op->arc == ArcWeight::Target
                                  ? "fmax com o valor no destino é o watershed por marcadores"
                              : op->function == PathFunction::Fsum
                                  ? "fsum soma o peso de cada arco: distância geodésica"
                                  : "fmax: o caminho custa o pior arco que atravessa");
                    }
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderInt("##n", &op->levels, 16, 65536, "%d níveis",
                                              ImGuiSliderFlags_Logarithmic);
                    if (op->function != PathFunction::Oift) {
                        ImGui::SetNextItemWidth(-1.0f);
                        dirty |= ImGui::SliderInt("##b", &op->base, 0, 64, "base %d por arco");
                    }
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderFloat("##r", &op->radius, 1.0f, 3.0f, "raio %.2f");
                    ImGui::SetNextItemWidth(-1.0f);
                    int tie = static_cast<int>(op->tiebreak);
                    if (ImGui::Combo("##t", &tie, "empate FIFO\0empate LIFO\0")) {
                        op->tiebreak = static_cast<Tiebreak>(tie);
                        dirty = true;
                    }
                    if (glip_available()) {
                        dirty |= ImGui::Checkbox("usar a da glip", &op->glip);
                        apoio(!op->glip ? "roda a implementação do aresta"
                              : op->function == PathFunction::Oift
                                  ? "a OIFT da glip só dá rótulo com FIFO; fora disso roda a nossa"
                                  : "a glip só desempata por FIFO; com LIFO roda a nossa");
                    }
                    const bool pela_glip = glip_available() && op->glip
                                           && op->tiebreak == Tiebreak::Fifo
                                           && op->function != PathFunction::Oift;
                    ImGui::BeginDisabled(op->function == PathFunction::Oift || pela_glip);
                    dirty |= ImGui::Checkbox("diferencial", &op->differential);
                    ImGui::EndDisabled();
                    apoio(op->function == PathFunction::Oift
                              ? "na OIFT é sempre do zero"
                          : pela_glip
                              ? "a glip roda sempre do zero"
                          : op->differential
                              ? "só refaz o que as sementes novas mudaram; no empate, quem chegou antes fica"
                              : "toda execução do zero, o resultado só depende das sementes de agora");
                    ImGui::SetNextItemWidth(-1.0f);
                    int saida = static_cast<int>(op->output);
                    if (ImGui::Combo("##s", &saida,
                                     "saída: rótulo\0saída: custo\0saída: raiz\0"
                                     "saída: predecessor\0")) {
                        op->output = static_cast<ForestOutput>(saida);
                        dirty = true;
                    }
                } else if (std::get_if<SeedsOp>(&stage.params)) {
                    if (ImGui::Button("Pintar...", ImVec2(-1.0f, 0.0f))) {
                        app.edit_request = stage.id;
                    }
                    apoio("o pincel abre em Ferramentas > Sementes");
                } else if (auto* op = std::get_if<BilateralOp>(&stage.params)) {
                    dirty |= ImGui::SliderFloat("##p", &op->sigma_s, 0.5f, 10.0f, "sigma %.1f px");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderFloat("##r", &op->sigma_r, 0.005f, 1.0f,
                                                "%.3f de valor", ImGuiSliderFlags_Logarithmic);
                    apoio("em cor a diferença é medida com gama, a média sai no linear");
                } else if (auto* op = std::get_if<NonLocalMeansOp>(&stage.params)) {
                    dirty |= ImGui::SliderFloat("##p", &op->h, 0.005f, 0.5f, "h %.3f",
                                                ImGuiSliderFlags_Logarithmic);
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderInt("##pr", &op->patch, 1, 5, "pedaço de raio %d");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderInt("##sr", &op->search, 2, 15, "busca de raio %d");
                    apoio("custa uma passada por deslocamento da busca: raio 7 são 224");
                } else if (auto* op = std::get_if<GuidedOp>(&stage.params)) {
                    dirty |= ImGui::SliderInt("##p", &op->radius, 1, 32, "raio %d");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderFloat("##e", &op->eps, 1e-5f, 1.0f, "eps %.5f",
                                                ImGuiSliderFlags_Logarithmic);
                    apoio("guia é a própria entrada em escalar e a luminância em cor; eps "
                          "maior alisa mais");
                } else if (auto* op = std::get_if<SlicOp>(&stage.params)) {
                    dirty |= ImGui::SliderInt("##p", &op->superpixels, 10, 5000, "%d pedidos",
                                              ImGuiSliderFlags_Logarithmic);
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderFloat("##c", &op->compactness, 1.0f, 60.0f,
                                                "compacidade %.0f");
                    ImGui::SetNextItemWidth(-1.0f);
                    dirty |= ImGui::SliderInt("##i", &op->iterations, 1, 20, "%d iterações");
                    apoio("compacidade alta dá bloco quadrado; baixa segue a borda");
                } else if (auto* op = std::get_if<GranulometryOp>(&stage.params)) {
                    dirty |= ImGui::SliderInt("##p", &op->max_size, 1, 40, "até o tamanho %d");
                    apoio("aberturas crescendo de um em um; o mapa diz em que tamanho cada "
                          "pixel mais caiu, e a curva sai em copiar tabela");
                } else if (!std::visit([](const auto& p) {
                               return std::is_empty_v<std::decay_t<decltype(p)>>;
                           }, stage.params)) {
                    // Op com campo mas sem bloco acima passou despercebida uma
                    // vez inteira; agora ela grita em vez de aparecer vazia.
                    aviso("essa operação está sem controles");
                }
            }

            if (aberto && stage.id != 0) {
                if (ImGui::Checkbox("ativo", &stage.enabled)) {
                    dirty = true;
                }
                const bool tem_janela = std::get_if<ConvolveOp>(&stage.params) ||
                                        std::get_if<CurveOp>(&stage.params) ||
                                        std::get_if<ComponentsOp>(&stage.params);
                if (tem_janela) {
                    ImGui::SameLine();
                    if (ImGui::SmallButton("editar")) {
                        app.edit_request = stage.id;
                    }
                }
                ImGui::SameLine();
                if (ImGui::SmallButton("sobe")) {
                    if (app.chain.move_stage(stage.id, -1)) {
                        app.viewed = app.chain.index_of(stage.id);
                        dirty = true;
                    }
                }
                ImGui::SameLine();
                if (ImGui::SmallButton("desce")) {
                    if (app.chain.move_stage(stage.id, 1)) {
                        app.viewed = app.chain.index_of(stage.id);
                        dirty = true;
                    }
                }
                ImGui::SameLine();
                if (ImGui::SmallButton("remover")) {
                    to_remove = stage.id;
                }
            }

            if (!stage.error.empty()) {
                aviso(stage.error.c_str());
            } else if (!stage.note.empty()) {
                apoio(stage.note.c_str());
            }
            if (stage.error.empty() && !stage.table.empty()) {
                if (ImGui::SmallButton("copiar tabela")) {
                    ImGui::SetClipboardText(stage.table.c_str());
                }
            }

            ImGui::Unindent();
            ImGui::Unindent(gutter);
            ImGui::Separator();
            ImGui::PopID();
        }

        draw_links(links, rows, panel_x + gutter - 9.0f);

        if (to_remove >= 0) {
            if (app.pinned == to_remove) {
                app.pinned = -1;
            }
            app.chain.remove(to_remove);
            if (app.viewed >= static_cast<int>(app.chain.stages.size())) {
                app.viewed = static_cast<int>(app.chain.stages.size()) - 1;
            }
            dirty = true;
        }
        if (dirty) {
            app.evaluate();
        }
    }
    ImGui::End();
}
