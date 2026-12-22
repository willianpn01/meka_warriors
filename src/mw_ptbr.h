/* Metal Warriors: textos em português, opcional. Sem o arquivo .mwpt (work/tools/ptbr.py), nada daqui roda. Com ele, o
 * idioma pode mudar com a partida aberta: em inglês os ganchos não trocam nada e a ROM em memória é a original, só com
 * bancos a mais depois do fim (o jogo nunca os lê).
 *
 * Os textos novos ficam nesses bancos; trocar o ponteiro na hora de desenhar basta, porque cada tela recebe um:
 * - cenas ($80:C532): o roteiro traz o texto embutido, mas o jogo o lê por um ponteiro à parte e pula o original sozinho;
 * - rádio ($80:E995) e opções ($80:EA5B): endereço em A, banco em Y;
 * - seleção do versus ($80:CCF2): endereço em A, lido sempre no banco 83, por isso as três leituras são desviadas.
 * Nas cenas e no versus o jogo guarda só 16 bits entre um quadro e outro. Os textos novos ocupam endereços em que o
 * banco original não tem texto, então o endereço diz de que banco ler. Nada fica guardado aqui: um estado salvo no meio
 * de uma fala continua certo, mesmo aberto no outro idioma.
 *
 * Letras acentuadas: nas cenas entram em tiles vazios da fonte, na cópia da ROM; nas outras telas, direto em posições
 * livres da VRAM quando o texto começa.
 *
 * Desenhos (work/tools/ptbr_desenhos.py): os títulos feitos de sprites têm quadros novos, também nos bancos extras; o
 * ponteiro é trocado na hora de desenhar e o do objeto fica o original. As peças novas usam índices de $D00 em diante, que
 * no jogo cairiam em dados de som, e o envio à VRAM as busca nos bancos extras. Os do fundo são remendos na ROM. */
#include "snes/interp_bridge.h"
#include "snes/ppu.h"
#include "common_rtl.h"
#include "cpu_state.h"
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern uint8 g_ram[0x20000];
extern Ppu *g_ppu;
enum { kPtRadio = 1, kPtOpcoes, kPtVersus };
typedef struct { uint32_t orig, novo, lo, hi; } MwPtJanela;             /* bancos e faixa de endereços */
typedef struct { uint32_t pos, novo; } MwPtTroca;                       /* posição na ROM -> endereço novo */
typedef struct { uint32_t tela, addr, n; uint8_t dado[32]; } MwPtTile;  /* letra na VRAM, endereço em palavras */
typedef struct { uint32_t pos, n; uint8_t *novo, *orig; } MwPtRemendo;  /* trecho da ROM que muda com o idioma */
static MwPtJanela *s_pt_jan;
static MwPtTroca *s_pt_tro;
static MwPtTile *s_pt_til;
static MwPtRemendo *s_pt_rem;
static MwPtTroca *s_pt_qua;                                             /* quadro de sprite -> banco e endereço novos */
static uint32_t s_pt_njan, s_pt_ntro, s_pt_ntil, s_pt_nrem, s_pt_nqua, s_pt_pecas;
static bool s_pt_on;

