/* Textos do menu em português. Ocupa o lugar de recomp-ui/src/common/launcher_i18n.cpp (ver CMakeLists.txt), que só
 * troca de idioma ao compilar. O que não está na tabela aparece em inglês; MW_MENU_FALTA=1 lista no terminal. */
#include "launcher_i18n.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <unordered_map>

extern "C" {
extern const char *const kMwIdiomas[2];
int mw_menu_portugues;
}

static const std::unordered_map<std::string, const char *> &tabela() {
    static const std::unordered_map<std::string, const char *> t = {
#include "mw_menu_ptbr.inc"
    };
    return t;
}

const char *launcher_i18n_language(void) { return mw_menu_portugues ? "pt-BR" : "en"; }

const char *launcher_i18n_text(const char *en) {
    if (!en) return "";
    /* A linha "Language" desenha por aqui o idioma escolhido, a cada quadro: é assim que o menu muda na hora. */
    for (int i = 0; i < 2; i++) if (en == kMwIdiomas[i]) { mw_menu_portugues = i; return en; }
    if (!mw_menu_portugues) return en;
    const auto i = tabela().find(en);
    if (i != tabela().end()) return i->second;
    static const bool falta = std::getenv("MW_MENU_FALTA") != nullptr;
    if (falta) {
        static std::set<std::string> vistos;
        if (vistos.insert(en).second) std::fprintf(stderr, "FALTA|%s\n", en);
    }
    return en;
}
