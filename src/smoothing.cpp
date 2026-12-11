#include "smoothing.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "color.h"
#include "parallel.h"

namespace {

// Planos separados: `valor` é o que se faz média, `guia` é onde se mede a
// diferença. Em escalar os dois são o mesmo.
struct Planos {
    int w = 0;
    int h = 0;
    std::vector<std::vector<float>> valor;
    std::vector<std::vector<float>> guia;
};

Planos de_mapa(MapView<float> m) {
    Planos p;
    p.w = m.width;
    p.h = m.height;
    p.valor.assign(1, std::vector<float>(static_cast<std::size_t>(p.w) * p.h));
    for (int y = 0; y < p.h; ++y) {
        for (int x = 0; x < p.w; ++x) p.valor[0][static_cast<std::size_t>(y) * p.w + x] = m.at(x, y);
    }
    p.guia = p.valor;
    return p;
}

Planos de_imagem(ImageView im) {
    Planos p;
    p.w = im.width;
    p.h = im.height;
    const std::size_t n = static_cast<std::size_t>(p.w) * p.h;
    p.valor.assign(3, std::vector<float>(n));
    p.guia.assign(3, std::vector<float>(n));
    for (int y = 0; y < p.h; ++y) {
        for (int x = 0; x < p.w; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * p.w + x;
            for (int c = 0; c < 3; ++c) {
                p.valor[c][i] = im.at(x, y)[c];
                p.guia[c][i] = linear_to_srgb(std::clamp(im.at(x, y)[c], 0.0f, 1.0f));
            }
        }
    }
    return p;
}

Map<float> para_mapa(const std::vector<float>& v, int w, int h) {
    Map<float> m(w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) m.view().at(x, y) = v[static_cast<std::size_t>(y) * w + x];
    }
    return m;
}

Image para_imagem(const std::vector<std::vector<float>>& v, ImageView alfa) {
    Image out(alfa.width, alfa.height);
    for (int y = 0; y < alfa.height; ++y) {
        for (int x = 0; x < alfa.width; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * alfa.width + x;
            float* q = out.view().at(x, y);
            for (int c = 0; c < 3; ++c) q[c] = v[c][i];
            q[3] = alfa.at(x, y)[3];
        }
    }
    return out;
}

// Média em caixa de raio r, com borda que só conta quem existe: perto da
// borda a janela encolhe em vez de inventar valor.
std::vector<float> caixa(const std::vector<float>& v, int w, int h, int r) {
    std::vector<double> horizontal(v.size());
    std::vector<float> out(v.size());
    parallel_for(0, h, [&](int y0, int y1) {
        std::vector<double> acum(static_cast<std::size_t>(w) + 1);
        for (int y = y0; y < y1; ++y) {
            acum[0] = 0.0;
            for (int x = 0; x < w; ++x) acum[x + 1] = acum[x] + v[static_cast<std::size_t>(y) * w + x];
            for (int x = 0; x < w; ++x) {
                const int a = std::max(0, x - r);
                const int b = std::min(w, x + r + 1);
                horizontal[static_cast<std::size_t>(y) * w + x] = (acum[b] - acum[a]) / (b - a);
            }
        }
    });
    parallel_for(0, w, [&](int x0, int x1) {
        std::vector<double> acum(static_cast<std::size_t>(h) + 1);
        for (int x = x0; x < x1; ++x) {
            acum[0] = 0.0;
            for (int y = 0; y < h; ++y) acum[y + 1] = acum[y] + horizontal[static_cast<std::size_t>(y) * w + x];
            for (int y = 0; y < h; ++y) {
                const int a = std::max(0, y - r);
                const int b = std::min(h, y + r + 1);
                out[static_cast<std::size_t>(y) * w + x] = static_cast<float>((acum[b] - acum[a]) / (b - a));
            }
        }
    });
    return out;
}

