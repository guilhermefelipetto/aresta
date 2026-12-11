#include "chain.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <type_traits>
#include <utility>

#include "convolve.h"
#include "glip_bridge.h"
#include "histogram.h"
#include "morphology.h"
#include "ops.h"
#include "random_walker.h"

namespace {

Value apply_op(const OpParams& params, Value* const* in, std::string* note, std::string* table) {
    if (const auto* op = std::get_if<CombineOp>(&params)) {
        Value out = in[0]->clone();
        switch (out.kind) {
            case ValueKind::Color:
                combine(in[0]->color.view(), in[1]->color.view(), op->operation, op->scale,
                        out.color.view());
                break;
            case ValueKind::Scalar:
                combine(in[0]->scalar.view(), in[1]->scalar.view(), op->operation, op->scale,
                        out.scalar.view());
                break;
            case ValueKind::Label:
                combine(in[0]->label.view(), in[1]->label.view(), op->operation, op->scale,
                        out.label.view());
                break;
        }
        return out;
    }
    if (const auto* op = std::get_if<RankOp>(&params)) {
        const Adjacency adjacency = adjacency_by_radius(op->radius);
        *note = std::to_string(adjacency.offsets.size() + 1) + " amostras por pixel";
        if (in[0]->kind == ValueKind::Scalar) {
            return make_scalar(rank_filter(in[0]->scalar.view(), adjacency, op->kind, op->alpha));
        }
        return make_color(rank_filter(in[0]->color.view(), adjacency, op->kind, op->alpha));
    }
    if (std::get_if<MatchOp>(&params)) {
        Value out = in[0]->clone();
        if (out.kind == ValueKind::Scalar) {
            match_histogram(out.scalar.view(), in[1]->scalar.view());
        } else {
            match_histogram(out.color.view(), in[1]->color.view());
        }
        return out;
    }
    if (const auto* op = std::get_if<NoiseOp>(&params)) {
        Value out = in[0]->clone();
        if (out.kind == ValueKind::Scalar) {
            add_noise(out.scalar.view(), op->kind, op->a, op->b, op->c,
                      static_cast<unsigned>(op->seed));
        } else {
            add_noise(out.color.view(), op->kind, op->a, op->b, op->c,
                      static_cast<unsigned>(op->seed));
        }
        return out;
    }
    if (const auto* op = std::get_if<MeanOp>(&params)) {
        const Adjacency adjacency = adjacency_by_radius(op->radius);
        if (in[0]->kind == ValueKind::Scalar) {
            return make_scalar(mean_filter(in[0]->scalar.view(), adjacency, op->kind, op->q));
        }
        return make_color(mean_filter(in[0]->color.view(), adjacency, op->kind, op->q));
    }
    if (const auto* op = std::get_if<AdaptiveOp>(&params)) {
        const Adjacency adjacency = adjacency_by_radius(op->radius);
        if (in[0]->kind == ValueKind::Scalar) {
            return make_scalar(
                adaptive_denoise(in[0]->scalar.view(), adjacency, op->noise_variance));
        }
        return make_color(adaptive_denoise(in[0]->color.view(), adjacency, op->noise_variance));
    }
    if (const auto* op = std::get_if<AdaptiveMedianOp>(&params)) {
        if (in[0]->kind == ValueKind::Scalar) {
            return make_scalar(adaptive_median(in[0]->scalar.view(), op->max_radius));
        }
        return make_color(adaptive_median(in[0]->color.view(), op->max_radius));
    }
    if (const auto* op = std::get_if<DegradeOp>(&params)) {
        if (in[0]->kind == ValueKind::Scalar) {
            return make_scalar(
                degrade(in[0]->scalar.view(), op->kind, op->dx, op->dy, op->k, op->pad));
        }
        return make_color(degrade(in[0]->color.view(), op->kind, op->dx, op->dy, op->k, op->pad));
    }
    if (const auto* op = std::get_if<RestoreOp>(&params)) {
        if (in[0]->kind == ValueKind::Scalar) {
            return make_scalar(restore(in[0]->scalar.view(), op->method, op->kind, op->dx, op->dy,
                                       op->k, op->parameter, op->limit, op->pad));
        }
        return make_color(restore(in[0]->color.view(), op->method, op->kind, op->dx, op->dy, op->k,
                                  op->parameter, op->limit, op->pad));
    }
    if (const auto* op = std::get_if<SpectrumOp>(&params)) {
        const Map<float> plano = in[0]->kind == ValueKind::Scalar
                                     ? Map<float>{}
                                     : in[0]->color.luma();
        const MapView<float> fonte =
            in[0]->kind == ValueKind::Scalar ? in[0]->scalar.view() : plano.view();
        const Spectrum spectrum = forward_fft(fonte, op->pad);
        *note = std::to_string(spectrum.width) + "x" + std::to_string(spectrum.height) +
                " depois do preenchimento";
        return make_scalar(spectrum_magnitude(spectrum, op->logarithmic));
    }
    if (const auto* op = std::get_if<FreqFilterOp>(&params)) {
        if (in[0]->kind == ValueKind::Scalar) {
            return make_scalar(filter_frequency(in[0]->scalar.view(), op->shape, op->kind,
                                                op->cutoff, op->order, op->width, op->pad));
        }
        return make_color(filter_frequency(in[0]->color.view(), op->shape, op->kind, op->cutoff,
                                           op->order, op->width, op->pad));
    }
    if (const auto* op = std::get_if<SampleDistanceOp>(&params)) {
        if (in[0]->width() != in[1]->width() || in[0]->height() != in[1]->height()) {
            *note = "imagem e amostra de tamanhos diferentes";
            return {};
        }
        SampleStats st;
        Map<float> d =
            sample_distance(in[0]->color.view(), in[1]->label.view(), op->space, op->metric, &st);
        if (st.count == 0) {
            *note = "a amostra está vazia: nenhum rótulo maior que zero";
            return make_scalar(std::move(d));
        }
        long long dentro[3] = {};
        for (std::size_t i = 0; i < d.count(); ++i) {
            for (int k = 0; k < 3; ++k) dentro[k] += d.data[i] <= static_cast<float>(k + 1);
        }
        const double n = static_cast<double>(d.count());
        char aviso[256];
        std::snprintf(aviso, sizeof(aviso),
                      "%lld pixels na amostra, média (%.3f, %.3f, %.3f), desvio (%.3f, %.3f, "
                      "%.3f)%s; até 1, 2 e 3: %.1f%%, %.1f%%, %.1f%% da imagem",
                      st.count, st.mean[0], st.mean[1], st.mean[2], st.sigma[0], st.sigma[1],
                      st.sigma[2], st.regularized ? ", covariância regularizada" : "",
                      100.0 * dentro[0] / n, 100.0 * dentro[1] / n, 100.0 * dentro[2] / n);
        *note = aviso;
        return make_scalar(std::move(d));
    }
    if (const auto* op = std::get_if<RegionGrowOp>(&params)) {
        const Value& imagem = *in[0];
        const Value& sementes = *in[1];
        if (imagem.width() != sementes.width() || imagem.height() != sementes.height()) {
            *note = "imagem e sementes de tamanhos diferentes";
            return {};
        }
        int regioes = 0;
        Map<int32_t> saida = region_grow(imagem.scalar.view(), sementes.label.view(),
                                         adjacency_by_radius(op->radius), op->threshold, op->rule,
                                         op->keep_seed_label, &regioes);
        long long fora = 0;
        for (std::size_t i = 0; i < saida.count(); ++i) fora += saida.data[i] == 0;
        char aviso[96];
        std::snprintf(aviso, sizeof(aviso), "%d regiões, %.1f%% dos pixels sem região", regioes,
                      100.0 * static_cast<double>(fora) / static_cast<double>(saida.count()));
        *note = aviso;
        return make_label(std::move(saida));
    }
    if (const auto* op = std::get_if<SplitMergeOp>(&params)) {
        int folhas = 0;
        int regioes = 0;
        Map<int32_t> saida =
            split_merge(in[0]->scalar.view(), op->max_sigma, op->min_size, &folhas, &regioes);
        *note = std::to_string(folhas) + " folhas na divisão, " + std::to_string(regioes) +
                " regiões depois da fusão";
        return make_label(std::move(saida));
    }
    if (const auto* op = std::get_if<NotchOp>(&params)) {
        if (in[0]->kind == ValueKind::Color) {
            return make_color(notch_filter(in[0]->color.view(), op->notches, op->pad));
        }
        std::vector<SpectrumPeak> picos;
        Map<float> saida = notch_filter(in[0]->scalar.view(), op->notches, op->pad, &picos);
        std::string texto = "picos da entrada em ciclos:";
        for (const SpectrumPeak& p : picos) {
            char pico[40];
            std::snprintf(pico, sizeof(pico), " (%.1f, %.1f)", p.u, p.v);
            texto += pico;
        }
        *note = texto;
        return make_scalar(std::move(saida));
    }
    if (const auto* op = std::get_if<TemplateMatchOp>(&params)) {
        const MapView<float> imagem = in[0]->scalar.view();
        const MapView<float> gabarito = in[1]->scalar.view();
        if (gabarito.width > imagem.width || gabarito.height > imagem.height) {
            *note = "o gabarito é maior que a imagem";
            return {};
        }
        float menor = gabarito.at(0, 0);
        float maior = menor;
        for (int y = 0; y < gabarito.height; ++y) {
            for (int x = 0; x < gabarito.width; ++x) {
                menor = std::min(menor, gabarito.at(x, y));
                maior = std::max(maior, gabarito.at(x, y));
            }
        }
        if (maior <= menor) {
            *note = "gabarito constante: correlação normalizada não existe";
        }
        bool fft = false;
        Map<float> resposta = template_match(imagem, gabarito, &fft);
        if (maior <= menor) {
            return make_scalar(std::move(resposta));
        }
        std::string texto = fft ? "pela FFT, picos" : "direto, picos";
        for (const MatchPeak& p : match_peaks(resposta.view(), gabarito.width, gabarito.height,
                                              op->peaks)) {
            char pico[48];
            std::snprintf(pico, sizeof(pico), " (%d, %d) %.4f", p.x, p.y, p.score);
            texto += pico;
        }
        *note = texto;
        return make_scalar(std::move(resposta));
    }
    if (const auto* op = std::get_if<PyramidOp>(&params)) {
        double erro = 0.0;
        Value out = in[0]->kind == ValueKind::Scalar
                        ? make_scalar(pyramid(in[0]->scalar.view(), op->kind, op->levels, &erro))
                        : make_color(pyramid(in[0]->color.view(), op->kind, op->levels, &erro));
        if (op->kind == PyramidKind::Laplacian) {
            char aviso[96];
            std::snprintf(aviso, sizeof(aviso), "refazer pelos níveis erra no máximo %.2e", erro);
            *note = aviso;
        }
        return out;
    }
    if (const auto* op = std::get_if<DwtOp>(&params)) {
        double entra = 0.0;
        double sai = 0.0;
        Value out = in[0]->kind == ValueKind::Scalar
                        ? make_scalar(dwt(in[0]->scalar.view(), op->wavelet, op->levels,
                                          op->per_band, &entra, &sai))
                        : make_color(dwt(in[0]->color.view(), op->wavelet, op->levels,
                                         op->per_band, &entra, &sai));
        char aviso[160];
        std::snprintf(aviso, sizeof(aviso), "%dx%d, energia %.6g na entrada e %.6g nos "
                      "coeficientes%s",
                      out.width(), out.height(), entra, sai,
                      op->per_band ? ", sub-bandas esticadas pra ver" : "");
        *note = aviso;
        return out;
    }
    if (const auto* op = std::get_if<WaveletShrinkOp>(&params)) {
        const float limiar = op->universal ? -1.0f : op->threshold;
        float usado = 0.0f;
        double zerados = 0.0;
        Value out = in[0]->kind == ValueKind::Scalar
                        ? make_scalar(wavelet_shrink(in[0]->scalar.view(), op->wavelet,
                                                     op->levels, op->shrink, limiar, &usado,
                                                     &zerados))
                        : make_color(wavelet_shrink(in[0]->color.view(), op->wavelet, op->levels,
                                                    op->shrink, limiar, &usado, &zerados));
        char aviso[128];
        std::snprintf(aviso, sizeof(aviso), "limiar %.5f%s, %.1f%% dos detalhes zerados", usado,
                      op->universal ? " (universal)" : "", zerados * 100.0);
        *note = aviso;
        return out;
    }
    if (const auto* op = std::get_if<BitPlaneOp>(&params)) {
        if (in[0]->kind == ValueKind::Scalar) {
            return make_scalar(bit_plane(in[0]->scalar.view(), op->plane));
        }
        return make_scalar(bit_plane(in[0]->color.view(), op->plane));
    }
    if (const auto* op = std::get_if<ComposeOp>(&params)) {
        return make_color(compose(op->space, in[0]->scalar.view(), in[1]->scalar.view(),
                                  in[2]->scalar.view()));
    }
    if (const auto* op = std::get_if<ColorGradientOp>(&params)) {
        return make_scalar(color_gradient(in[0]->color.view(), op->space));
    }
    if (const auto* op = std::get_if<ColorDistanceOp>(&params)) {
        return make_scalar(color_distance(in[0]->color.view(), op->space, op->reference));
    }
    if (const auto* op = std::get_if<PseudoColorOp>(&params)) {
        return make_color(pseudo_color(in[0]->scalar.view(), op->map));
    }
    if (const auto* op = std::get_if<MetricsOp>(&params)) {
        const Value& referencia = *in[0];
        const Value& medida = *in[1];
        if (referencia.width() != medida.width() || referencia.height() != medida.height()) {
            char aviso[128];
            std::snprintf(aviso, sizeof(aviso), "tamanhos diferentes: %dx%d e %dx%d",
                          referencia.width(), referencia.height(), medida.width(),
                          medida.height());
            *note = aviso;
            return {};
        }

        const bool cor = referencia.kind == ValueKind::Color;
        const bool srgb = cor && op->on_srgb;
        float pico = 1.0f;
        if (op->peak_from_reference) {
            pico = cor ? peak_of(referencia.color.view(), srgb)
                       : peak_of(referencia.scalar.view());
        }

        const Metrics m = cor ? compare(referencia.color.view(), medida.color.view(), pico, srgb)
                              : compare(referencia.scalar.view(), medida.scalar.view(), pico);

        char aviso[256];
        char psnr[24];
        char snr[24];
        std::snprintf(psnr, sizeof(psnr), std::isinf(m.psnr_db) ? "infinito" : "%.2f dB",
                      m.psnr_db);
        std::snprintf(snr, sizeof(snr), std::isinf(m.snr_db) ? "infinito" : "%.2f dB", m.snr_db);
        std::snprintf(aviso, sizeof(aviso),
                      "RMSE %.5f, MAE %.5f, PSNR %s, SNR %s, SSIM %.4f, pico %.4f%s", m.rmse,
                      m.mae, psnr, snr, m.ssim, m.peak, srgb ? ", sobre sRGB" : "");
        *note = aviso;

        return make_scalar(cor ? metric_map(referencia.color.view(), medida.color.view(),
                                            op->map, pico, srgb)
                               : metric_map(referencia.scalar.view(), medida.scalar.view(),
                                            op->map, pico));
    }
    if (const auto* op = std::get_if<CurveOp>(&params)) {
        Value out = in[0]->clone();
        std::string error;
        const bool ok = out.kind == ValueKind::Scalar
                            ? apply_curve(out.scalar.view(), op->expression, op->a, op->b, op->c,
                                          &error)
                        : op->target == CurveTarget::Rgb
                            ? apply_curve(out.color.view(), op->expression, op->a, op->b, op->c,
                                          op->on_srgb, &error)
                            : apply_curve(out.color.view(), op->expression, op->a, op->b, op->c,
                                          op->target, &error);
        if (!ok) {
            *note = error;
        }
        return out;
    }
    if (const auto* op = std::get_if<ExposureOp>(&params)) {
        Value out = in[0]->clone();
        adjust_exposure(out.color.view(), op->stops);
        return out;
    }
    if (const auto* op = std::get_if<ContrastOp>(&params)) {
        Value out = in[0]->clone();
        adjust_contrast(out.color.view(), op->amount);
        return out;
    }
    if (const auto* op = std::get_if<GammaOp>(&params)) {
        Value out = in[0]->clone();
        adjust_gamma(out.color.view(), op->gamma);
        return out;
    }
    if (std::get_if<InvertOp>(&params)) {
        Value out = in[0]->clone();
        switch (out.kind) {
            case ValueKind::Color:
                invert(out.color.view());
                break;
            case ValueKind::Scalar:
                invert(out.scalar.view());
                break;
            case ValueKind::Label:
                invert(out.label.view());
                break;
        }
        return out;
    }
    if (const auto* op = std::get_if<ChannelOp>(&params)) {
        return make_scalar(channel_of(in[0]->color.view(), op->space, op->component, op->weight,
                                      op->on_srgb));
    }
    if (const auto* op = std::get_if<ThresholdOp>(&params)) {
        float lo = 0.0f;
        float hi = 1.0f;
        scalar_range(in[0]->scalar.view(), &lo, &hi);

        float level = 0.0f;
        char aviso[160];
        if (op->otsu) {
            level = otsu_threshold(in[0]->scalar.view());
            const float span = (hi > lo) ? (hi - lo) : 1.0f;
            std::snprintf(aviso, sizeof(aviso),
                          "escolheu %.4f, que é %.4f da faixa, ou nível %.0f de %d", level,
                          (level - lo) / span, (level - lo) / span * ((1 << op->bits) - 1),
                          (1 << op->bits) - 1);
        } else {
            level = threshold_absolute(*op, lo, hi);
            std::snprintf(aviso, sizeof(aviso), "corta em %.4f, e o mapa vai de %.4f a %.4f",
                          level, lo, hi);
        }
        *note = aviso;
        return make_label(threshold(in[0]->scalar.view(), level));
    }
    if (const auto* op = std::get_if<MorphologyOp>(&params)) {
        const Adjacency adjacency = adjacency_by_radius(op->radius);
        *note = std::to_string(adjacency.offsets.size()) + " vizinhos";
        if (in[0]->kind == ValueKind::Label) {
            return make_label(morphology(in[0]->label.view(), adjacency, op->operation));
        }
        return make_scalar(
            morphology(in[0]->scalar.view(), adjacency, op->operation, op->height));
    }
    if (const auto* op = std::get_if<FelzenszwalbOp>(&params)) {
        int quantas = 0;
        Map<int32_t> rotulos = felzenszwalb(in[0]->color.view(), op->sigma, op->k, op->min_size, &quantas);
        *note = std::to_string(quantas) + " regiões";
        return make_label(std::move(rotulos));
    }
    if (const auto* op = std::get_if<GraphCutOp>(&params)) {
        const Value& imagem = *in[0];
        const Value& sementes = *in[1];
        if (imagem.width() != sementes.width() || imagem.height() != sementes.height()) {
            *note = "imagem e sementes de tamanhos diferentes";
            return {};
        }
        GraphCutStats st;
        Map<int32_t> rotulos = graph_cut(imagem.scalar.view(), sementes.label.view(),
                                         adjacency_by_radius(op->radius), op->sigma, op->lambda, &st);
        char aviso[160];
        std::snprintf(aviso, sizeof(aviso), "fluxo %lld, corte %lld, objeto %lld px", st.flow, st.cut,
                      st.object);
        *note = aviso;
        return make_label(std::move(rotulos));
    }
    if (const auto* op = std::get_if<RandomWalkerOp>(&params)) {
        const Value& imagem = *in[0];
        const Value& sementes = *in[1];
        if (imagem.width() != sementes.width() || imagem.height() != sementes.height()) {
            *note = "imagem e sementes de tamanhos diferentes";
            return {};
        }
        RandomWalkerResult r = random_walker(imagem.scalar.view(), sementes.label.view(),
                                             adjacency_by_radius(op->radius), op->beta);
        if (!r.error.empty()) {
            *note = r.error;
            return {};
        }
        *note = std::to_string(r.labels) + " rótulos";
        if (op->probability) {
            return make_scalar(std::move(r.probability));
        }
        return make_label(std::move(r.label));
    }
    if (const auto* op = std::get_if<IftOp>(&params)) {
        const Value& imagem = *in[0];
        const Value& sementes = *in[1];
        if (imagem.width() != sementes.width() || imagem.height() != sementes.height()) {
            *note = "imagem e sementes de tamanhos diferentes";
            return {};
        }
        const Adjacency adj = adjacency_by_radius(op->radius);
        const int W = imagem.width();
        const int H = imagem.height();
        Forest f;
        char aviso[160];
        if (op->function == PathFunction::Oift) {
            const Value& intensidade = *in[2];
            if (intensidade.width() != W || intensidade.height() != H) {
                *note = "peso e intensidade de tamanhos diferentes";
                return {};
            }
            const std::vector<int32_t> peso = quantize_levels(imagem.scalar.view(), op->levels);
            const std::vector<int32_t> nivel =
                quantize_levels(intensidade.scalar.view(), op->levels);
            const char* quem = "aresta";
            // A da glip só devolve o rótulo e só desempata por FIFO; fora
            // disso quem roda é a nossa, que bate com ela.
            if (glip_available() && op->glip && op->output == ForestOutput::Label
                && op->tiebreak == Tiebreak::Fifo) {
                f.label = glip_oift(W, H, peso, nivel, op->polarity, sementes.label.view(), adj);
                quem = "glip";
            } else {
                f = oift(W, H, peso, nivel, op->polarity, sementes.label.view(), adj,
                         op->tiebreak);
            }
            std::snprintf(aviso, sizeof(aviso),
                          "OIFT da %s, energia %lld (menor arco do objeto pro fundo)", quem,
                          oift_energy(f.label.view(), peso, nivel, op->polarity, adj));
        } else if (glip_available() && op->glip && op->tiebreak == Tiebreak::Fifo) {
            const ImageCost custo{op->function, op->arc, op->levels, op->base};
            f = glip_ift(quantize_levels(imagem.scalar.view(), op->levels), W, H, custo,
                         sementes.label.view(), adj);
            // A floresta guardada é da nossa; se a caixa voltar pra ela, refaz.
            op->cache->valid = false;
            int32_t maior = 0;
            for (std::size_t i = 0; i < f.cost.count(); ++i) {
                if (f.cost.data[i] != kInfiniteCost) maior = std::max(maior, f.cost.data[i]);
            }
            std::snprintf(aviso, sizeof(aviso),
                          "%s da glip, do zero: %lld de %zu pixels, custo máximo %d",
                          path_function_name(op->function), f.conquered, f.cost.count(), maior);
        } else {
            const ImageCost custo{op->function, op->arc, op->levels, op->base};
            IftCache& c = *op->cache;
            std::vector<int32_t> niveis = quantize_levels(imagem.scalar.view(), op->levels);
            const bool aproveita = op->differential && c.valid && c.seeds.width == W
                                   && c.seeds.height == H && c.cost.function == custo.function
                                   && c.cost.arc == custo.arc && c.cost.levels == custo.levels
                                   && c.cost.base == custo.base && c.radius == op->radius
                                   && c.tiebreak == op->tiebreak && c.levels == niveis;
            std::vector<int> removidas;
            std::vector<SeedChange> novas;
            if (aproveita) {
                seed_changes(c.seeds.view(), sementes.label.view(), removidas, novas);
            } else {
                Map<int32_t> vazio(W, H);
                vazio.fill(0);
                seed_changes(vazio.view(), sementes.label.view(), removidas, novas);
                c.forest = empty_forest(W, H);
                c.levels = std::move(niveis);
                c.cost = custo;
                c.radius = op->radius;
                c.tiebreak = op->tiebreak;
            }
            ift_update_on_levels(c.forest, c.levels, custo, adj, removidas, novas, op->tiebreak);
            c.seeds = Map<int32_t>(W, H);
            std::copy_n(sementes.label.data.get(), c.seeds.count(), c.seeds.data.get());
            c.valid = true;

            const Forest& floresta = c.forest;
            const auto copia = [](const Map<int32_t>& m) {
                Map<int32_t> r(m.width, m.height);
                std::copy_n(m.data.get(), m.count(), r.data.get());
                return r;
            };
            f.cost = copia(floresta.cost);
            f.root = copia(floresta.root);
            f.pred = copia(floresta.pred);
            f.label = copia(floresta.label);
            int32_t maior = 0;
            for (std::size_t i = 0; i < f.cost.count(); ++i) {
                if (f.cost.data[i] != kInfiniteCost) maior = std::max(maior, f.cost.data[i]);
            }
            if (aproveita) {
                std::snprintf(aviso, sizeof(aviso),
                              "diferencial: refez %lld pixels (%.1f%%), custo máximo %d",
                              floresta.conquered, 100.0 * floresta.conquered / f.cost.count(),
                              maior);
            } else {
                std::snprintf(aviso, sizeof(aviso), "do zero: %lld de %zu pixels, custo máximo %d",
                              floresta.conquered, f.cost.count(), maior);
            }
        }
        *note = aviso;
        switch (op->output) {
            case ForestOutput::Label:
                return make_label(std::move(f.label));
            case ForestOutput::Root: {
                // Índice + 1, pra raiz no pixel 0 não virar fundo.
                for (std::size_t i = 0; i < f.root.count(); ++i) f.root.data[i] += 1;
                return make_label(std::move(f.root));
            }
            case ForestOutput::Pred: {
                Map<int32_t> dir(f.pred.width, f.pred.height);
                for (int y = 0; y < dir.height; ++y) {
                    for (int x = 0; x < dir.width; ++x) {
                        const int p = f.pred.view().at(x, y);
                        int32_t d = 0;
                        if (p >= 0) {
                            const int dx = p % dir.width - x;
                            const int dy = p / dir.width - y;
                            for (std::size_t k = 0; k < adj.offsets.size(); ++k) {
                                if (adj.offsets[k].dx == dx && adj.offsets[k].dy == dy) {
                                    d = static_cast<int32_t>(k) + 1;
                                }
                            }
                        }
                        dir.view().at(x, y) = d;
                    }
                }
                return make_label(std::move(dir));
            }
            case ForestOutput::Cost: {
                int32_t maior = 0;
                for (std::size_t i = 0; i < f.cost.count(); ++i) {
                    if (f.cost.data[i] != kInfiniteCost) maior = std::max(maior, f.cost.data[i]);
                }
                Map<float> custo(f.cost.width, f.cost.height);
                for (std::size_t i = 0; i < custo.count(); ++i) {
                    custo.data[i] = f.cost.data[i] == kInfiniteCost
                                        ? static_cast<float>(maior)
                                        : static_cast<float>(f.cost.data[i]);
                }
                return make_scalar(std::move(custo));
            }
        }
        return {};
    }
    if (const auto* op = std::get_if<SeedsOp>(&params)) {
        Map<int32_t> mapa;
        if (op->replacement && op->replacement->width == in[0]->width()
            && op->replacement->height == in[0]->height()) {
            mapa = Map<int32_t>(in[0]->width(), in[0]->height());
            std::copy_n(op->replacement->data.get(), mapa.count(), mapa.data.get());
        } else {
            mapa = rasterize_seeds(op->seeds, in[0]->width(), in[0]->height());
        }
        long long por_rotulo[9] = {};
        for (std::size_t i = 0; i < mapa.count(); ++i) {
            if (mapa.data[i] > 0) ++por_rotulo[std::min<int32_t>(mapa.data[i], 8)];
        }
        std::string texto = std::to_string(op->seeds.active) + " traços";
        for (int k = 1; k <= 8; ++k) {
            if (por_rotulo[k] > 0) {
                texto += ", " + std::to_string(por_rotulo[k]) + " px de " + std::to_string(k);
            }
        }
        *note = texto;
        return make_label(std::move(mapa));
    }
    if (const auto* op = std::get_if<BilateralOp>(&params)) {
        return in[0]->kind == ValueKind::Scalar
                   ? make_scalar(bilateral(in[0]->scalar.view(), op->sigma_s, op->sigma_r))
                   : make_color(bilateral(in[0]->color.view(), op->sigma_s, op->sigma_r));
    }
    if (const auto* op = std::get_if<NonLocalMeansOp>(&params)) {
        return in[0]->kind == ValueKind::Scalar
                   ? make_scalar(nonlocal_means(in[0]->scalar.view(), op->h, op->patch, op->search))
                   : make_color(nonlocal_means(in[0]->color.view(), op->h, op->patch, op->search));
    }
    if (const auto* op = std::get_if<GuidedOp>(&params)) {
        return in[0]->kind == ValueKind::Scalar
                   ? make_scalar(guided_filter(in[0]->scalar.view(), op->radius, op->eps))
                   : make_color(guided_filter(in[0]->color.view(), op->radius, op->eps));
    }
    if (const auto* op = std::get_if<SlicOp>(&params)) {
        int quantos = 0;
        Map<int32_t> rotulos = slic(in[0]->color.view(), op->superpixels, op->compactness,
                                    op->iterations, &quantos);
        *note = std::to_string(quantos) + " superpixels conexos";
        return make_label(std::move(rotulos));
    }
    if (const auto* op = std::get_if<GranulometryOp>(&params)) {
        std::vector<double> area;
        Map<float> tamanho = granulometry(in[0]->scalar.view(), op->max_size, &area);
        const double total = area.front() - area.back();
        std::size_t pico = 1;
        *table = "tamanho,soma_depois_da_abertura,queda,fracao_da_queda\n";
        for (std::size_t n = 0; n < area.size(); ++n) {
            const double queda = n > 0 ? area[n - 1] - area[n] : 0.0;
            if (n > 0 && queda > area[pico - 1] - area[pico]) {
                pico = n;
            }
            char linha[96];
            std::snprintf(linha, sizeof(linha), "%zu,%.6f,%.6f,%.6f\n", n, area[n], queda,
                          total > 0.0 ? queda / total : 0.0);
            *table += linha;
        }
        char aviso[128];
        std::snprintf(aviso, sizeof(aviso),
                      "maior queda no tamanho %zu, com %.1f%% do que as aberturas tiraram", pico,
                      total > 0.0 ? 100.0 * (area[pico - 1] - area[pico]) / total : 0.0);
        *note = aviso;
        return make_scalar(std::move(tamanho));
    }
    if (std::get_if<EqualizeOp>(&params)) {
        Value out = in[0]->clone();
        const float fatia = out.kind == ValueKind::Scalar ? dominant_share(out.scalar.view())
                                                         : dominant_share(out.color.view());
        if (out.kind == ValueKind::Scalar) {
            equalize(out.scalar.view());
        } else {
            equalize(out.color.view());
        }
        if (fatia > 0.25f) {
            char aviso[128];
            std::snprintf(aviso, sizeof(aviso),
                          "%.0f%% dos pixels num valor só: a curva salta aí e eles saem juntos",
                          fatia * 100.0f);
            *note = aviso;
        }
        return out;
    }
    if (const auto* op = std::get_if<ClaheOp>(&params)) {
        Value out = in[0]->clone();
        if (out.kind == ValueKind::Scalar) {
            clahe(out.scalar.view(), op->tiles, op->clip);
        } else {
            clahe(out.color.view(), op->tiles, op->clip);
        }
        return out;
    }
    if (const auto* op = std::get_if<StretchOp>(&params)) {
        Value out = in[0]->clone();
        if (out.kind == ValueKind::Scalar) {
            stretch(out.scalar.view(), op->low, op->high);
        } else {
            stretch(out.color.view(), op->low, op->high);
        }
        return out;
    }
    if (const auto* op = std::get_if<CannyOp>(&params)) {
        return make_label(canny(in[0]->scalar.view(), op->sigma, op->low, op->high));
    }
    if (const auto* op = std::get_if<LogEdgeOp>(&params)) {
        return make_label(log_zero_crossings(in[0]->scalar.view(), op->sigma, op->slope));
    }
    if (const auto* op = std::get_if<AdaptiveThresholdOp>(&params)) {
        return make_label(adaptive_threshold(in[0]->scalar.view(), op->kind, op->radius,
                                             op->offset, op->k));
    }
    if (const auto* op = std::get_if<MultiOtsuOp>(&params)) {
        std::vector<float> niveis;
        Map<int32_t> saida = multi_otsu(in[0]->scalar.view(), op->classes, &niveis);
        std::string texto = "cortes em";
        for (float nivel : niveis) {
            texto += " " + std::to_string(nivel).substr(0, 6);
        }
        *note = texto;
        return make_label(std::move(saida));
    }
    if (const auto* op = std::get_if<CooccurrenceOp>(&params)) {
        const MapView<float> entrada = in[0]->scalar.view();
        float baixo = 0.0f;
        float alto = 1.0f;
        if (op->range_from_input && entrada.width > 0 && entrada.height > 0) {
            baixo = alto = entrada.at(0, 0);
            for (int y = 0; y < entrada.height; ++y) {
                for (int x = 0; x < entrada.width; ++x) {
                    baixo = std::min(baixo, entrada.at(x, y));
                    alto = std::max(alto, entrada.at(x, y));
                }
            }
        }
        Map<float> matriz =
            cooccurrence(entrada, op->levels, op->dx, op->dy, baixo, alto, op->symmetric);
        const CooccurrenceStats t = cooccurrence_stats(matriz.view());
        char aviso[256];
        char correlacao[24];
        std::snprintf(correlacao, sizeof(correlacao),
                      t.correlation_defined ? "%.4f" : "indefinida", t.correlation);
        std::snprintf(aviso, sizeof(aviso),
                      "pmax %.4f, correlação %s, contraste %.4f, uniformidade %.4f, "
                      "homogeneidade %.4f, entropia %.4f bits",
                      t.max_probability, correlacao, t.contrast, t.uniformity, t.homogeneity,
                      t.entropy);
        *note = aviso;
        return make_scalar(std::move(matriz));
    }
    if (const auto* op = std::get_if<HoughAccumulatorOp>(&params)) {
        return make_scalar(hough_accumulator(in[0]->label.view(), op->thetas, op->rhos));
    }
    if (const auto* op = std::get_if<HoughLinesOp>(&params)) {
        return make_label(hough_lines(in[0]->label.view(), op->thetas, op->rhos, op->threshold,
                                      op->max_lines));
    }
    if (const auto* op = std::get_if<HoughCirclesOp>(&params)) {
        return make_label(hough_circles(in[0]->label.view(), op->min_radius, op->max_radius,
                                        op->step, op->threshold, op->max_circles));
    }
    if (const auto* op = std::get_if<WatershedOp>(&params)) {
        Map<int32_t> saida = watershed(in[0]->scalar.view(), in[1]->label.view(),
                                       in[2]->label.view(), adjacency_by_radius(op->radius),
                                       op->lines);
        int32_t maior = 0;
        for (std::size_t i = 0; i < saida.count(); ++i) {
            maior = std::max(maior, saida.data[i]);
        }
        *note = std::to_string(maior) + " bacias";
        return make_label(std::move(saida));
    }
    if (const auto* op = std::get_if<DistanceOp>(&params)) {
        return make_scalar(distance_transform(in[0]->label.view(), op->inside, op->metric));
    }
    if (const auto* op = std::get_if<ResizeOp>(&params)) {
        const int w = op->by_scale
                          ? std::max(1, static_cast<int>(std::lround(in[0]->width() * op->scale)))
                          : std::max(1, op->width);
        const int h = op->by_scale
                          ? std::max(1, static_cast<int>(std::lround(in[0]->height() * op->scale)))
                          : std::max(1, op->height);
        const Affine mapa = affine_scale(static_cast<float>(w) / in[0]->width(),
                                         static_cast<float>(h) / in[0]->height());
        *note = std::to_string(w) + " x " + std::to_string(h);
        switch (in[0]->kind) {
            case ValueKind::Color:
                return make_color(warp(in[0]->color.view(), w, h, mapa, op->interp));
            case ValueKind::Scalar:
                return make_scalar(warp(in[0]->scalar.view(), w, h, mapa, op->interp));
            default:
                return make_label(warp(in[0]->label.view(), w, h, mapa));
        }
    }
    if (const auto* op = std::get_if<RotateOp>(&params)) {
        const float w = static_cast<float>(in[0]->width());
        const float h = static_cast<float>(in[0]->height());
        int dw = in[0]->width();
        int dh = in[0]->height();
        if (op->expand) {
            const float r = op->degrees * std::numbers::pi_v<float> / 180.0f;
            const float c = std::fabs(std::cos(r));
            const float s = std::fabs(std::sin(r));
            dw = static_cast<int>(std::ceil(w * c + h * s));
            dh = static_cast<int>(std::ceil(w * s + h * c));
        }
        const Affine mapa = affine_rotation(op->degrees, w * 0.5f, h * 0.5f, dw * 0.5f, dh * 0.5f);
        *note = std::to_string(dw) + " x " + std::to_string(dh);
        switch (in[0]->kind) {
            case ValueKind::Color:
                return make_color(warp(in[0]->color.view(), dw, dh, mapa, op->interp));
            case ValueKind::Scalar:
                return make_scalar(warp(in[0]->scalar.view(), dw, dh, mapa, op->interp));
            default:
                return make_label(warp(in[0]->label.view(), dw, dh, mapa));
        }
    }
    if (const auto* op = std::get_if<CropOp>(&params)) {
        switch (in[0]->kind) {
            case ValueKind::Color:
                return make_color(crop(in[0]->color.view(), op->x, op->y, op->width, op->height));
            case ValueKind::Scalar:
                return make_scalar(crop(in[0]->scalar.view(), op->x, op->y, op->width, op->height));
            default:
                return make_label(crop(in[0]->label.view(), op->x, op->y, op->width, op->height));
        }
    }
    if (const auto* op = std::get_if<FlipOp>(&params)) {
        switch (in[0]->kind) {
            case ValueKind::Color:
                return make_color(
                    flip(in[0]->color.view(), op->horizontal, op->vertical, op->transpose));
            case ValueKind::Scalar:
                return make_scalar(
                    flip(in[0]->scalar.view(), op->horizontal, op->vertical, op->transpose));
            default:
                return make_label(
                    flip(in[0]->label.view(), op->horizontal, op->vertical, op->transpose));
        }
    }
    if (const auto* op = std::get_if<QuantizeOp>(&params)) {
        Value out = in[0]->clone();
        if (out.kind == ValueKind::Scalar) {
            quantize(out.scalar.view(), op->levels);
        } else if (out.kind == ValueKind::Color) {
            quantize(out.color.view(), op->levels);
        }
        return out;
    }
    if (const auto* op = std::get_if<ReconstructOp>(&params)) {
        return make_label(reconstruct(in[0]->label.view(), in[1]->label.view(),
                                      adjacency_by_radius(op->radius)));
    }
    if (const auto* op = std::get_if<FillHolesOp>(&params)) {
        return make_label(fill_holes(in[0]->label.view(), adjacency_by_radius(op->radius)));
    }
    if (const auto* op = std::get_if<ThinOp>(&params)) {
        return make_label(thinning(in[0]->label.view(), op->kind, op->iterations));
    }
    if (const auto* op = std::get_if<HitMissOp>(&params)) {
        return make_label(hit_or_miss(in[0]->label.view(), op->pattern));
    }
    if (const auto* op = std::get_if<ComponentsOp>(&params)) {
        const Adjacency adjacency = adjacency_by_radius(op->radius);
        std::vector<Region> todas;
        std::vector<Region> sobraram;
        Map<int32_t> labels =
            label_and_filter(in[0]->label.view(), adjacency, op->filter, &todas, &sobraram);
        *note = std::to_string(sobraram.size()) + " de " + std::to_string(todas.size()) +
                " componentes, " + std::to_string(adjacency.offsets.size()) + " vizinhos";
        return make_label(std::move(labels));
    }
    if (const auto* op = std::get_if<ConvolveOp>(&params)) {
        Kernel kernel = op->kernel;
        if (op->normalize) {
            kernel.normalize();
        }
        bool pela_fft = false;
        Value out;
        if (in[0]->kind == ValueKind::Scalar) {
            out = make_scalar(convolve(in[0]->scalar.view(), kernel, op->border, op->flip,
                                       op->path, &pela_fft));
        } else {
            out = make_color(convolve(in[0]->color.view(), kernel, op->border, op->flip, op->path,
                                      &pela_fft));
        }
        if (op->path == ConvPath::Auto) {
            *note = pela_fft ? "pela frequência, que o kernel é grande" : "pelo caminho direto";
        }
        return out;
    }
    if (const auto* op = std::get_if<OverlayOp>(&params)) {
        Value out = in[0]->clone();
        overlay_labels(out.color.view(), in[1]->label.view(), op->opacity);
        return out;
    }
    return Value{};
}

}  // namespace

