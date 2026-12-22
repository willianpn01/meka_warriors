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
#ifdef MW_NETPLAY
int mw_menu_convidado;  /* mw_sala.c: servidor próprio, sem login */
#endif
}

static const std::unordered_map<std::string, const char *> &tabela() {
    static const std::unordered_map<std::string, const char *> t = {
#include "mw_menu_ptbr.inc"
#ifdef MW_NETPLAY
#include "mw_menu_rede.inc"
#endif
    };
    return t;
}

const char *launcher_i18n_language(void) { return mw_menu_portugues ? "pt-BR" : "en"; }

const char *launcher_i18n_text(const char *en) {
    if (!en) return "";
    /* A linha "Language" desenha por aqui o idioma escolhido, a cada quadro: é assim que o menu muda na hora. */
    for (int i = 0; i < 2; i++) if (en == kMwIdiomas[i]) { mw_menu_portugues = i; return en; }
#ifdef MW_NETPLAY
    /* Textos que mudam conforme o servidor e a recusa de versão, que o inglês também precisa explicar. */
    if (mw_menu_convidado) {
        if (!std::strcmp(en, "Signed in as")) return mw_menu_portugues ? "Jogando como convidado:" : "Playing as a guest:";
        if (!std::strcmp(en, "Online play requires Discord sign-in. Sign-in is currently unavailable."))
            return mw_menu_portugues ? "Salas num servidor próprio, sem login." : "Rooms on your own server, no sign-in.";
    }
    if (!mw_menu_portugues && !std::strcmp(en, "Game version does not match the lobby."))
        return "This room uses another game version or another ptbr.mwpt file.";
#endif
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
