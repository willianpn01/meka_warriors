/* Compila a tela do menu do recomp-ui com os textos passando pela tradução. Metade deles vai direto ao ImGui, sem
 * launcher_i18n_text; aqui as funções que recebem texto ganham uma versão que traduz o rótulo, o formato e os argumentos.
 * Em inglês (ou sem tradução para o texto) o ponteiro segue o mesmo. Formatos na tabela mantêm os mesmos %s e %d. */
#include "imgui.h"
#include "launcher_i18n.h"
#include "common/launcher_model.h"
#include <utility>

/* Seletor de idioma na primeira tela do menu, embaixo de Opções e Mods. É a mesma escolha da linha Language das opções.
 * Fica antes das trocas de texto abaixo: os nomes dos idiomas não se traduzem. */
extern "C" int mw_menu_portugues;
static void mw_seletor_idioma(LauncherModel *m, float px, const ImVec4 &destaque, const ImVec4 &texto) {
    if (m->num_languages != 2 || m->view != LNG_VIEW_DASHBOARD) return;
    static const char *const nomes[2] = {"English##mw_idioma", "Português##mw_idioma"};
    const ImVec2 volta = ImGui::GetCursorPos(), tam(110 * px, 34 * px);
    const float dir = ImGui::GetWindowContentRegionMax().x, y = ImGui::GetWindowContentRegionMin().y + 46 * px;
    for (int i = 0; i < 2; i++) {
        const bool atual = m->s.language_index == i;
        ImGui::SetCursorPos(ImVec2(dir - (2 - i) * tam.x - (1 - i) * 6 * px, y));
        ImGui::PushStyleColor(ImGuiCol_Text, texto);  /* a linha da versão deixa o texto cinza */
        if (atual) { ImGui::PushStyleColor(ImGuiCol_Button, destaque); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, destaque); }
        if (ImGui::Button(nomes[i], tam)) m->s.language_index = mw_menu_portugues = i;
        ImGui::PopStyleColor(atual ? 3 : 1);
    }
    ImGui::SetCursorPos(volta);
}

