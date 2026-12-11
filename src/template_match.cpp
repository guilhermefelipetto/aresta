#include "template_match.h"

#include <algorithm>
#include <cmath>

#include "convolve.h"

Map<float> template_match(MapView<float> image, MapView<float> templ, bool* used_fft) {
    const int W = image.width;
    const int H = image.height;
    const int tw = templ.width;
    const int th = templ.height;
    Map<float> out(W, H);
    std::fill(out.data.get(), out.data.get() + out.count(), 0.0f);
    if (tw <= 0 || th <= 0 || tw > W || th > H) {
        return out;
    }

    double media = 0.0;
    for (int y = 0; y < th; ++y) {
        for (int x = 0; x < tw; ++x) media += templ.at(x, y);
    }
    const double n = static_cast<double>(tw) * th;
    media /= n;
    Kernel k(tw, th);
    double var_t = 0.0;
    for (int y = 0; y < th; ++y) {
        for (int x = 0; x < tw; ++x) {
            const double d = templ.at(x, y) - media;
            k.at(x, y) = static_cast<float>(d);
            var_t += d * d;
        }
    }
    if (var_t <= 0.0) {
        return out;
    }

    // Com o gabarito de média zero, o numerador é só a correlação com ele: a
    // média local da janela some da soma sozinha. Kernel grande cai na FFT.
    const Map<float> numerador = convolve(image, k, Border::Zero, false, ConvPath::Auto, used_fft);

    // Somas de f e f^2 por janela vêm das tabelas integrais, em double: em
    // float a subtração de duas somas grandes perde as casas da variância.
    const int iw = W + 1;
    std::vector<double> s1(static_cast<std::size_t>(iw) * (H + 1), 0.0);
    std::vector<double> s2(s1.size(), 0.0);
    for (int y = 0; y < H; ++y) {
        double linha1 = 0.0;
        double linha2 = 0.0;
        for (int x = 0; x < W; ++x) {
            const double v = image.at(x, y);
            linha1 += v;
            linha2 += v * v;
            s1[static_cast<std::size_t>(y + 1) * iw + x + 1] = s1[static_cast<std::size_t>(y) * iw + x + 1] + linha1;
            s2[static_cast<std::size_t>(y + 1) * iw + x + 1] = s2[static_cast<std::size_t>(y) * iw + x + 1] + linha2;
        }
    }
    const auto janela = [&](const std::vector<double>& s, int x0, int y0) {
        const int x1 = x0 + tw;
        const int y1 = y0 + th;
        return s[static_cast<std::size_t>(y1) * iw + x1] - s[static_cast<std::size_t>(y0) * iw + x1]
               - s[static_cast<std::size_t>(y1) * iw + x0] + s[static_cast<std::size_t>(y0) * iw + x0];
    };

    const int ax = k.anchor_x();
    const int ay = k.anchor_y();
    for (int y = ay; y + th - ay <= H; ++y) {
        for (int x = ax; x + tw - ax <= W; ++x) {
            const double soma = janela(s1, x - ax, y - ay);
            const double var_f = janela(s2, x - ax, y - ay) - soma * soma / n;
            if (var_f <= 1e-12 * n) {
                continue;
            }
            const double r = numerador.view().at(x, y) / std::sqrt(var_f * var_t);
            out.view().at(x, y) = static_cast<float>(std::clamp(r, -1.0, 1.0));
        }
    }
    return out;
}

std::vector<MatchPeak> match_peaks(MapView<float> response, int templ_w, int templ_h, int count) {
    std::vector<MatchPeak> picos;
    std::vector<MatchPeak> todos;
    todos.reserve(static_cast<std::size_t>(response.width) * response.height);
    for (int y = 0; y < response.height; ++y) {
        for (int x = 0; x < response.width; ++x) todos.push_back({x, y, response.at(x, y)});
    }
    std::sort(todos.begin(), todos.end(),
              [](const MatchPeak& a, const MatchPeak& b) { return a.score > b.score; });
    for (const MatchPeak& p : todos) {
        if (static_cast<int>(picos.size()) >= count) {
            break;
        }
        const bool perto = std::any_of(picos.begin(), picos.end(), [&](const MatchPeak& q) {
            return std::abs(q.x - p.x) < templ_w && std::abs(q.y - p.y) < templ_h;
        });
        if (!perto) {
            picos.push_back(p);
        }
    }
    return picos;
}