static uint32_t mw_pt_w(uint32_t a) { return g_ram[a & 0xffff] | (uint32_t)g_ram[(a + 1) & 0xffff] << 8; }
static void mw_pt_s(uint32_t a, uint32_t v) { g_ram[a & 0xffff] = (uint8_t)v; g_ram[(a + 1) & 0xffff] = (uint8_t)(v >> 8); }
static const MwPtJanela *mw_pt_janela(uint32_t banco) {
    for (uint32_t i = 0; i < s_pt_njan; i++) if (s_pt_jan[i].orig == (banco & 0x7f)) return &s_pt_jan[i];
    return NULL;
}
static bool mw_pt_troca(uint32_t *a, uint32_t *b) {
    const uint32_t pos = (*b & 0x7f) << 15 | (*a & 0x7fff);
    if (!s_pt_on || *a < 0x8000) return false;
    for (uint32_t i = 0; i < s_pt_ntro; i++)
        if (s_pt_tro[i].pos == pos) { *a = s_pt_tro[i].novo; *b = mw_pt_janela(*b)->novo; return true; }
    return false;
}
static void mw_pt_letras(uint32_t tela) {
    if (!s_pt_on) return;
    for (uint32_t i = 0; i < s_pt_ntil; i++)
        if (s_pt_til[i].tela == tela)
            for (uint32_t k = 0; k < s_pt_til[i].n / 2; k++)
                g_ppu->vram[(s_pt_til[i].addr + k) & 0x7fff] = (uint16_t)(s_pt_til[i].dado[2 * k] | s_pt_til[i].dado[2 * k + 1] << 8);
    g_ppu->vramWriteCount++;
}
/* ---- cenas: $2A/$2C ---- */
enum { kPtFonte = 0xd798e, kPtTileA = 'A' - 0x1c };  /* fonte 2bpp na ROM; nas cenas, tile = código - $1C */
/* A cena carrega a fonte uma vez, no começo. Se o idioma mudou depois disso (menu, ou estado salvo em inglês), as letras
 * acentuadas não estão na VRAM: acha a fonte pelo A e pelo B (pode haver mais de uma cópia) e preenche os
 * tiles que ainda estão vazios. */
static void mw_pt_cena_fonte(void) {
    static const uint8_t zero[16];
    uint8_t ab[32];
    uint8_t *v = (uint8_t *)g_ppu->vram;
    for (uint32_t i = 0; i < 32; i++) ab[i] = *RomPtr((0x80u | kPtFonte >> 15) << 16 | 0x8000 | ((kPtFonte + kPtTileA * 16 + i) & 0x7fff));
    for (uint32_t t = kPtTileA; t < 0x1000 - 1; t++) {
        if (memcmp(v + t * 16, ab, 32)) continue;
        for (uint32_t i = 0; i < s_pt_nrem; i++) {
            const uint32_t d = t - kPtTileA + (s_pt_rem[i].pos - kPtFonte) / 16;
            if (s_pt_rem[i].n != 16 || s_pt_rem[i].pos < kPtFonte || s_pt_rem[i].pos >= kPtFonte + 0x1000 || d >= 0x1000) continue;
            if (!memcmp(v + d * 16, zero, 16)) { memcpy(v + d * 16, s_pt_rem[i].novo, 16); g_ppu->vramWriteCount++; }
        }
    }
}
static void mw_pt_cena(CpuState *cpu, uint32_t pc24) {  /* começo de cada linha; só a primeira do bloco está na tabela */
    (void)pc24;
    uint32_t a = mw_pt_w(cpu->D + 0x2au), b = mw_pt_w(cpu->D + 0x2cu) & 0xff;
    if (mw_pt_troca(&a, &b)) { mw_pt_cena_fonte(); mw_pt_s(cpu->D + 0x2au, a); mw_pt_s(cpu->D + 0x2cu, b); }
}
static void mw_pt_cena_banco(CpuState *cpu, uint32_t pc24) {  /* STA $2C com A = banco do roteiro, ao retomar a fala */
    (void)pc24;
    const MwPtJanela *j = mw_pt_janela(cpu->A);
    const uint32_t a = mw_pt_w(cpu->D + 0x2au);
    if (j && (cpu->A & 0xff) != 0x7e && a >= j->lo && a < j->hi) cpu->A = (uint16_t)j->novo;
}
/* ---- rádio e opções ---- */
static void mw_pt_longo(CpuState *cpu, uint32_t pc24) {
    uint32_t a = cpu->A, b = cpu->Y & 0xffu;
    if ((pc24 & 0xffff) == 0xe995) mw_pt_letras(kPtRadio);
    else if (mw_pt_w(0x1f48) == 0x180) mw_pt_letras(kPtOpcoes);  /* base da fonte das opções */
    if (mw_pt_troca(&a, &b)) { cpu->A = (uint16_t)a; cpu->Y = (uint16_t)b; }
}
/* O jogo faz código - $41 antes de juntar a paleta ($3C). Nas letras novas abaixo de $41 a conta fica negativa e apaga a
 * paleta; aqui ela é recomposta antes da soma com a base (ADC $1F48, carry limpo). O espaço ($20) fica como no original. */