const char* threshold_unit_name(ThresholdUnit unit) {
    switch (unit) {
        case ThresholdUnit::Absolute: return "absoluto";
        case ThresholdUnit::Fraction: return "fração";
        case ThresholdUnit::Level: return "nível";
    }
    return "?";
}

float threshold_absolute(const ThresholdOp& op, float lo, float hi) {
    const float span = (hi > lo) ? (hi - lo) : 1.0f;
    switch (op.unit) {
        case ThresholdUnit::Absolute:
            return op.level;
        case ThresholdUnit::Fraction:
            return lo + op.level * span;
        default:
            return lo + op.level / static_cast<float>((1 << op.bits) - 1) * span;
    }
}

bool poly_accepts(Poly poly, ValueKind kind) {
    switch (poly) {
        case Poly::ColorOrScalar:
            return kind == ValueKind::Color || kind == ValueKind::Scalar;
        case Poly::ScalarOrLabel:
            return kind == ValueKind::Scalar || kind == ValueKind::Label;
        case Poly::Any:
            return true;
        case Poly::Pair:
            return true;
        case Poly::PairTone:
            return kind != ValueKind::Label;
        case Poly::None:
            break;
    }
    return false;
}

OpInfo op_info(const OpParams& params) {
    return std::visit(
        [](auto&& op) -> OpInfo {
            using T = std::decay_t<decltype(op)>;
            if constexpr (std::is_same_v<T, SourceOp>) {
                return {"origem", 0, {}, ValueKind::Color};
            } else if constexpr (std::is_same_v<T, ExposureOp>) {
                return {"exposição", 1, {ValueKind::Color}, ValueKind::Color};
            } else if constexpr (std::is_same_v<T, ContrastOp>) {
                return {"contraste", 1, {ValueKind::Color}, ValueKind::Color};
            } else if constexpr (std::is_same_v<T, GammaOp>) {
                return {"gama", 1, {ValueKind::Color}, ValueKind::Color};
            } else if constexpr (std::is_same_v<T, InvertOp>) {
                return {"inverter", 1, {ValueKind::Color}, ValueKind::Color, Poly::Any};
            } else if constexpr (std::is_same_v<T, ChannelOp>) {
                return {"canal", 1, {ValueKind::Color}, ValueKind::Scalar};
            } else if constexpr (std::is_same_v<T, ThresholdOp>) {
                return {"threshold", 1, {ValueKind::Scalar}, ValueKind::Label};
            } else if constexpr (std::is_same_v<T, ConvolveOp>) {
                return {"convolução", 1, {ValueKind::Color}, ValueKind::Color,
                        Poly::ColorOrScalar};
            } else if constexpr (std::is_same_v<T, MorphologyOp>) {
                return {"morfologia", 1, {ValueKind::Scalar}, ValueKind::Scalar,
                        Poly::ScalarOrLabel};
            } else if constexpr (std::is_same_v<T, CannyOp>) {
                return {"canny", 1, {ValueKind::Scalar}, ValueKind::Label};
            } else if constexpr (std::is_same_v<T, LogEdgeOp>) {
                return {"zero-crossings", 1, {ValueKind::Scalar}, ValueKind::Label};
            } else if constexpr (std::is_same_v<T, AdaptiveThresholdOp>) {
                return {"limiar local", 1, {ValueKind::Scalar}, ValueKind::Label};
            } else if constexpr (std::is_same_v<T, MultiOtsuOp>) {
                return {"multi-Otsu", 1, {ValueKind::Scalar}, ValueKind::Label};
            } else if constexpr (std::is_same_v<T, FelzenszwalbOp>) {
                return {"Felzenszwalb", 1, {ValueKind::Color}, ValueKind::Label};
            } else if constexpr (std::is_same_v<T, GraphCutOp>) {
                return {"graph cut", 2, {ValueKind::Scalar, ValueKind::Label}, ValueKind::Label};
            } else if constexpr (std::is_same_v<T, RandomWalkerOp>) {
                return {"random walker", 2, {ValueKind::Scalar, ValueKind::Label},
                        op.probability ? ValueKind::Scalar : ValueKind::Label};
            } else if constexpr (std::is_same_v<T, IftOp>) {
                const ValueKind saida =
                    op.output == ForestOutput::Cost ? ValueKind::Scalar : ValueKind::Label;
                if (op.function == PathFunction::Oift) {
                    return {"IFT", 3, {ValueKind::Scalar, ValueKind::Label, ValueKind::Scalar},
                            saida};
                }
                return {"IFT", 2, {ValueKind::Scalar, ValueKind::Label}, saida};
            } else if constexpr (std::is_same_v<T, SeedsOp>) {
                return {"sementes", 1, {ValueKind::Color}, ValueKind::Label, Poly::Any};
            } else if constexpr (std::is_same_v<T, BilateralOp>) {
                return {"bilateral", 1, {ValueKind::Color}, ValueKind::Color, Poly::ColorOrScalar};
            } else if constexpr (std::is_same_v<T, NonLocalMeansOp>) {
                return {"non-local means", 1, {ValueKind::Color}, ValueKind::Color,
                        Poly::ColorOrScalar};
            } else if constexpr (std::is_same_v<T, GuidedOp>) {
                return {"filtro guiado", 1, {ValueKind::Color}, ValueKind::Color,
                        Poly::ColorOrScalar};
            } else if constexpr (std::is_same_v<T, SlicOp>) {
                return {"SLIC", 1, {ValueKind::Color}, ValueKind::Label};
            } else if constexpr (std::is_same_v<T, GranulometryOp>) {
                return {"granulometria", 1, {ValueKind::Scalar}, ValueKind::Scalar};
            } else if constexpr (std::is_same_v<T, SampleDistanceOp>) {
                return {"distância à amostra", 2, {ValueKind::Color, ValueKind::Label},
                        ValueKind::Scalar};
            } else if constexpr (std::is_same_v<T, RegionGrowOp>) {
                return {"crescer região", 2, {ValueKind::Scalar, ValueKind::Label},
                        ValueKind::Label};
            } else if constexpr (std::is_same_v<T, SplitMergeOp>) {
                return {"dividir e fundir", 1, {ValueKind::Scalar}, ValueKind::Label};
            } else if constexpr (std::is_same_v<T, NotchOp>) {
                return {"notch", 1, {ValueKind::Color}, ValueKind::Color, Poly::ColorOrScalar};
            } else if constexpr (std::is_same_v<T, TemplateMatchOp>) {
                return {"correlação", 2, {ValueKind::Scalar, ValueKind::Scalar},
                        ValueKind::Scalar};
            } else if constexpr (std::is_same_v<T, PyramidOp>) {
                return {"pirâmide", 1, {ValueKind::Color}, ValueKind::Color,
                        Poly::ColorOrScalar};
            } else if constexpr (std::is_same_v<T, DwtOp>) {
                return {"DWT", 1, {ValueKind::Color}, ValueKind::Color, Poly::ColorOrScalar};
            } else if constexpr (std::is_same_v<T, WaveletShrinkOp>) {
                return {"limiar de wavelet", 1, {ValueKind::Color}, ValueKind::Color,
                        Poly::ColorOrScalar};
            } else if constexpr (std::is_same_v<T, CooccurrenceOp>) {
                return {"co-ocorrência", 1, {ValueKind::Scalar}, ValueKind::Scalar};
            } else if constexpr (std::is_same_v<T, HoughAccumulatorOp>) {
                return {"acumulador de Hough", 1, {ValueKind::Label}, ValueKind::Scalar};
            } else if constexpr (std::is_same_v<T, HoughLinesOp>) {
                return {"retas de Hough", 1, {ValueKind::Label}, ValueKind::Label};
            } else if constexpr (std::is_same_v<T, HoughCirclesOp>) {
                return {"círculos de Hough", 1, {ValueKind::Label}, ValueKind::Label};
            } else if constexpr (std::is_same_v<T, WatershedOp>) {
                return {"watershed", 3,
                        {ValueKind::Scalar, ValueKind::Label, ValueKind::Label},
                        ValueKind::Label};
            } else if constexpr (std::is_same_v<T, ResizeOp>) {
                return {"redimensionar", 1, {ValueKind::Color}, ValueKind::Color, Poly::Any};
            } else if constexpr (std::is_same_v<T, RotateOp>) {
                return {"girar", 1, {ValueKind::Color}, ValueKind::Color, Poly::Any};
            } else if constexpr (std::is_same_v<T, CropOp>) {
                return {"recortar", 1, {ValueKind::Color}, ValueKind::Color, Poly::Any};
            } else if constexpr (std::is_same_v<T, FlipOp>) {
                return {"espelhar", 1, {ValueKind::Color}, ValueKind::Color, Poly::Any};
            } else if constexpr (std::is_same_v<T, QuantizeOp>) {
                return {"quantizar", 1, {ValueKind::Color}, ValueKind::Color,
                        Poly::ColorOrScalar};
            } else if constexpr (std::is_same_v<T, DistanceOp>) {
                return {"distância", 1, {ValueKind::Label}, ValueKind::Scalar};
            } else if constexpr (std::is_same_v<T, ReconstructOp>) {
                return {"reconstruir", 2, {ValueKind::Label, ValueKind::Label}, ValueKind::Label};
            } else if constexpr (std::is_same_v<T, FillHolesOp>) {
                return {"preencher buracos", 1, {ValueKind::Label}, ValueKind::Label};
            } else if constexpr (std::is_same_v<T, ThinOp>) {
                return {"afinar", 1, {ValueKind::Label}, ValueKind::Label};
            } else if constexpr (std::is_same_v<T, HitMissOp>) {
                return {"hit-or-miss", 1, {ValueKind::Label}, ValueKind::Label};
            } else if constexpr (std::is_same_v<T, ComponentsOp>) {
                return {"componentes", 1, {ValueKind::Label}, ValueKind::Label};
            } else if constexpr (std::is_same_v<T, EqualizeOp>) {
                return {"equalizar", 1, {ValueKind::Color}, ValueKind::Color,
                        Poly::ColorOrScalar};
            } else if constexpr (std::is_same_v<T, MetricsOp>) {
                return {"métricas", 2, {ValueKind::Color, ValueKind::Color}, ValueKind::Scalar,
                        Poly::PairTone};
            } else if constexpr (std::is_same_v<T, CombineOp>) {
                return {"combinar", 2, {ValueKind::Color, ValueKind::Color}, ValueKind::Color,
                        Poly::Pair};
            } else if constexpr (std::is_same_v<T, RankOp>) {
                return {"ordem", 1, {ValueKind::Color}, ValueKind::Color, Poly::ColorOrScalar};
            } else if constexpr (std::is_same_v<T, MatchOp>) {
                return {"casar histograma", 2, {ValueKind::Color, ValueKind::Color},
                        ValueKind::Color, Poly::PairTone};
            } else if constexpr (std::is_same_v<T, NoiseOp>) {
                return {"ruído", 1, {ValueKind::Color}, ValueKind::Color, Poly::ColorOrScalar};
            } else if constexpr (std::is_same_v<T, MeanOp>) {
                return {"média", 1, {ValueKind::Color}, ValueKind::Color, Poly::ColorOrScalar};
            } else if constexpr (std::is_same_v<T, AdaptiveOp>) {
                return {"redução adaptativa", 1, {ValueKind::Color}, ValueKind::Color,
                        Poly::ColorOrScalar};
            } else if constexpr (std::is_same_v<T, AdaptiveMedianOp>) {
                return {"mediana adaptativa", 1, {ValueKind::Color}, ValueKind::Color,
                        Poly::ColorOrScalar};
            } else if constexpr (std::is_same_v<T, DegradeOp>) {
                return {"degradar", 1, {ValueKind::Color}, ValueKind::Color, Poly::ColorOrScalar};
            } else if constexpr (std::is_same_v<T, RestoreOp>) {
                return {"restaurar", 1, {ValueKind::Color}, ValueKind::Color, Poly::ColorOrScalar};
            } else if constexpr (std::is_same_v<T, SpectrumOp>) {
                return {"espectro", 1, {ValueKind::Color}, ValueKind::Scalar,
                        Poly::ColorOrScalar};
            } else if constexpr (std::is_same_v<T, FreqFilterOp>) {
                return {"filtro de frequência", 1, {ValueKind::Color}, ValueKind::Color,
                        Poly::ColorOrScalar};
            } else if constexpr (std::is_same_v<T, BitPlaneOp>) {
                return {"plano de bit", 1, {ValueKind::Color}, ValueKind::Scalar,
                        Poly::ColorOrScalar};
            } else if constexpr (std::is_same_v<T, ColorGradientOp>) {
                return {"gradiente de cor", 1, {ValueKind::Color}, ValueKind::Scalar};
            } else if constexpr (std::is_same_v<T, ColorDistanceOp>) {
                return {"distância de cor", 1, {ValueKind::Color}, ValueKind::Scalar};
            } else if constexpr (std::is_same_v<T, PseudoColorOp>) {
                return {"pseudo-cor", 1, {ValueKind::Scalar}, ValueKind::Color};
            } else if constexpr (std::is_same_v<T, ComposeOp>) {
                return {"compor", 3, {ValueKind::Scalar, ValueKind::Scalar, ValueKind::Scalar},
                        ValueKind::Color};
            } else if constexpr (std::is_same_v<T, CurveOp>) {
                return {"curva", 1, {ValueKind::Color}, ValueKind::Color, Poly::ColorOrScalar};
            } else if constexpr (std::is_same_v<T, ClaheOp>) {
                return {"clahe", 1, {ValueKind::Color}, ValueKind::Color, Poly::ColorOrScalar};
            } else if constexpr (std::is_same_v<T, StretchOp>) {
                return {"alongar", 1, {ValueKind::Color}, ValueKind::Color,
                        Poly::ColorOrScalar};
            } else {
                return {"overlay", 2, {ValueKind::Color, ValueKind::Label}, ValueKind::Color};
            }
        },
        params);
}

