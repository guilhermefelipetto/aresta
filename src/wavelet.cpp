#include "wavelet.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace {

// Passa-baixa de síntese de cada família. O de análise é o mesmo, e o
// passa-alta sai dele pela regra do espelho em quadratura.
std::vector<double> filtro(Wavelet w) {
    switch (w) {
        case Wavelet::Haar:
            return {0.7071067811865476, 0.7071067811865476};
        case Wavelet::Db2:
            return {0.48296291314469025, 0.836516303737469, 0.22414386804185735,
                    -0.12940952255092145};
        case Wavelet::Db4:
            return {0.23037781330885523, 0.7148465705525415,   0.6308807679295904,
                    -0.02798376941698385, -0.18703481171888114, 0.030841381835986965,
                    0.032883011666982945, -0.010597401784997278};
        case Wavelet::Sym4:
            return {-0.07576571478927333, -0.02963552764599851, 0.49761866763201545,
                    0.8037387518059161,   0.29785779560527736,  -0.09921954357684722,
                    -0.012603967262037833, 0.032223100604042702};
    }
    return {};
}

struct Banco {
    std::vector<double> h;
    std::vector<double> g;
};

Banco banco(Wavelet w) {
    Banco b;
    b.h = filtro(w);
    const std::size_t n = b.h.size();
    b.g.resize(n);
    for (std::size_t k = 0; k < n; ++k) {
        b.g[k] = ((k % 2) ? -1.0 : 1.0) * b.h[n - 1 - k];
    }
    return b;
}

// Um passo em uma linha de n amostras (n par): metade baixa na frente, metade
// alta atrás. Com extensão periódica a matriz do passo é ortogonal pra
// qualquer n par, mesmo menor que o filtro.
void analise(const double* x, double* out, int n, const Banco& b) {
    const int meio = n / 2;
    const int taps = static_cast<int>(b.h.size());
    for (int k = 0; k < meio; ++k) {
        double a = 0.0;
        double d = 0.0;
        for (int t = 0; t < taps; ++t) {
            const double v = x[(2 * k + t) % n];
            a += b.h[t] * v;
            d += b.g[t] * v;
        }
        out[k] = a;
        out[meio + k] = d;
    }
}

void sintese(const double* in, double* x, int n, const Banco& b) {
    const int meio = n / 2;
    const int taps = static_cast<int>(b.h.size());
    std::fill(x, x + n, 0.0);
    for (int k = 0; k < meio; ++k) {
        for (int t = 0; t < taps; ++t) {
            x[(2 * k + t) % n] += b.h[t] * in[k] + b.g[t] * in[meio + k];
        }
    }
}

struct Plano {
    int w = 0;
    int h = 0;
    std::vector<double> v;
    double& at(int x, int y) { return v[static_cast<std::size_t>(y) * w + x]; }
};

// Espelho sem repetir a borda: -1 vira 1. É o que não cria degrau novo.
int espelho(int i, int n) {
    if (n == 1) {
        return 0;
    }
    const int periodo = 2 * (n - 1);
    i %= periodo;
    if (i < 0) {
        i += periodo;
    }
    return i < n ? i : periodo - i;
}

int niveis_possiveis(int w, int h, int pedidos) {
    int lado = std::min(w, h);
    int n = 0;
    while (n < pedidos && lado >= 2) {
        lado = (lado + 1) / 2;
        ++n;
    }
    return std::max(1, n);
}

Plano estendido(MapView<float> image, int levels) {
    const int bloco = 1 << levels;
    Plano p;
    p.w = (image.width + bloco - 1) / bloco * bloco;
    p.h = (image.height + bloco - 1) / bloco * bloco;
    p.v.resize(static_cast<std::size_t>(p.w) * p.h);
    for (int y = 0; y < p.h; ++y) {
        for (int x = 0; x < p.w; ++x) {
            p.at(x, y) = image.at(espelho(x, image.width), espelho(y, image.height));
        }
    }
    return p;
}