static void mw_pt_radio_cor(CpuState *cpu, uint32_t pc24) {
    (void)pc24;
    const uint32_t base = mw_pt_w(0x1f48);
    if (!s_pt_on || cpu->A < 0x8000 || cpu->A == (uint16_t)(0x20 - 0x41)) return;
    cpu->A = (uint16_t)((((cpu->A + base) & 0x3ff) | mw_pt_w(cpu->D + 0x3cu) | 0x2000) - base);
}
/* ---- versus ---- */
static void mw_pt_versus(CpuState *cpu, uint32_t pc24) {
    (void)pc24;
    uint32_t a = cpu->A, b = 0x83;
    mw_pt_letras(kPtVersus);
    if (mw_pt_troca(&a, &b)) cpu->A = (uint16_t)a;
}
static void mw_pt_versus_le(CpuState *cpu, uint32_t pc24) {  /* LDA ($44); a instrução seguinte refaz N e Z */
    const MwPtJanela *j = mw_pt_janela(0x83);
    const uint32_t a = mw_pt_w(cpu->D + 0x44u);
    if (!j || a < j->lo || a >= j->hi) return;
    const uint8_t *t = RomPtr(j->novo << 16 | a);
    cpu->A = (uint16_t)(t[0] | t[1] << 8);
    interp_bridge_pre_opcode_redirect(pc24 + 2);
}
/* ---- desenhos ---- */
static void mw_pt_quadro(CpuState *cpu, uint32_t pc24) {  /* RTS, com $82/$84 já conferidos: quadro do objeto da vez */
    (void)cpu; (void)pc24;
    const uint32_t a = mw_pt_w(0x82), b = g_ram[0x84];
    if (!s_pt_on || a < 0x8000 || (b & 0x7e) != 0x30) return;  /* os quadros trocados estão nos bancos B0 e B1 */
    const uint32_t pos = (b & 0x7f) << 15 | (a & 0x7fff);
    for (uint32_t i = 0; i < s_pt_nqua; i++)
        if (s_pt_qua[i].pos == pos) { mw_pt_s(0x82, s_pt_qua[i].novo); g_ram[0x84] = (uint8_t)(s_pt_qua[i].novo >> 16); return; }
}
static void mw_pt_peca(CpuState *cpu, uint32_t pc24) {  /* STA $1754,Y: A = banco da peça que vai para a VRAM */
    (void)pc24;
    const uint32_t b = cpu->A & 0xffu;
    if (b >= 0xad && b < 0xb0) cpu->A = (uint16_t)((cpu->A & 0xff00) | (s_pt_pecas + b - 0xad));
}
static const struct { uint32_t pc; InterpPreOpcodeHook fn; } kPtGanchos[] = {
    {0x80c532, mw_pt_cena}, {0x80c4c4, mw_pt_cena_banco}, {0x80c507, mw_pt_cena_banco}, {0x80e995, mw_pt_longo},
    {0x80ea25, mw_pt_radio_cor}, {0x80ea5b, mw_pt_longo}, {0x80ccf2, mw_pt_versus}, {0x80cd05, mw_pt_versus_le}, {0x80cd1f, mw_pt_versus_le},
    {0x80cd3f, mw_pt_versus_le},
    {0x808772, mw_pt_quadro}, {0x808870, mw_pt_quadro}, {0x808b9f, mw_pt_peca}};

