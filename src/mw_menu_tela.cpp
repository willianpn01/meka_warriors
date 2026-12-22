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
namespace ImGui {
#define MW_FORMATO(nome) \
    template <class... A> inline void mw_##nome(const char *f, A... a) { nome(mwpt::t(f), mwpt::t(a)...); }
MW_FORMATO(Text) MW_FORMATO(TextWrapped) MW_FORMATO(TextDisabled) MW_FORMATO(SetTooltip) MW_FORMATO(SetItemTooltip)
template <class... A> inline void mw_TextColored(const ImVec4 &c, const char *f, A... a) { TextColored(c, mwpt::t(f), mwpt::t(a)...); }
inline void mw_TextUnformatted(const char *s, const char *fim = nullptr) { TextUnformatted(fim ? s : mwpt::t(s), fim); }
#define MW_ROTULO(nome) \
    template <class... A> inline auto mw_##nome(const char *s, A &&...a) { return nome(mwpt::t(s), std::forward<A>(a)...); }
MW_ROTULO(Button) MW_ROTULO(SmallButton) MW_ROTULO(Checkbox) MW_ROTULO(RadioButton) MW_ROTULO(Selectable) MW_ROTULO(MenuItem)
MW_ROTULO(CalcTextSize)
inline bool mw_InputTextWithHint(const char *id, const char *dica, char *b, size_t n, ImGuiInputTextFlags f = 0,
                                 ImGuiInputTextCallback c = nullptr, void *u = nullptr) {
    return InputTextWithHint(id, mwpt::t(dica), b, n, f, c, u);
}
}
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