void ida(Plano& p, int levels, const Banco& b) {
    std::vector<double> linha(static_cast<std::size_t>(std::max(p.w, p.h)));
    std::vector<double> saida(linha.size());
    int w = p.w;
    int h = p.h;
    for (int l = 0; l < levels; ++l) {
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) linha[x] = p.at(x, y);
            analise(linha.data(), saida.data(), w, b);
            for (int x = 0; x < w; ++x) p.at(x, y) = saida[x];
        }
        for (int x = 0; x < w; ++x) {
            for (int y = 0; y < h; ++y) linha[y] = p.at(x, y);
            analise(linha.data(), saida.data(), h, b);
            for (int y = 0; y < h; ++y) p.at(x, y) = saida[y];
        }
        w /= 2;
        h /= 2;
    }
}

void volta(Plano& p, int levels, const Banco& b) {
    std::vector<double> linha(static_cast<std::size_t>(std::max(p.w, p.h)));
    std::vector<double> saida(linha.size());
    for (int l = levels - 1; l >= 0; --l) {
        const int w = p.w >> l;
        const int h = p.h >> l;
        for (int x = 0; x < w; ++x) {
            for (int y = 0; y < h; ++y) linha[y] = p.at(x, y);
            sintese(linha.data(), saida.data(), h, b);
            for (int y = 0; y < h; ++y) p.at(x, y) = saida[y];
        }
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) linha[x] = p.at(x, y);
            sintese(linha.data(), saida.data(), w, b);
            for (int x = 0; x < w; ++x) p.at(x, y) = saida[x];
        }
    }
}

double energia(const std::vector<double>& v) {
    double s = 0.0;
    for (double x : v) s += x * x;
    return s;
}

// Detalhe tem cauda longa: esticar pelo máximo deixa meia dúzia de
// coeficientes de borda mandar na escala e o resto vira preto. O teto é o
// percentil 99.5 do módulo, e o que passa dele satura.
void esticar(Plano& p, int x0, int y0, int w, int h, bool modulo) {
    std::vector<double> valores;
    valores.reserve(static_cast<std::size_t>(w) * h);
    for (int y = y0; y < y0 + h; ++y) {
        for (int x = x0; x < x0 + w; ++x) {
            valores.push_back(modulo ? std::abs(p.at(x, y)) : p.at(x, y));
        }
    }
    if (valores.empty()) {
        return;
    }
    double lo = 0.0;
    double hi = 0.0;
    if (modulo) {
        const std::size_t k = std::min(valores.size() - 1, valores.size() * 995 / 1000);
        std::nth_element(valores.begin(), valores.begin() + k, valores.end());
        hi = valores[k];
    } else {
        const auto [mn, mx] = std::minmax_element(valores.begin(), valores.end());
        lo = *mn;
        hi = *mx;
    }
    const double faixa = hi > lo ? hi - lo : 1.0;
    for (int y = y0; y < y0 + h; ++y) {
        for (int x = x0; x < x0 + w; ++x) {
            const double v = modulo ? std::abs(p.at(x, y)) : p.at(x, y);
            p.at(x, y) = std::min(1.0, (v - lo) / faixa);
        }
    }
}

Map<float> para_mapa(Plano& p, int w, int h) {
    Map<float> m(w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            m.view().at(x, y) = static_cast<float>(p.at(x, y));
        }
    }
    return m;
}

// Binomial de cinco pontos do Burt e Adelson, separável.
constexpr double kBinomial[5] = {1.0 / 16, 4.0 / 16, 6.0 / 16, 4.0 / 16, 1.0 / 16};

Plano reduzir(Plano& p) {
    Plano tmp;
    tmp.w = (p.w + 1) / 2;
    tmp.h = p.h;
    tmp.v.resize(static_cast<std::size_t>(tmp.w) * tmp.h);
    for (int y = 0; y < p.h; ++y) {
        for (int x = 0; x < tmp.w; ++x) {
            double s = 0.0;
            for (int t = 0; t < 5; ++t) s += kBinomial[t] * p.at(espelho(2 * x + t - 2, p.w), y);
            tmp.at(x, y) = s;
        }
    }
    Plano out;
    out.w = tmp.w;
    out.h = (p.h + 1) / 2;
    out.v.resize(static_cast<std::size_t>(out.w) * out.h);
    for (int y = 0; y < out.h; ++y) {
        for (int x = 0; x < out.w; ++x) {
            double s = 0.0;
            for (int t = 0; t < 5; ++t) s += kBinomial[t] * tmp.at(x, espelho(2 * y + t - 2, p.h));
            out.at(x, y) = s;
        }
    }
    return out;
}

