#pragma once

#include <vector>

#include "map.h"

struct MatchPeak {
    int x = 0;
    int y = 0;
    float score = 0.0f;
};

// Correlação cruzada normalizada do gabarito com cada janela da imagem, com o
// gabarito centrado no pixel (âncora no floor do meio, igual ao kernel). Vai
// de -1 a 1 e não liga pra brilho nem contraste da janela, que é o que a
// correlação crua erra: ela gosta de região clara, não de região parecida.
//
// Só existe onde o gabarito cabe inteiro; fora disso, e em janela de valor
// constante, onde o denominador some, sai 0.
Map<float> template_match(MapView<float> image, MapView<float> templ, bool* used_fft = nullptr);

// Os maiores picos, cada um apagando em volta uma área do tamanho do gabarito,
// pra que um objeto não apareça três vezes em pixels vizinhos.
std::vector<MatchPeak> match_peaks(MapView<float> response, int templ_w, int templ_h, int count);
