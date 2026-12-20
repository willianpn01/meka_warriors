/* Metal Warriors: textos em português, opcional. Desligado, nada daqui roda: a ROM em memória e o jogo são os originais.
 * O arquivo .mwpt (work/tools/ptbr.py) traz as letras acentuadas e os textos. Só a cópia da ROM em memória muda: as
 * letras entram em tiles vazios da fonte e os textos em bancos novos depois do fim da ROM.
 * Cenas: o roteiro traz o texto embutido e o jogo o lê por um ponteiro à parte ($2A/$2C), enquanto o roteiro pula o
 * original sozinho. Trocar o ponteiro no começo do bloco basta. Entre quadros o jogo guarda só 16 bits e refaz o
 * banco; por isso os textos novos ocupam endereços em que o banco original não tem texto. Nada fica guardado aqui:
 * um estado salvo no meio da fala continua certo, desde que aberto com a mesma tradução. */
#include "snes/interp_bridge.h"
#include "cpu_state.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern uint8 g_ram[0x20000];
typedef struct { uint32_t orig, novo, lo, hi; } MwPtJanela;  /* bancos e faixa de endereços */
typedef struct { uint32_t pos, novo; } MwPtTroca;            /* posição na ROM -> endereço novo */
static MwPtJanela *s_pt_jan;
static MwPtTroca *s_pt_tro;
static uint32_t s_pt_njan, s_pt_ntro;

static uint32_t mw_pt_w(uint32_t a) { return g_ram[a & 0xffff] | (uint32_t)g_ram[(a + 1) & 0xffff] << 8; }
static void mw_pt_s(uint32_t a, uint32_t v) { g_ram[a & 0xffff] = (uint8_t)v; g_ram[(a + 1) & 0xffff] = (uint8_t)(v >> 8); }
static const MwPtJanela *mw_pt_janela(uint32_t banco) {
    for (uint32_t i = 0; i < s_pt_njan; i++) if (s_pt_jan[i].orig == (banco & 0x7f)) return &s_pt_jan[i];
    return NULL;
}
/* $80:C532, começo de cada linha: só a primeira linha do bloco original está na tabela. */
static void mw_pt_bloco(CpuState *cpu, uint32_t pc24) {
    (void)pc24;
    const uint32_t a = mw_pt_w(cpu->D + 0x2au), b = mw_pt_w(cpu->D + 0x2cu) & 0xff, pos = (b & 0x7f) << 15 | (a & 0x7fff);
    if (a < 0x8000) return;
    for (uint32_t i = 0; i < s_pt_ntro; i++)
        if (s_pt_tro[i].pos == pos) {
            mw_pt_s(cpu->D + 0x2au, s_pt_tro[i].novo);
            mw_pt_s(cpu->D + 0x2cu, mw_pt_janela(b)->novo);
            return;
        }
}
/* $80:C4C4 e $80:C507, STA $2C com A = banco do roteiro: o jogo retoma o texto em outro quadro ou depois do nome. */
static void mw_pt_banco(CpuState *cpu, uint32_t pc24) {
    (void)pc24;
    const MwPtJanela *j = mw_pt_janela(cpu->A);
    const uint32_t a = mw_pt_w(cpu->D + 0x2au);
    if (j && (cpu->A & 0xff) != 0x7e && a >= j->lo && a < j->hi) cpu->A = (uint16_t)j->novo;
}
/* Devolve 0 se o arquivo não serve; a ROM recebida continua como estava. */
static int mw_pt_carrega(uint8_t **rom, size_t *size, const char *arq) {
    uint32_t h[4], par[2];
    char id[8];
    FILE *f = fopen(arq, "rb");
    uint8_t *r = NULL;
    if (!f) return 0;
    if (fread(id, 1, 8, f) != 8 || memcmp(id, "MWPT0001", 8) || fread(h, 4, 4, f) != 4) goto erro;
    if (h[0] < *size || h[0] > 0x400000 || h[1] > 16 || h[2] > 4096) goto erro;
    s_pt_jan = calloc(h[1] + 1, sizeof *s_pt_jan);
    s_pt_tro = calloc(h[2] + 1, sizeof *s_pt_tro);
    r = calloc(1, h[0]);
    if (!r || !s_pt_jan || !s_pt_tro) goto erro;
    memcpy(r, *rom, *size);
    if (fread(s_pt_jan, sizeof *s_pt_jan, h[1], f) != h[1] || fread(s_pt_tro, sizeof *s_pt_tro, h[2], f) != h[2]) goto erro;
    s_pt_njan = h[1]; s_pt_ntro = h[2];
    for (uint32_t i = 0; i < h[2]; i++) if (!mw_pt_janela(s_pt_tro[i].pos >> 15)) goto erro;
    for (uint32_t i = 0; i < h[3]; i++)
        if (fread(par, 4, 2, f) != 2 || par[0] > h[0] || par[1] > h[0] - par[0] || fread(r + par[0], 1, par[1], f) != par[1]) goto erro;
    if (!interp_bridge_add_pre_opcode_hook(0x80c532, mw_pt_bloco) || !interp_bridge_add_pre_opcode_hook(0x80c4c4, mw_pt_banco) ||
        !interp_bridge_add_pre_opcode_hook(0x80c507, mw_pt_banco)) goto erro;
    fclose(f);
    free(*rom);
    *rom = r; *size = h[0];
    return 1;
erro:
    fclose(f); free(r);
    interp_bridge_remove_pre_opcode_hook(0x80c532, mw_pt_bloco);
    interp_bridge_remove_pre_opcode_hook(0x80c4c4, mw_pt_banco);
    interp_bridge_remove_pre_opcode_hook(0x80c507, mw_pt_banco);
    s_pt_njan = s_pt_ntro = 0;
    return 0;
}
