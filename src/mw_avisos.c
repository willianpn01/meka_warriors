/* Ver mw_avisos.h. Em inglês os textos passam iguais. */
#include <stdio.h>
#include <string.h>
#include "snes_overlay_draw.h"
#include "snes_osd.h"

int mw_avisos_portugues;  /* main.c atualiza a cada quadro */

/* '#' casa com um algarismo e o devolve na mesma ordem. A fonte só tem maiúsculas; os acentos são desenhados abaixo. */
static const char *const kTextos[][2] = {
    {"SAVE STATES", "ESTADOS SALVOS"}, {"SELECT+R MENU", "SELECT+R: MENU"},
    {"SLOT ##", "ESTADO ##"}, {"QUICK", "RÁPIDO"}, {"NEW SLOT", "VAZIO"}, {"NEW", "NOVO"}, {"SAVED", "SALVO"},
    {"SELECT", "ESCOLHER"}, {"LOAD", "CARREGAR"}, {"SAVE", "SALVAR"}, {"BACK", "VOLTAR"}, {"REWIND", "REBOBINAR"},
    {"UP DOWN SLOT", "SETAS: MUDAR ESTADO"},
    {"KEYS: ARROWS SLOT  X LOAD  S SAVE  ESC BACK  Q QUICK", "TECLAS: X CARREGAR  S SALVAR  ESC VOLTAR  Q RÁPIDO"},
    {"SAVED SLOT ##", "ESTADO ## SALVO"}, {"QUICK STATE SAVED", "ESTADO RÁPIDO SALVO"},
    {"SLOT ## IS EMPTY", "ESTADO ## VAZIO"}, {"QUICK SLOT IS EMPTY", "ESTADO RÁPIDO VAZIO"},
    {"SAVE FAILED: SLOT ##", "FALHA AO SALVAR: ESTADO ##"}, {"QUICK SAVE FAILED", "FALHA AO SALVAR ESTADO RÁPIDO"},
    {"LOAD FAILED: SLOT ##", "FALHA AO CARREGAR: ESTADO ##"}, {"QUICK LOAD FAILED", "FALHA AO CARREGAR ESTADO RÁPIDO"},
};

static int digito(char c) { return c >= '0' && c <= '9'; }

static int casa(const char *molde, const char *s, char *alg)
{
    for (; *molde && *s; molde++, s++) {
        if (*molde == '#' ? !digito(*s) : *molde != *s) return 0;
        if (*molde == '#') *alg++ = *s;
    }
    return !*molde && !*s;
}

static const char *traduz(const char *s, char *buf, size_t tam)
{
    char alg[16];
    size_t n = 0;
    if (casa("####-##-## ##:##", s, alg)) {
        snprintf(buf, tam, "%.2s/%.2s/%.4s %.2s:%.2s", alg + 6, alg + 4, alg, alg + 8, alg + 10);
        return buf;
    }
    for (size_t i = 0; i < sizeof kTextos / sizeof *kTextos; i++) {
        const char *a = alg;
        if (!casa(kTextos[i][0], s, alg)) continue;
        for (const char *p = kTextos[i][1]; *p && n + 1 < tam; p++) buf[n++] = *p == '#' ? *a++ : *p;
        buf[n] = 0;
        return buf;
    }
    return s;
}

void mw_avisos_texto(uint32_t *dst, int largura, int altura, int x, int y, const char *s, uint32_t cor, int escala)
{
    char buf[96];
    if (s && mw_avisos_portugues) s = traduz(s, buf, sizeof buf);
    if (!s) return;
    for (; *s; s++, x += 8 * escala) {
        const int agudo_a = !strncmp(s, "Á", 2);
        snes_ovl_draw_char(dst, largura, altura, x, y, agudo_a ? 'A' : *s, cor, escala);
        if (!agudo_a) continue;
        snes_ovl_fill_rect(dst, largura, altura, x + 3 * escala, y - 2 * escala, 2 * escala, escala, cor);
        snes_ovl_fill_rect(dst, largura, altura, x + 4 * escala, y - 3 * escala, 2 * escala, escala, cor);
        s++;
    }
}

void mw_avisos_push(const char *msg, int ms)
{
    static const char *const t[][2] = {
        {"Quick state saved", "Estado salvo"}, {"Quick state loaded", "Estado carregado"}, {"Quick slot is empty", "Nenhum estado salvo"},
    };
    if (mw_avisos_portugues)
        for (int i = 0; i < 3; i++) if (!strcmp(msg, t[i][0])) msg = t[i][1];
    snes_osd_push(msg, ms);
}

void mw_avisos_vaga(int vaga, int qual)
{
    static const char *const t[3] = {"Estado %d salvo", "Estado %d carregado", "Estado %d vazio"};
    char b[40];
    if (!mw_avisos_portugues) {
        if (qual == 0) snes_osd_push_slot_saved(vaga);
        else if (qual == 1) snes_osd_push_slot_loaded(vaga);
        else snes_osd_push_slot_empty(vaga);
        return;
    }
    snprintf(b, sizeof b, t[qual], vaga + 1);  /* o menu numera a partir de 1 */
    snes_osd_push(b, 0);
}