// Volta pro tamanho w x h intercalando zero e filtrando. O fator 2 por eixo
// repõe a média que os zeros tiraram.
Plano expandir(Plano& p, int w, int h) {
    const auto amostra = [](Plano& q, int i, int n, int y, bool eixo_x) {
        const int j = espelho(i, n);
        if (j % 2) {
            return 0.0;
        }
        return eixo_x ? q.at(j / 2, y) : q.at(y, j / 2);
    };
    Plano tmp;
    tmp.w = w;
    tmp.h = p.h;
    tmp.v.resize(static_cast<std::size_t>(tmp.w) * tmp.h);
    for (int y = 0; y < p.h; ++y) {
        for (int x = 0; x < w; ++x) {
            double s = 0.0;
            for (int t = 0; t < 5; ++t) s += kBinomial[t] * amostra(p, x + t - 2, w, y, true);
            tmp.at(x, y) = 2.0 * s;
        }
    }
    Plano out;
    out.w = w;
    out.h = h;
    out.v.resize(static_cast<std::size_t>(w) * h);
    for (int x = 0; x < w; ++x) {
        for (int y = 0; y < h; ++y) {
            double s = 0.0;
            for (int t = 0; t < 5; ++t) s += kBinomial[t] * amostra(tmp, y + t - 2, h, x, false);
            out.at(x, y) = 2.0 * s;
        }
    }
    return out;
}

template <class F> Image por_canal(ImageView image, F f) {
    Map<float> canal(image.width, image.height);
    Map<float> saidas[3];
    for (int c = 0; c < 3; ++c) {
        for (int y = 0; y < image.height; ++y) {
            for (int x = 0; x < image.width; ++x) canal.view().at(x, y) = image.at(x, y)[c];
        }
        saidas[c] = f(canal.view(), c);
    }
    Image out(saidas[0].width, saidas[0].height);
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            float* q = out.view().at(x, y);
            for (int c = 0; c < 3; ++c) q[c] = saidas[c].view().at(x, y);
            const bool dentro = x < image.width && y < image.height;
            q[3] = dentro ? image.at(x, y)[3] : 1.0f;
        }
    }
    return out;
}

}  // namespace

const char* wavelet_name(Wavelet w) {
    switch (w) {
        case Wavelet::Haar: return "Haar";
        case Wavelet::Db2: return "db2";
        case Wavelet::Db4: return "db4";
        case Wavelet::Sym4: return "sym4";
    }
    return "";
}

Map<float> pyramid(MapView<float> image, PyramidKind kind, int levels, double* roundtrip) {
    levels = niveis_possiveis(image.width, image.height, std::clamp(levels, 1, 10));
    std::vector<Plano> g(1);
    g[0].w = image.width;
    g[0].h = image.height;
    g[0].v.resize(static_cast<std::size_t>(image.width) * image.height);
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) g[0].at(x, y) = image.at(x, y);
    }
    for (int l = 1; l < levels; ++l) {
        g.push_back(reduzir(g.back()));
    }

    std::vector<Plano> niveis = g;
    if (kind == PyramidKind::Laplacian) {
        for (int l = 0; l + 1 < levels; ++l) {
            const Plano e = expandir(g[l + 1], g[l].w, g[l].h);
            for (std::size_t i = 0; i < niveis[l].v.size(); ++i) niveis[l].v[i] -= e.v[i];
        }
        Plano r = niveis.back();
        for (int l = levels - 2; l >= 0; --l) {
            Plano e = expandir(r, niveis[l].w, niveis[l].h);
            for (std::size_t i = 0; i < e.v.size(); ++i) e.v[i] += niveis[l].v[i];
            r = std::move(e);
        }
        double erro = 0.0;
        for (std::size_t i = 0; i < r.v.size(); ++i) erro = std::max(erro, std::abs(r.v[i] - g[0].v[i]));
        if (roundtrip) *roundtrip = erro;
    } else if (roundtrip) {
        *roundtrip = 0.0;
    }

    const int largura = image.width + (levels > 1 ? niveis[1].w : 0);
    Map<float> m(largura, image.height);
    std::fill(m.data.get(), m.data.get() + m.count(), 0.0f);
    int ox = 0;
    int oy = 0;
    for (int l = 0; l < levels; ++l) {
        for (int y = 0; y < niveis[l].h; ++y) {
            for (int x = 0; x < niveis[l].w; ++x) {
                m.view().at(ox + x, oy + y) = static_cast<float>(niveis[l].at(x, y));
            }
        }
        if (l == 0) {
            ox = image.width;
        } else {
            oy += niveis[l].h;
        }
    }
    return m;
}