namespace mwpt {
inline const char *t(const char *s) { return s ? launcher_i18n_text(s) : s; }
inline const char *t(char *s) { return t((const char *)s); }
template <class T> inline T t(T v) { return v; }
}
#ifdef MW_NETPLAY
#include <cstdio>
#include <cstring>
extern "C" int mw_sala_conectado(void);
#endif
namespace ImGui {
#define MW_FORMATO(nome) \
    template <class... A> inline void mw_##nome(const char *f, A... a) { nome(mwpt::t(f), mwpt::t(a)...); }
MW_FORMATO(Text) MW_FORMATO(TextWrapped) MW_FORMATO(TextDisabled) MW_FORMATO(SetTooltip) MW_FORMATO(SetItemTooltip)
template <class... A> inline void mw_TextColored(const ImVec4 &c, const char *f, A... a) { TextColored(c, mwpt::t(f), mwpt::t(a)...); }
#ifdef MW_NETPLAY
/* O menu não apaga o "conectando" depois que conecta. */
inline void mw_TextColored(const ImVec4 &c, const char *f, char *a) {
    /* mw_snprintf já guardou o aviso traduzido */
    if (std::strcmp(a, mwpt::t("Connecting to lobby server…")) || !mw_sala_conectado()) TextColored(c, mwpt::t(f), mwpt::t(a));
}
#endif
inline void mw_TextUnformatted(const char *s, const char *fim = nullptr) { TextUnformatted(fim ? s : mwpt::t(s), fim); }
#define MW_ROTULO(nome) \
    template <class... A> inline auto mw_##nome(const char *s, A &&...a) { return nome(mwpt::t(s), std::forward<A>(a)...); }
MW_ROTULO(Button) MW_ROTULO(SmallButton) MW_ROTULO(Checkbox) MW_ROTULO(RadioButton) MW_ROTULO(Selectable) MW_ROTULO(MenuItem)
MW_ROTULO(CalcTextSize)
inline bool mw_InputTextWithHint(const char *id, const char *dica, char *b, size_t n, ImGuiInputTextFlags f = 0,
                                 ImGuiInputTextCallback c = nullptr, void *u = nullptr) {
    return InputTextWithHint(id, mwpt::t(dica), b, n, f, c, u);
}
#ifdef MW_NETPLAY
/* As telas de rede usam também campos, colunas e janelas com título. */
/* launcher_model.c enche o nome sugerido da sala antes de passar por aqui. */
inline bool mw_InputText(const char *id, char *b, size_t n, ImGuiInputTextFlags fl = 0,
                         ImGuiInputTextCallback c = nullptr, void *u = nullptr) {
    /* O endereço se troca em servidor.txt (mw_sala.c); o campo do menu só mostra. */
    if (!strcmp(id, "##lobby_server_url")) fl |= ImGuiInputTextFlags_ReadOnly;
    const size_t f = strlen(b), s = strlen("'s Lobby");
    if (mw_menu_portugues && !strcmp(id, "##host_lobby_name") && f > s && !strcmp(b + f - s, "'s Lobby")) {
        char nome[96];
        snprintf(nome, sizeof nome, "%.*s", (int)(f - s), b);
        snprintf(b, n, "Sala de %s", nome);
    }
    return InputText(mwpt::t(id), b, n, fl, c, u);
}
MW_ROTULO(TableSetupColumn) MW_ROTULO(BeginPopupModal) MW_ROTULO(OpenPopup) MW_ROTULO(BeginTabItem)
MW_ROTULO(BeginCombo)
#endif
}
#ifdef MW_NETPLAY
#include <cstdio>
#include <cstring>
/* Só as marcas "  [...]" da lista de salas e os códigos de erro comuns: os outros argumentos podem ser nome ou senha do jogador. */
inline const char *mw_marca(const char *s) {
    return s && (!std::strncmp(s, "  [", 3) || !std::strcmp(s, "bad_password") || !std::strcmp(s, "lobby_full")) ? mwpt::t(s) : s;
}
inline const char *mw_marca(char *s) { return mw_marca((const char *)s); }
template <class T> inline T mw_marca(T v) { return v; }
/* Nome sugerido da sala e avisos de erro são montados com snprintf; só formatos que são frase passam pela tabela. */
template <class... A> inline int mw_snprintf(char *b, size_t n, const char *f, A... a) {
    return snprintf(b, n, std::strchr(f, ' ') ? mwpt::t(f) : f, mw_marca(a)...);
}
namespace std { using ::mw_snprintf; }
#define snprintf mw_snprintf
#define InputText mw_InputText
#define TableSetupColumn mw_TableSetupColumn
#define BeginPopupModal mw_BeginPopupModal
#define OpenPopup mw_OpenPopup
#define BeginTabItem mw_BeginTabItem
#define BeginCombo mw_BeginCombo
#endif
#define Text mw_Text
#define TextWrapped mw_TextWrapped
#define TextDisabled mw_TextDisabled
#define TextColored mw_TextColored
#define TextUnformatted mw_TextUnformatted
#define SetTooltip mw_SetTooltip
#define SetItemTooltip mw_SetItemTooltip
#define Button mw_Button
#define SmallButton mw_SmallButton
#define Checkbox mw_Checkbox
#define RadioButton mw_RadioButton
#define Selectable mw_Selectable
#define MenuItem mw_MenuItem
#define CalcTextSize mw_CalcTextSize
#define InputTextWithHint mw_InputTextWithHint
/* O cabeçalho do menu escreve a versão uma vez, com o modelo e o tema à mão: o seletor entra junto. */
#include "common/backends/imgui/launcher_mod_integer.h"
#include "common/backends/imgui/launcher_mod_text.h"
#define rui_game_version_text() (mw_seletor_idioma(m, px(1.0f), col(th.accent), col(th.accent_text)), rui_game_version_text())
#include "common/backends/imgui/launcher_imgui.cpp"