std::vector<std::vector<float>> bilateral_planos(const Planos& p, float sigma_s, float sigma_r) {
    const int r = std::max(1, static_cast<int>(std::ceil(2.0f * sigma_s)));
    const float inv_s = 1.0f / (2.0f * sigma_s * sigma_s);
    const float inv_r = 1.0f / (2.0f * std::max(sigma_r, 1e-4f) * std::max(sigma_r, 1e-4f));
    const std::size_t canais = p.valor.size();
    std::vector<std::vector<float>> out(canais, std::vector<float>(p.valor[0].size()));
    parallel_for(0, p.h, [&](int y0, int y1) {
        std::vector<double> soma(canais);
        for (int y = y0; y < y1; ++y) {
            for (int x = 0; x < p.w; ++x) {
                const std::size_t i = static_cast<std::size_t>(y) * p.w + x;
                std::fill(soma.begin(), soma.end(), 0.0);
                double peso_total = 0.0;
                for (int dy = -r; dy <= r; ++dy) {
                    const int sy = std::clamp(y + dy, 0, p.h - 1);
                    for (int dx = -r; dx <= r; ++dx) {
                        const int sx = std::clamp(x + dx, 0, p.w - 1);
                        const std::size_t j = static_cast<std::size_t>(sy) * p.w + sx;
                        float d2 = 0.0f;
                        for (std::size_t c = 0; c < canais; ++c) {
                            const float d = p.guia[c][j] - p.guia[c][i];
                            d2 += d * d;
                        }
                        const double peso = std::exp(-(dx * dx + dy * dy) * inv_s - d2 * inv_r);
                        peso_total += peso;
                        for (std::size_t c = 0; c < canais; ++c) soma[c] += peso * p.valor[c][j];
                    }
                }
                for (std::size_t c = 0; c < canais; ++c) out[c][i] = static_cast<float>(soma[c] / peso_total);
            }
        }
    });
    return out;
}

std::vector<std::vector<float>> nlm_planos(const Planos& p, float h, int pr, int sr) {
    const std::size_t n = p.valor[0].size();
    const std::size_t canais = p.valor.size();
    const float inv_h2 = 1.0f / std::max(h * h, 1e-10f);
    std::vector<std::vector<double>> soma(canais, std::vector<double>(n, 0.0));
    std::vector<double> peso_total(n, 0.0);
    std::vector<float> peso_max(n, 0.0f);
    std::vector<float> d2(n);

    for (int dy = -sr; dy <= sr; ++dy) {
        for (int dx = -sr; dx <= sr; ++dx) {
            if (dx == 0 && dy == 0) {
                continue;
            }
            parallel_for(0, p.h, [&](int y0, int y1) {
                for (int y = y0; y < y1; ++y) {
                    const int sy = std::clamp(y + dy, 0, p.h - 1);
                    for (int x = 0; x < p.w; ++x) {
                        const int sx = std::clamp(x + dx, 0, p.w - 1);
                        const std::size_t i = static_cast<std::size_t>(y) * p.w + x;
                        const std::size_t j = static_cast<std::size_t>(sy) * p.w + sx;
                        float s = 0.0f;
                        for (std::size_t c = 0; c < canais; ++c) {
                            const float d = p.guia[c][i] - p.guia[c][j];
                            s += d * d;
                        }
                        d2[i] = s / static_cast<float>(canais);
                    }
                }
            });
            const std::vector<float> pedaco = caixa(d2, p.w, p.h, pr);
            parallel_for(0, p.h, [&](int y0, int y1) {
                for (int y = y0; y < y1; ++y) {
                    const int sy = std::clamp(y + dy, 0, p.h - 1);
                    for (int x = 0; x < p.w; ++x) {
                        const int sx = std::clamp(x + dx, 0, p.w - 1);
                        const std::size_t i = static_cast<std::size_t>(y) * p.w + x;
                        const std::size_t j = static_cast<std::size_t>(sy) * p.w + sx;
                        const float peso = std::exp(-pedaco[i] * inv_h2);
                        peso_total[i] += peso;
                        peso_max[i] = std::max(peso_max[i], peso);
                        for (std::size_t c = 0; c < canais; ++c) soma[c][i] += peso * p.valor[c][j];
                    }
                }
            });
        }
    }

    std::vector<std::vector<float>> out(canais, std::vector<float>(n));
    for (std::size_t i = 0; i < n; ++i) {
        const double pc = peso_max[i] > 0.0f ? peso_max[i] : 1.0f;
        const double total = peso_total[i] + pc;
        for (std::size_t c = 0; c < canais; ++c) {
            out[c][i] = static_cast<float>((soma[c][i] + pc * p.valor[c][i]) / total);
        }
    }
    return out;
}