Chain::Chain() {
    Stage source;
    source.id = 0;
    source.params = SourceOp{};
    stages.push_back(std::move(source));
}

int Chain::index_of(int id) const {
    for (std::size_t i = 0; i < stages.size(); ++i) {
        if (stages[i].id == id) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

ValueKind Chain::kind_of(int index) const {
    if (index < 0 || index >= static_cast<int>(stages.size())) {
        return ValueKind::Color;
    }
    if (index < static_cast<int>(outputs.size()) && !outputs[index].empty()) {
        return outputs[index].kind;
    }
    return op_info(stages[index].params).output;
}

bool Chain::can_feed(const OpInfo& info, int k, int index) const {
    if (index < 0 || index >= static_cast<int>(stages.size())) {
        return false;
    }
    const ValueKind produced = kind_of(index);
    return (info.poly != Poly::None) ? poly_accepts(info.poly, produced)
                                     : (produced == info.inputs[k]);
}

int Chain::find_input(const OpInfo& info, int k, int prefer_id, int limit) const {
    if (prefer_id >= 0) {
        const int index = index_of(prefer_id);
        if (index >= 0 && index < limit && can_feed(info, k, index)) {
            return prefer_id;
        }
    }
    for (int i = limit - 1; i >= 0; --i) {
        if (can_feed(info, k, i)) {
            return stages[i].id;
        }
    }
    return -1;
}

bool Chain::can_add(const OpParams& params) const {
    const OpInfo info = op_info(params);
    for (int k = 0; k < info.input_count; ++k) {
        if (find_input(info, k, -1, static_cast<int>(stages.size())) < 0) {
            return false;
        }
    }
    return true;
}

void Chain::wire_inputs(const OpParams& params_of_info, int prefer_id, int limit,
                        std::vector<int>* inputs) const {
    const OpInfo info = op_info(params_of_info);
    inputs->assign(static_cast<std::size_t>(info.input_count), -1);
    if (info.input_count <= 0) {
        return;
    }

    // Entradas que pedem tipos diferentes cada uma acha a sua sozinha.
    bool mesmo_tipo = true;
    for (int k = 1; k < info.input_count && mesmo_tipo; ++k) {
        mesmo_tipo = info.inputs[k] == info.inputs[0];
    }
    if (!mesmo_tipo || info.input_count == 1) {
        for (int k = 0; k < info.input_count; ++k) {
            (*inputs)[static_cast<std::size_t>(k)] = find_input(info, k, prefer_id, limit);
        }
        return;
    }

    // Compor sabe o que quer: se existirem canais do mesmo espaço, cada slot
    // pega o seu, em vez de sair chutando pela ordem da lista.
    if (const auto* compor = std::get_if<ComposeOp>(&params_of_info)) {
        bool achou_todos = true;
        std::vector<int> escolhidos(3, -1);
        for (int k = 0; k < 3 && achou_todos; ++k) {
            for (int i = limit - 1; i >= 0; --i) {
                const auto* canal = std::get_if<ChannelOp>(&stages[static_cast<std::size_t>(i)].params);
                if (canal && canal->space == compor->space && canal->component == k) {
                    escolhidos[static_cast<std::size_t>(k)] = stages[static_cast<std::size_t>(i)].id;
                    break;
                }
            }
            achou_todos = escolhidos[static_cast<std::size_t>(k)] >= 0;
        }
        if (achou_todos) {
            *inputs = escolhidos;
            return;
        }
    }

    std::vector<int> candidatos;
    for (int i = 0; i < limit; ++i) {
        if (can_feed(info, 0, i)) {
            candidatos.push_back(stages[static_cast<std::size_t>(i)].id);
        }
    }
    if (candidatos.empty()) {
        return;
    }

    const int sobra = static_cast<int>(candidatos.size()) - info.input_count;
    for (int k = 0; k < info.input_count; ++k) {
        const int at = std::max(0, sobra + k);
        (*inputs)[static_cast<std::size_t>(k)] =
            candidatos[static_cast<std::size_t>(std::min(at, static_cast<int>(candidatos.size()) - 1))];
    }
}

int Chain::add(OpParams params, int prefer_id, int position) {
    const int limit = (position < 0 || position > static_cast<int>(stages.size()))
                          ? static_cast<int>(stages.size())
                          : position;

    Stage stage;
    stage.id = next_id++;
    stage.params = std::move(params);
    wire_inputs(stage.params, prefer_id, limit, &stage.inputs);

    const int id = stage.id;
    stages.insert(stages.begin() + limit, std::move(stage));
    return id;
}

bool Chain::move_stage(int id, int delta) {
    const int from = index_of(id);
    const int to = from + delta;
    if (from <= 0 || to <= 0 || to >= static_cast<int>(stages.size())) {
        return false;
    }

    std::swap(stages[static_cast<std::size_t>(from)], stages[static_cast<std::size_t>(to)]);
    for (std::size_t i = 0; i < stages.size(); ++i) {
        for (int input : stages[i].inputs) {
            const int at = index_of(input);
            if (at >= static_cast<int>(i)) {
                std::swap(stages[static_cast<std::size_t>(from)],
                          stages[static_cast<std::size_t>(to)]);
                return false;
            }
        }
    }
    return true;
}

void Chain::remove(int id) {
    if (id == 0) {
        return;
    }
    const int idx = index_of(id);
    if (idx < 0) {
        return;
    }
    stages.erase(stages.begin() + idx);
    for (Stage& stage : stages) {
        for (int& input : stage.inputs) {
            if (input == id) {
                input = -1;
            }
        }
    }
}

void Chain::evaluate(const Image& source) {
    outputs.clear();
    outputs.resize(stages.size());

    for (std::size_t i = 0; i < stages.size(); ++i) {
        Stage& stage = stages[i];
        stage.error.clear();
        stage.note.clear();
        stage.table.clear();
        stage.ms = 0.0;

        if (std::get_if<SourceOp>(&stage.params)) {
            const auto t0 = std::chrono::steady_clock::now();
            outputs[i] = make_color(source.clone());
            stage.ms = std::chrono::duration<double, std::milli>(
                           std::chrono::steady_clock::now() - t0).count();
            continue;
        }

        const OpInfo info = op_info(stage.params);
        Value* in[3] = {nullptr, nullptr, nullptr};

        for (int k = 0; k < info.input_count; ++k) {
            const int id = (k < static_cast<int>(stage.inputs.size())) ? stage.inputs[k] : -1;
            const int idx = index_of(id);
            if (idx < 0 || idx >= static_cast<int>(i)) {
                stage.error = "entrada não ligada";
                break;
            }
            if (outputs[idx].empty()) {
                stage.error = "entrada vazia";
                break;
            }
            if (info.poly != Poly::None) {
                if (!poly_accepts(info.poly, outputs[idx].kind)) {
                    stage.error = std::string("não roda sobre ") + kind_name(outputs[idx].kind);
                    break;
                }
            } else if (outputs[idx].kind != info.inputs[k]) {
                stage.error = std::string("espera ") + kind_name(info.inputs[k]) + ", recebeu " +
                              kind_name(outputs[idx].kind);
                break;
            }
            in[k] = &outputs[idx];
        }

        if (stage.error.empty() &&
            (info.poly == Poly::Pair || info.poly == Poly::PairTone)) {
            for (int k = 1; k < info.input_count; ++k) {
                if (in[0] && in[k] && in[0]->kind != in[k]->kind) {
                    stage.error = std::string("tipos diferentes: ") + kind_name(in[0]->kind) +
                                  " e " + kind_name(in[k]->kind);
                    break;
                }
            }
        }

        if (!stage.error.empty()) {
            continue;
        }
        const auto t0 = std::chrono::steady_clock::now();
        if (!stage.enabled) {
            outputs[i] = in[0]->clone();
        } else {
            outputs[i] = apply_op(stage.params, in, &stage.note, &stage.table);
        }
        stage.ms = std::chrono::duration<double, std::milli>(
                       std::chrono::steady_clock::now() - t0).count();
    }

    // Acumulado é a soma do próprio com tudo que ele precisou. Anda pela
    // dependência em vez de somar de 0 até i, senão um ramo paralelo que não
    // alimenta esse estágio entraria na conta. O visitado evita contar duas
    // vezes quem alimenta dois caminhos.
    std::vector<char> visto(stages.size());
    std::vector<int> pilha;
    for (std::size_t i = 0; i < stages.size(); ++i) {
        std::fill(visto.begin(), visto.end(), char{0});
        double soma = 0.0;
        pilha.assign(1, static_cast<int>(i));
        while (!pilha.empty()) {
            const int j = pilha.back();
            pilha.pop_back();
            if (j < 0 || j >= static_cast<int>(stages.size()) || visto[j]) {
                continue;
            }
            visto[j] = 1;
            soma += stages[j].ms;
            for (int id : stages[j].inputs) {
                pilha.push_back(index_of(id));
            }
        }
        stages[i].ms_total = soma;
    }
}

bool bridge_for(const Chain& chain, const OpParams& params, OpParams* bridge) {
    const OpInfo info = op_info(params);
    if (info.input_count != 1 || chain.can_add(params)) {
        return false;
    }

    // Otsu na ponte porque um limiar automático dá resultado na hora; trocar
    // pra manual depois é um clique.
    const OpParams candidates[] = {ChannelOp{}, ThresholdOp{0.5f, true}};
    for (const OpParams& candidate : candidates) {
        if (!chain.can_add(candidate)) {
            continue;
        }
        const ValueKind produced = op_info(candidate).output;
        const bool serve = (info.poly != Poly::None) ? poly_accepts(info.poly, produced)
                                                     : (produced == info.inputs[0]);
        if (serve) {
            *bridge = candidate;
            return true;
        }
    }
    return false;
}

const char* input_label(const OpParams& params, int k) {
    if (const auto* op = std::get_if<ComposeOp>(&params)) {
        return component_name(op->space, k);
    }
    if (std::get_if<OverlayOp>(&params)) {
        return k == 0 ? "cor" : "rótulos";
    }
    if (std::get_if<MatchOp>(&params)) {
        return k == 0 ? "origem" : "alvo";
    }
    if (std::get_if<CombineOp>(&params)) {
        return k == 0 ? "a" : "b";
    }
    if (std::get_if<MetricsOp>(&params)) {
        return k == 0 ? "referência" : "medida";
    }
    if (std::get_if<TemplateMatchOp>(&params)) {
        return k == 0 ? "imagem" : "gabarito";
    }
    if (std::get_if<RegionGrowOp>(&params)) {
        return k == 0 ? "imagem" : "sementes";
    }
    if (std::get_if<SampleDistanceOp>(&params)) {
        return k == 0 ? "imagem" : "amostra";
    }
    if (std::get_if<IftOp>(&params)) {
        return k == 0 ? "peso" : (k == 1 ? "sementes" : "intensidade");
    }
    if (std::get_if<GraphCutOp>(&params) || std::get_if<RandomWalkerOp>(&params)) {
        return k == 0 ? "imagem" : "sementes";
    }
    if (std::get_if<ReconstructOp>(&params)) {
        return k == 0 ? "marcador" : "máscara";
    }
    if (std::get_if<WatershedOp>(&params)) {
        return k == 0 ? "relevo" : (k == 1 ? "marcadores" : "máscara");
    }
    return "entrada";
}

std::string stage_summary(const OpParams& params) {
    char buffer[192] = {};

    if (const auto* op = std::get_if<ExposureOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "%+.2f EV", op->stops);
    } else if (const auto* op = std::get_if<ContrastOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "%+.2f", op->amount);
    } else if (const auto* op = std::get_if<GammaOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "gama %.2f", op->gamma);
    } else if (const auto* op = std::get_if<ChannelOp>(&params)) {
        if (op->space == Space::RGB && op->component == channel_luma) {
            std::snprintf(buffer, sizeof(buffer), "luminância %.3f/%.3f/%.3f%s", op->weight[0],
                          op->weight[1], op->weight[2], op->on_srgb ? ", sRGB" : "");
        } else {
            std::snprintf(buffer, sizeof(buffer), "%s, %s", space_name(op->space),
                          component_name(op->space, op->component));
        }
    } else if (const auto* op = std::get_if<ComposeOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "%s", space_name(op->space));
    } else if (const auto* op = std::get_if<ColorGradientOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "em %s", space_name(op->space));
    } else if (const auto* op = std::get_if<ColorDistanceOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "em %s, alvo %.2f %.2f %.2f", space_name(op->space),
                      op->reference[0], op->reference[1], op->reference[2]);
    } else if (const auto* op = std::get_if<ThresholdOp>(&params)) {
        if (op->otsu) {
            std::snprintf(buffer, sizeof(buffer), "Otsu");
        } else if (op->unit == ThresholdUnit::Level) {
            std::snprintf(buffer, sizeof(buffer), "acima do nível %.0f de %d", op->level,
                          (1 << op->bits) - 1);
        } else {
            std::snprintf(buffer, sizeof(buffer), "acima de %.4f (%s)", op->level,
                          threshold_unit_name(op->unit));
        }
    } else if (const auto* op = std::get_if<MorphologyOp>(&params)) {
        if (op->height != 0.0f) {
            std::snprintf(buffer, sizeof(buffer), "%s, raio %.2f, calota %.3f",
                          morph_name(op->operation), op->radius, op->height);
        } else {
            std::snprintf(buffer, sizeof(buffer), "%s, raio %.2f", morph_name(op->operation),
                          op->radius);
        }
    } else if (const auto* op = std::get_if<FelzenszwalbOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "k %.0f, sigma %.1f, mínimo %d", op->k, op->sigma,
                      op->min_size);
    } else if (const auto* op = std::get_if<GraphCutOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "sigma %.3f, lambda %.3f", op->sigma, op->lambda);
    } else if (const auto* op = std::get_if<RandomWalkerOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "beta %.0f%s", op->beta,
                      op->probability ? ", probabilidade" : "");
    } else if (const auto* op = std::get_if<IftOp>(&params)) {
        static const char* saidas[] = {"rótulo", "custo", "raiz", "predecessor"};
        if (op->function == PathFunction::Oift) {
            std::snprintf(buffer, sizeof(buffer), "OIFT, polaridade %.0f%%, %d níveis, %s",
                          op->polarity, op->levels, saidas[static_cast<int>(op->output)]);
            return buffer;
        }
        std::snprintf(buffer, sizeof(buffer), "%s, %s, %d níveis%s, %s", path_function_name(op->function),
                      arc_weight_name(op->arc), op->levels, op->base > 0 ? " + base" : "",
                      saidas[static_cast<int>(op->output)]);
    } else if (const auto* op = std::get_if<SeedsOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "%d traços", op->seeds.active);
    } else if (const auto* op = std::get_if<BilateralOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "sigma %.1f px, %.3f de valor", op->sigma_s,
                      op->sigma_r);
    } else if (const auto* op = std::get_if<NonLocalMeansOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "h %.3f, pedaço %d, busca %d", op->h, op->patch,
                      op->search);
    } else if (const auto* op = std::get_if<GuidedOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "raio %d, eps %.4f", op->radius, op->eps);
    } else if (const auto* op = std::get_if<SlicOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "%d pedidos, compacidade %.0f", op->superpixels,
                      op->compactness);
    } else if (const auto* op = std::get_if<GranulometryOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "até o tamanho %d", op->max_size);
    } else if (const auto* op = std::get_if<CannyOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "sigma %.2f, %.3f a %.3f", op->sigma, op->low,
                      op->high);
    } else if (const auto* op = std::get_if<LogEdgeOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "sigma %.2f, corte %.3f", op->sigma, op->slope);
    } else if (const auto* op = std::get_if<AdaptiveThresholdOp>(&params)) {
        if (op->kind == LocalThreshold::Sauvola) {
            std::snprintf(buffer, sizeof(buffer), "Sauvola, raio %.0f, k %.2f", op->radius, op->k);
        } else {
            std::snprintf(buffer, sizeof(buffer), "%s, raio %.0f, desconta %.3f",
                          local_threshold_name(op->kind), op->radius, op->offset);
        }
    } else if (const auto* op = std::get_if<MultiOtsuOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "%d classes", op->classes);
    } else if (const auto* op = std::get_if<SampleDistanceOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "%s em %s", sample_metric_name(op->metric),
                      space_name(op->space));
    } else if (const auto* op = std::get_if<RegionGrowOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "até %.3f da %s, raio %.2f", op->threshold,
                      op->rule == GrowRule::SeedMean ? "média da semente" : "média corrente",
                      op->radius);
    } else if (const auto* op = std::get_if<SplitMergeOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "desvio até %.3f, bloco mínimo %d", op->max_sigma,
                      op->min_size);
    } else if (const auto* op = std::get_if<NotchOp>(&params)) {
        const NotchSet& n = op->notches;
        std::string texto = n.pass ? "passa" : "rejeita";
        for (int k = 0; k < std::clamp(n.count, 0, kMaxNotches); ++k) {
            char centro[40];
            std::snprintf(centro, sizeof(centro), " (%.1f, %.1f)", n.u[k], n.v[k]);
            texto += centro;
        }
        std::snprintf(buffer, sizeof(buffer), "%s, %s, raio %.1f", texto.c_str(),
                      freq_shape_name(n.shape), n.radius);
    } else if (const auto* op = std::get_if<TemplateMatchOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "%d picos", op->peaks);
    } else if (const auto* op = std::get_if<PyramidOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "%s, %d níveis",
                      op->kind == PyramidKind::Gaussian ? "gaussiana" : "laplaciana", op->levels);
    } else if (const auto* op = std::get_if<DwtOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "%s, %d níveis", wavelet_name(op->wavelet),
                      op->levels);
    } else if (const auto* op = std::get_if<WaveletShrinkOp>(&params)) {
        char limiar[32];
        std::snprintf(limiar, sizeof(limiar), op->universal ? "universal" : "%.4f",
                      op->threshold);
        std::snprintf(buffer, sizeof(buffer), "%s, %d níveis, %s, limiar %s",
                      wavelet_name(op->wavelet), op->levels,
                      op->shrink == Shrink::Hard ? "duro" : "suave", limiar);
    } else if (const auto* op = std::get_if<CooccurrenceOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "%d níveis, desloca (%d, %d)%s%s", op->levels,
                      op->dx, op->dy, op->symmetric ? ", simétrica" : "",
                      op->range_from_input ? ", faixa da entrada" : "");
    } else if (const auto* op = std::get_if<HoughAccumulatorOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "%d ângulos por %d distâncias", op->thetas,
                      op->rhos);
    } else if (const auto* op = std::get_if<HoughLinesOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "até %d retas, corte %.2f", op->max_lines,
                      op->threshold);
    } else if (const auto* op = std::get_if<HoughCirclesOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "raio %.0f a %.0f, até %d círculos", op->min_radius,
                      op->max_radius, op->max_circles);
    } else if (const auto* op = std::get_if<WatershedOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "raio %.2f%s", op->radius,
                      op->lines ? ", com divisores" : "");
    } else if (const auto* op = std::get_if<ResizeOp>(&params)) {
        if (op->by_scale) {
            std::snprintf(buffer, sizeof(buffer), "fator %.3f, %s", op->scale,
                          interp_name(op->interp));
        } else {
            std::snprintf(buffer, sizeof(buffer), "%d x %d, %s", op->width, op->height,
                          interp_name(op->interp));
        }
    } else if (const auto* op = std::get_if<RotateOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "%.1f graus, %s%s", op->degrees,
                      interp_name(op->interp), op->expand ? ", com folga" : "");
    } else if (const auto* op = std::get_if<CropOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "%d x %d a partir de (%d, %d)", op->width,
                      op->height, op->x, op->y);
    } else if (const auto* op = std::get_if<FlipOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "%s%s%s", op->horizontal ? "horizontal " : "",
                      op->vertical ? "vertical " : "", op->transpose ? "transposta" : "");
    } else if (const auto* op = std::get_if<QuantizeOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "%d níveis", op->levels);
    } else if (const auto* op = std::get_if<DistanceOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "%s, %s", metric_name(op->metric),
                      op->inside ? "de dentro até o fundo" : "do fundo até o objeto");
    } else if (const auto* op = std::get_if<ThinOp>(&params)) {
        if (op->kind == Thin::Skeleton) {
            std::snprintf(buffer, sizeof(buffer), "esqueleto");
        } else {
            std::snprintf(buffer, sizeof(buffer), "%s, %d rodada%s", thin_name(op->kind),
                          op->iterations, op->iterations == 1 ? "" : "s");
        }
    } else if (const auto* op = std::get_if<FillHolesOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "raio %.2f", op->radius);
    } else if (const auto* op = std::get_if<ReconstructOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "raio %.2f", op->radius);
    } else if (const auto* op = std::get_if<ComponentsOp>(&params)) {
        std::string filtros;
        const auto& f = op->filter;
        if (f.only_label > 0) {
            filtros += ", só o " + std::to_string(f.only_label);
        } else {
            if (f.min_area > 0) filtros += ", área >= " + std::to_string(f.min_area);
            if (f.max_area > 0) filtros += ", área <= " + std::to_string(f.max_area);
            if (f.keep_largest > 0) filtros += ", " + std::to_string(f.keep_largest) + " maiores";
            if (f.drop_border) filtros += ", sem borda";
        }
        std::snprintf(buffer, sizeof(buffer), "raio %.2f%s", op->radius, filtros.c_str());
    } else if (const auto* op = std::get_if<StretchOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "percentis %.2f a %.2f", op->low, op->high);
    } else if (const auto* op = std::get_if<ClaheOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "%d pedaços, corte %.2f", op->tiles, op->clip);
    } else if (const auto* op = std::get_if<ConvolveOp>(&params)) {
        if (const char* conhecido = builtin_kernel_name(op->kernel)) {
            std::snprintf(buffer, sizeof(buffer), "%s, %s%s", conhecido, border_name(op->border),
                          op->flip ? ", espelhado" : "");
        } else {
            std::snprintf(buffer, sizeof(buffer), "%dx%d, soma %+.3f, %s%s", op->kernel.width,
                          op->kernel.height, op->kernel.sum(), border_name(op->border),
                          op->flip ? ", espelhado" : "");
        }
    } else if (const auto* op = std::get_if<CurveOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "%s   a=%.3f b=%.3f%s%s", op->expression, op->a,
                      op->b, op->target == CurveTarget::Rgb ? "" : ", em ",
                      op->target == CurveTarget::Rgb ? "" : curve_target_name(op->target));
    } else if (const auto* op = std::get_if<MetricsOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "%s%s", metric_map_name(op->map),
                      op->peak_from_reference ? ", pico da referência" : "");
    } else if (const auto* op = std::get_if<CombineOp>(&params)) {
        if (op->scale == 1.0f) {
            std::snprintf(buffer, sizeof(buffer), "%s", combine_name(op->operation));
        } else {
            std::snprintf(buffer, sizeof(buffer), "%s, escala %.3f", combine_name(op->operation),
                          op->scale);
        }
    } else if (const auto* op = std::get_if<RankOp>(&params)) {
        if (op->kind == Rank::AlphaTrimmed) {
            std::snprintf(buffer, sizeof(buffer), "%s, raio %.2f, corta %.0f%%",
                          rank_name(op->kind), op->radius, op->alpha * 100.0f);
        } else {
            std::snprintf(buffer, sizeof(buffer), "%s, raio %.2f", rank_name(op->kind),
                          op->radius);
        }
    } else if (const auto* op = std::get_if<NoiseOp>(&params)) {
        switch (op->kind) {
            case Noise::Gaussian:
                std::snprintf(buffer, sizeof(buffer), "gaussiano, média %.3f, desvio %.3f, semente %d",
                              op->a, op->b, op->seed);
                break;
            case Noise::SaltPepper:
                std::snprintf(buffer, sizeof(buffer), "sal e pimenta, %.1f%% e %.1f%%, semente %d",
                              op->a * 100.0f, op->b * 100.0f, op->seed);
                break;
            case Noise::Periodic:
                std::snprintf(buffer, sizeof(buffer), "periódico, amplitude %.3f, %.0f x %.0f ciclos",
                              op->a, op->b, op->c);
                break;
            default:
                std::snprintf(buffer, sizeof(buffer), "%s, a=%.3f b=%.3f, semente %d",
                              noise_name(op->kind), op->a, op->b, op->seed);
                break;
        }
    } else if (const auto* op = std::get_if<MeanOp>(&params)) {
        if (op->kind == Mean::Contraharmonic) {
            std::snprintf(buffer, sizeof(buffer), "contra-harmônica, raio %.2f, Q %+.2f",
                          op->radius, op->q);
        } else {
            std::snprintf(buffer, sizeof(buffer), "%s, raio %.2f", mean_name(op->kind),
                          op->radius);
        }
    } else if (const auto* op = std::get_if<AdaptiveOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "raio %.2f, variância do ruído %.5f", op->radius,
                      op->noise_variance);
    } else if (const auto* op = std::get_if<AdaptiveMedianOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "raio máximo %.2f", op->max_radius);
    } else if (const auto* op = std::get_if<DegradeOp>(&params)) {
        if (op->kind == Degradation::Motion) {
            std::snprintf(buffer, sizeof(buffer), "movimento %.1f x %.1f px", op->dx, op->dy);
        } else {
            std::snprintf(buffer, sizeof(buffer), "turbulência k=%.2f", op->k);
        }
    } else if (const auto* op = std::get_if<RestoreOp>(&params)) {
        char suposto[64];
        if (op->kind == Degradation::Motion) {
            std::snprintf(suposto, sizeof(suposto), "movimento %.1f x %.1f", op->dx, op->dy);
        } else {
            std::snprintf(suposto, sizeof(suposto), "turbulência k=%.2f", op->k);
        }
        switch (op->method) {
            case Restoration::Inverse:
                std::snprintf(buffer, sizeof(buffer), "inverso, corte %.3f, supondo %s",
                              op->limit, suposto);
                break;
            case Restoration::Wiener:
                std::snprintf(buffer, sizeof(buffer), "Wiener, K %.5f, supondo %s", op->parameter,
                              suposto);
                break;
            default:
                std::snprintf(buffer, sizeof(buffer), "mín. quadrados, gama %.5f, supondo %s",
                              op->parameter, suposto);
                break;
        }
    } else if (const auto* op = std::get_if<SpectrumOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "%s%s", pad_name(op->pad),
                      op->logarithmic ? ", log" : "");
    } else if (const auto* op = std::get_if<FreqFilterOp>(&params)) {
        if (op->kind == FreqKind::BandPass || op->kind == FreqKind::BandReject) {
            std::snprintf(buffer, sizeof(buffer), "%s %s, corte %.3f, largura %.3f",
                          freq_shape_name(op->shape), freq_kind_name(op->kind), op->cutoff,
                          op->width);
        } else {
            std::snprintf(buffer, sizeof(buffer), "%s %s, corte %.3f", freq_shape_name(op->shape),
                          freq_kind_name(op->kind), op->cutoff);
        }
    } else if (const auto* op = std::get_if<BitPlaneOp>(&params)) {
        std::snprintf(buffer, sizeof(buffer), "bit %d", op->plane);
    }

    return buffer;
}
