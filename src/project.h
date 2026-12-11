#pragma once

#include <string>

#include "chain.h"
#include "value.h"

struct App;

// O projeto abre mesmo sem a imagem: a cadeia é o trabalho, o arquivo de
// entrada é só onde ela estava apontando. Quem chamou decide o que fazer com
// o caminho que faltou.
struct ProjectLoad {
    bool ok = false;
    std::string error;
    bool missing_image = false;
    std::string wanted_image;
};

// O projeto como texto, que é o que save_project grava. Serve também pra saber
// se tem coisa não salva: comparar com o texto do disco não deixa campo de
// fora, e ninguém precisa lembrar de marcar sujo quando acrescenta parâmetro.
std::string project_text(const App& app);

// Só a cadeia e o cabeçalho, sem tocar em App nem em textura: é o que a linha
// de comando do bench usa, sem janela nem contexto de OpenGL.
struct ProjectChain {
    Chain chain;
    std::string image;
    int viewed = 0;
    int pinned = -1;
    bool compact = true;
    Colormap colormap = Colormap::Gray;
};
bool read_project_chain(const std::string& file, ProjectChain* out, std::string* error);
// O mesmo a partir do texto; `file` só aparece nas mensagens de erro.
bool read_project_text(const std::string& text, const std::string& file, ProjectChain* out,
                       std::string* error);

bool save_project(const App& app, const std::string& file, std::string* error);
ProjectLoad load_project(App& app, const std::string& file);

// Sufixo do arquivo de projeto, num lugar só.
inline const char* project_suffix() { return ".aresta"; }