static bool mw_pt_tem(void) { return s_pt_nrem != 0; }
/* Só entre quadros. O texto que já está na tela fica como está; o próximo sai no idioma novo. */
static void mw_pt_idioma(bool portugues) {
    if (!mw_pt_tem() || portugues == s_pt_on) return;
    s_pt_on = portugues;
    for (uint32_t i = 0; i < s_pt_nrem; i++) {
        const uint32_t p = s_pt_rem[i].pos;
        memcpy(RomPtr((0x80 | p >> 15) << 16 | 0x8000 | (p & 0x7fff)), portugues ? s_pt_rem[i].novo : s_pt_rem[i].orig, s_pt_rem[i].n);
    }
}
/* Devolve 0 se o arquivo não serve; a ROM recebida continua como estava. */
static int mw_pt_carrega(uint8_t **rom, size_t *size, const char *arq) {
    uint32_t h[7], par[2];
    char id[8];
    FILE *f = fopen(arq, "rb");
    uint8_t *r = NULL;
    const size_t base = *size;
    if (!f) return 0;
    if (fread(id, 1, 8, f) != 8 || memcmp(id, "MWPT0003", 8) || fread(h, 4, 7, f) != 7) goto erro;
    if (h[0] < base || h[0] > 0x400000 || h[1] > 16 || h[2] > 4096 || h[3] > 256 || h[4] > 4096 || h[5] > 256) goto erro;
    s_pt_jan = calloc(h[1] + 1, sizeof *s_pt_jan); s_pt_tro = calloc(h[2] + 1, sizeof *s_pt_tro);
    s_pt_til = calloc(h[3] + 1, sizeof *s_pt_til); s_pt_rem = calloc(h[4] + 1, sizeof *s_pt_rem);
    s_pt_qua = calloc(h[5] + 1, sizeof *s_pt_qua);
    r = calloc(1, h[0]);
    if (!r || !s_pt_jan || !s_pt_tro || !s_pt_til || !s_pt_rem || !s_pt_qua) goto erro;
    memcpy(r, *rom, base);
    if (fread(s_pt_jan, sizeof *s_pt_jan, h[1], f) != h[1] || fread(s_pt_tro, sizeof *s_pt_tro, h[2], f) != h[2] ||
        fread(s_pt_til, sizeof *s_pt_til, h[3], f) != h[3] ||
        fread(s_pt_qua, sizeof *s_pt_qua, h[5], f) != h[5]) goto erro;
    s_pt_njan = h[1]; s_pt_ntro = h[2]; s_pt_ntil = h[3]; s_pt_nqua = h[5]; s_pt_pecas = h[6];
    for (uint32_t i = 0; i < h[2]; i++) if (!mw_pt_janela(s_pt_tro[i].pos >> 15)) goto erro;
    for (uint32_t i = 0; i < h[3]; i++) if (s_pt_til[i].n > 32) goto erro;
    for (uint32_t i = 0; i < h[4]; i++) {
        if (fread(par, 4, 2, f) != 2 || par[0] > h[0] || par[1] > h[0] - par[0]) goto erro;
        if (par[0] >= base) {  /* bancos novos: sempre presentes */
            if (fread(r + par[0], 1, par[1], f) != par[1]) goto erro;
            continue;
        }
        MwPtRemendo *m = &s_pt_rem[s_pt_nrem];
        if (par[1] > 0x8000 - (par[0] & 0x7fff) || par[1] > base - par[0]) goto erro;
        *m = (MwPtRemendo){par[0], par[1], malloc(par[1] + 1u), malloc(par[1] + 1u)};
        if (!m->novo || !m->orig || fread(m->novo, 1, par[1], f) != par[1]) goto erro;
        memcpy(m->orig, r + par[0], par[1]);
        s_pt_nrem++;
    }
    for (size_t i = 0; i < sizeof kPtGanchos / sizeof *kPtGanchos; i++)
        if (!interp_bridge_add_pre_opcode_hook(kPtGanchos[i].pc, kPtGanchos[i].fn)) goto erro;
    fclose(f);
    free(*rom);
    *rom = r; *size = h[0];
    return 1;
erro:
    fclose(f); free(r);
    for (size_t i = 0; i < sizeof kPtGanchos / sizeof *kPtGanchos; i++)
        interp_bridge_remove_pre_opcode_hook(kPtGanchos[i].pc, kPtGanchos[i].fn);
    s_pt_njan = s_pt_ntro = s_pt_ntil = s_pt_nrem = s_pt_nqua = 0;
    return 0;
}