Image pyramid(ImageView image, PyramidKind kind, int levels, double* roundtrip) {
    double pior = 0.0;
    Image out = por_canal(image, [&](MapView<float> c, int) {
        double e = 0.0;
        Map<float> m = pyramid(c, kind, levels, &e);
        pior = std::max(pior, e);
        return m;
    });
    if (roundtrip) *roundtrip = pior;
    return out;
}

Map<float> dwt(MapView<float> image, Wavelet w, int levels, bool per_band, double* energy_in,
               double* energy_out) {
    levels = niveis_possiveis(image.width, image.height, std::clamp(levels, 1, 8));
    Plano p = estendido(image, levels);
    if (energy_in) *energy_in = energia(p.v);
    ida(p, levels, banco(w));
    if (energy_out) *energy_out = energia(p.v);

    if (per_band) {
        int bw = p.w;
        int bh = p.h;
        for (int l = 0; l < levels; ++l) {
            bw /= 2;
            bh /= 2;
            esticar(p, bw, 0, bw, bh, true);
            esticar(p, 0, bh, bw, bh, true);
            esticar(p, bw, bh, bw, bh, true);
        }
        esticar(p, 0, 0, bw, bh, false);
    }
    return para_mapa(p, p.w, p.h);
}

Image dwt(ImageView image, Wavelet w, int levels, bool per_band, double* energy_in,
          double* energy_out) {
    double ein = 0.0;
    double eout = 0.0;
    Image out = por_canal(image, [&](MapView<float> c, int) {
        double a = 0.0;
        double b = 0.0;
        Map<float> m = dwt(c, w, levels, per_band, &a, &b);
        ein += a;
        eout += b;
        return m;
    });
    if (energy_in) *energy_in = ein;
    if (energy_out) *energy_out = eout;
    return out;
}

Map<float> wavelet_shrink(MapView<float> image, Wavelet w, int levels, Shrink shrink,
                          float threshold, float* used, double* zeroed) {
    levels = niveis_possiveis(image.width, image.height, std::clamp(levels, 1, 8));
    Plano p = estendido(image, levels);
    const Banco b = banco(w);
    ida(p, levels, b);

    double t = threshold;
    if (t < 0.0) {
        std::vector<double> hh;
        for (int y = p.h / 2; y < p.h; ++y) {
            for (int x = p.w / 2; x < p.w; ++x) hh.push_back(std::abs(p.at(x, y)));
        }
        std::nth_element(hh.begin(), hh.begin() + hh.size() / 2, hh.end());
        const double sigma = hh[hh.size() / 2] / 0.6745;
        t = sigma * std::sqrt(2.0 * std::log(static_cast<double>(image.width) * image.height));
    }

    const int aw = p.w >> levels;
    const int ah = p.h >> levels;
    long long total = 0;
    long long zerados = 0;
    for (int y = 0; y < p.h; ++y) {
        for (int x = 0; x < p.w; ++x) {
            if (x < aw && y < ah) {
                continue;
            }
            double& c = p.at(x, y);
            ++total;
            if (std::abs(c) <= t) {
                c = 0.0;
                ++zerados;
            } else if (shrink == Shrink::Soft) {
                c = c > 0.0 ? c - t : c + t;
            }
        }
    }
    volta(p, levels, b);
    if (used) *used = static_cast<float>(t);
    if (zeroed) *zeroed = total > 0 ? static_cast<double>(zerados) / total : 0.0;
    return para_mapa(p, image.width, image.height);
}

Image wavelet_shrink(ImageView image, Wavelet w, int levels, Shrink shrink, float threshold,
                     float* used, double* zeroed) {
    float soma_t = 0.0f;
    double soma_z = 0.0;
    Image out = por_canal(image, [&](MapView<float> c, int) {
        float t = 0.0f;
        double z = 0.0;
        Map<float> m = wavelet_shrink(c, w, levels, shrink, threshold, &t, &z);
        soma_t += t;
        soma_z += z;
        return m;
    });
    if (used) *used = soma_t / 3.0f;
    if (zeroed) *zeroed = soma_z / 3.0;
    return out;
}