std::vector<float> guiado(const std::vector<float>& guia, const std::vector<float>& entrada, int w,
                          int h, int r, float eps) {
    const std::size_t n = guia.size();
    std::vector<float> ii(n);
    std::vector<float> ip(n);
    for (std::size_t i = 0; i < n; ++i) {
        ii[i] = guia[i] * guia[i];
        ip[i] = guia[i] * entrada[i];
    }
    const std::vector<float> mi = caixa(guia, w, h, r);
    const std::vector<float> mp = caixa(entrada, w, h, r);
    const std::vector<float> mii = caixa(ii, w, h, r);
    const std::vector<float> mip = caixa(ip, w, h, r);
    std::vector<float> a(n);
    std::vector<float> b(n);
    for (std::size_t i = 0; i < n; ++i) {
        const float var = mii[i] - mi[i] * mi[i];
        const float cov = mip[i] - mi[i] * mp[i];
        a[i] = cov / (var + eps);
        b[i] = mp[i] - a[i] * mi[i];
    }
    const std::vector<float> ma = caixa(a, w, h, r);
    const std::vector<float> mb = caixa(b, w, h, r);
    std::vector<float> q(n);
    for (std::size_t i = 0; i < n; ++i) q[i] = ma[i] * guia[i] + mb[i];
    return q;
}

}  // namespace

Map<float> bilateral(MapView<float> image, float sigma_s, float sigma_r) {
    const Planos p = de_mapa(image);
    return para_mapa(bilateral_planos(p, sigma_s, sigma_r)[0], p.w, p.h);
}

Image bilateral(ImageView image, float sigma_s, float sigma_r) {
    return para_imagem(bilateral_planos(de_imagem(image), sigma_s, sigma_r), image);
}

Map<float> nonlocal_means(MapView<float> image, float h, int patch_radius, int search_radius) {
    const Planos p = de_mapa(image);
    return para_mapa(nlm_planos(p, h, patch_radius, search_radius)[0], p.w, p.h);
}

Image nonlocal_means(ImageView image, float h, int patch_radius, int search_radius) {
    return para_imagem(nlm_planos(de_imagem(image), h, patch_radius, search_radius), image);
}

Map<float> guided_filter(MapView<float> image, int radius, float eps) {
    const Planos p = de_mapa(image);
    return para_mapa(guiado(p.valor[0], p.valor[0], p.w, p.h, radius, eps), p.w, p.h);
}

Image guided_filter(ImageView image, int radius, float eps) {
    const Planos p = de_imagem(image);
    // Guia na luminância com gama, que é onde as bordas que o olho vê moram.
    std::vector<float> luz(p.valor[0].size());
    for (std::size_t i = 0; i < luz.size(); ++i) {
        luz[i] = 0.2126f * p.guia[0][i] + 0.7152f * p.guia[1][i] + 0.0722f * p.guia[2][i];
    }
    std::vector<std::vector<float>> out(3);
    for (int c = 0; c < 3; ++c) out[c] = guiado(luz, p.valor[c], p.w, p.h, radius, eps);
    return para_imagem(out, image);
}
