/* Metal Warriors: widescreen 16:9, opcional ([Graphics] Widescreen no config.ini; a linha de proporção no menu).
 * Desligado, nada daqui roda: sem ganchos, sem leitura do mapa, desenho direto do engine (ver game_rtl.c).
 * Só apresentação: lê a WRAM do jogo e configura a PPU do host; nunca escreve no estado do jogo.
 * - BG1: o jogo envia à VRAM apenas 17x15 tiles (16x16). O mapa completo da fase está em $7F, com um ponteiro por
 *   linha em $7E:42B3; as margens são lidas dele.
 * - BG2: segundo mapa, móvel (portas, cabos, plataformas), com origem no mundo em $1E3A/$1E3C. Ver mw_bg2_frame.
 * - BG3: fundo de 64x64 tiles já completo na VRAM. Duas exceções, tratadas em mw_line: a faixa do rádio e a
 *   tela de mapa.
 * - Sprites: o jogo descarta peças com X fora de -15..255. Ganchos só de leitura em cada teste de X anotam as peças
 *   descartadas que caem na margem; o host as desenha com os gráficos da ROM. Os tiros (8x8) têm rotina própria, que descarta
 *   fora de 0..255, e gráficos na VRAM. OAM, VRAM e lógica não mudam.
 * - Liga só se o mapa reproduz os tiles visíveis da VRAM; senão (menus, cenas, versus) mostra 4:3 centralizado. */
#include "snes/ppu.h"
#include "snes/ws_shadow.h"
#include "snes/interp_bridge.h"
#include "common_rtl.h"
#include "cpu_state.h"
#include <stdlib.h>
#include <string.h>

extern Ppu *g_ppu;
extern uint8 g_ram[0x20000];
enum { kMwCols = 17, kMwRows = 15, kMwNeed = 240 };  /* de 255 tiles */
enum { kMwSide = MW_WS_SIDE };
static uint32_t s_mw_pitch, s_mw_height;             /* em tiles */
static uint32_t s_mw_tx;                             /* coluna do mapa na coluna 0 da VRAM */

static uint16_t mw_w(uint32_t a) { return (uint16_t)(g_ram[a] | g_ram[a + 1] << 8); }
static uint16_t mw_tile(uint32_t tx, uint32_t ty) {
    uint32_t p = (uint32_t)mw_w(0x42b3 + 2 * ty) + 2 * tx;
    return p < 0xffff ? mw_w(0x10000 + p) : 0;
}
static WsShadowSource mw_bg1(void *ctx, uint32_t tx, uint32_t ty, uint16_t *e) {
    (void)ctx;
    *e = tx < s_mw_pitch && ty < s_mw_height ? mw_tile(tx, ty) : 0;
    /* Colunas que a VRAM tem ficam com a VRAM. Um pedaço de 8 px logo antes da tela conta como "nativo" para o
     * engine, mas sua coluna não foi enviada: por isso Override e não MarginOverride. */
    return tx - s_mw_tx < kMwCols ? kWsShadowExact : kWsShadowOverride;
}
static int mw_match(int tx, int ty, uint32_t base) {
    int n = 0;
    if (tx < 0 || ty < 0 || tx + kMwCols > (int)s_mw_pitch || ty + kMwRows > (int)s_mw_height) return 0;
    for (int y = 0; y < kMwRows; y++)
        for (int x = 0; x < kMwCols; x++)
            n += g_ppu->vram[(base + y * 32 + x) & 0x7fff] == mw_tile(tx + x, ty + y);
    return n;
}
/* ---- BG2 das margens ----
 * Como no BG1, só 17x15 tiles vão à VRAM ($6C00). O mapa: ponteiro longo em $BE (em geral ROM), deslocamento de cada
 * linha em $7E:4AB3, largura e altura em pixels em $1F00 e $1F04. A posição na tela é a câmera menos a origem. Com a
 * câmera fora do mapa, o jogo esconde a camada (scroll 256,256), mas a borda do mapa já pode estar na margem. */
enum { kMwBias = 256 };  /* tiles somados às coordenadas: o engine não aceita posição negativa */
static int s_mw2_w, s_mw2_h;  /* em tiles */
static uint16_t mw_tile2(int tx, int ty) {
    if (tx < 0 || ty < 0 || tx >= s_mw2_w || ty >= s_mw2_h) return 0;
    const uint32_t bank = g_ram[0xc0];
    const uint16_t a = (uint16_t)(mw_w(0xbe) + mw_w(0x4ab3 + 2 * (uint32_t)ty) + 2 * tx);
    if (bank == 0x7e || bank == 0x7f) return mw_w(((bank & 1) << 16 | a) & 0x1fffe);
    const uint8_t *t = RomPtr(bank << 16 | a);
    return (uint16_t)(t[0] | t[1] << 8);
}
static WsShadowSource mw_bg2(void *ctx, uint32_t tx, uint32_t ty, uint16_t *e) {
    *e = ctx ? mw_tile2((int)tx - kMwBias, (int)ty - kMwBias) : 0;
    return kWsShadowOverride;
}
/* wx, wy: posição da câmera no quadro exibido. Devolve o que foi usado: tiles iguais à VRAM, -1 = camada escondida pelo
 * jogo e margem ativa, 0 = nada confiável (margem vazia). */
static int mw_bg2_frame(const Ppu *p, int wx, int wy) {
    const int hs = p->hScroll[1] & 0x1ff, vs = p->vScroll[1] & 0x1ff;
    const int w = mw_w(0x1f00), h = mw_w(0x1f04), ox = (int16_t)mw_w(0x1e3a), oy = (int16_t)mw_w(0x1e3c);
    int x = 0, y = 0, res = 0;
    const bool rom = g_ram[0xc0] >= 0x80 && mw_w(0xbe) >= 0x8000, ram = (g_ram[0xc0] & 0xfe) == 0x7e;
    if (p->bgXsc[1] == 0x6c && (rom || ram) && w >= 16 && w <= 0x2000 && h >= 16 && h <= 0x1000) {
        s_mw2_w = w / 16; s_mw2_h = h / 16;
        if (hs < 16 && vs < 16) {
            const int cx = (wx - ox - hs + 8) >> 4, cy = (wy - oy - vs + 8) >> 4;
            int best = -1;
            for (int k = 0; k < 25; k++) {
                const int tx = cx + (k + 2) % 5 - 2, ty = cy + (k / 5 + 2) % 5 - 2;
                int n = 0;
                for (int j = 0; j < kMwRows; j++)
                    for (int i = 0; i < kMwCols; i++) n += p->vram[0x6c00 + j * 32 + i] == mw_tile2(tx + i, ty + j);
                if (n > best) { best = n; x = tx * 16 + hs; y = ty * 16 + vs; }
            }
            if (best >= kMwNeed) res = best;
        } else if (hs == 256 && vs == 256) {
            x = wx - ox; y = wy - oy;
            res = -1;  /* só se o trecho do centro está mesmo vazio no mapa */
            for (int j = 0; j < kMwRows && res; j++)
                for (int i = 0; i < 16; i++) {
                    const uint16_t t = mw_tile2((x + 15 >> 4) + i, (y >> 4) + j) & 0x3ff;
                    if (t && t != 0x200) { res = 0; break; }
                }
        }
    }
    WsShadowSetWorld(1, (uint32_t)(x + kMwBias * 16), (uint32_t)(y + kMwBias * 16));
    WsShadowSetScroll(1, (uint32_t)hs, (uint32_t)vs);
    WsShadowSetWorldProvider(1, mw_bg2, res ? (void *)p : NULL, true);
    return res;
}
/* ---- BG3 das margens ----
 * Rádio: em algumas linhas o BG3 passa a ler $6800 (texto 8x8, só 32 colunas); ao lado fica o mapa do BG2. Nessas
 * linhas o BG3 fica restrito aos 256 px do centro.
 * Tela de mapa ($2131 = $A3): o jogo redesenha só a parte visível do fundo em (0,0) e põe o painel por cima. As colunas
 * das margens vêm da cópia do BG3 feita antes de o mapa abrir, deslocada pela diferença dos scrolls (múltiplos de 16),
 * e vão para uma VRAM só de desenho. O jogo guarda os gráficos do painel nas células fora da tela, então o centro
 * continua vindo da VRAM real: a linha é desenhada duas vezes. Se a cópia não corresponde à tela, o BG3 fica restrito
 * ao centro.
 * Tudo é decidido linha a linha, com o estado do quadro exibido; a linha em que algo muda é desenhada de novo.
 * (ws_shadow não serve aqui: só cobre BG1 e BG2.) */
static uint16_t s_mw_bg3[0x1000], s_mw_vram[0x8000];
static int s_mw_bg3x = -1, s_mw_bg3y;   /* scroll da cópia; -1 = não há cópia */
static bool s_mw_on;
static int s_mw_map;                    /* 0 = fora do mapa, 1 = cópia em uso, -1 = cópia recusada */

static uint32_t mw_cell(int x, int y) {  /* 64x64 em quatro telas de 32x32 */
    return (uint32_t)((y & 32) << 6 | (x & 32) << 5 | (y & 31) << 5 | (x & 31));
}
/* Primeira linha do quadro: atualiza a cópia ou monta a VRAM de desenho. */
static void mw_bg3_begin(Ppu *p) {
    const int x = p->hScroll[2] & 0x3ff, y = p->vScroll[2] & 0x3ff;
    if (p->bgXsc[2] != 0x73) return;
    if (p->cgadsub != 0xa3) {
        memcpy(s_mw_bg3, p->vram + 0x7000, sizeof s_mw_bg3);
        s_mw_bg3x = x; s_mw_bg3y = y;
        return;
    }
    s_mw_map = -1;
    if (s_mw_bg3x < 0 || ((s_mw_bg3x - x) & 15) || ((s_mw_bg3y - y) & 15)) return;
    const int c = x >> 4, r = y >> 4, last = (x + 255) >> 4;
    int dx = 0, dy = 0, best = -1;
    /* O jogo às vezes arredonda um tile para o lado ao abrir o mapa (visto na fase 3): vale o melhor encaixe. */
    static const int8_t o[9][2] = {{0,0},{0,1},{0,-1},{1,0},{-1,0},{1,1},{-1,1},{1,-1},{-1,-1}};
    for (int k = 0; k < 9; k++) {
        const int ex = (s_mw_bg3x - x) / 16 + o[k][0], ey = (s_mw_bg3y - y) / 16 + o[k][1];
        int n = 0;
        for (int j = 0; j < 14; j++)
            for (int i = 0; i <= last - c; i++)
                n += p->vram[0x7000 | mw_cell(c + i, r + j)] == s_mw_bg3[mw_cell(c + i + ex, r + j + ey)];
        if (n > best) { best = n; dx = ex; dy = ey; }
    }
    if (best < 100) return;  /* de ~238 tiles visíveis; o painel cobre uns 100 */
    memcpy(s_mw_vram, p->vram, sizeof s_mw_vram);
    for (int ty = 0; ty < 64; ty++)
        for (int tx = last + 1; tx < c + 64; tx++) s_mw_vram[0x7000 | mw_cell(tx, ty)] = s_mw_bg3[mw_cell(tx + dx, ty + dy)];
    s_mw_map = 1;
}
static void mw_line(const Ppu *cp, unsigned line, void *ctx) {
    (void)ctx;
    if (!s_mw_on) return;
    Ppu *p = g_ppu;
    bool redo = false;
    if (cp != p) return;
    if (line == 1) mw_bg3_begin(p);
    const uint8_t clamp = s_mw_map < 0 || (p->bgXsc[2] & 0xfc) == 0x68 ? 4 : 0;
    if (clamp != p->wsLayerClamp) { PpuSetWidescreenLayerClamp(p, clamp); redo = true; }
    if (redo) ppu_renderRasterLine(p, (int)line);
    if (s_mw_map == 1 && p->renderBuffer) {
        uint32_t keep[256];
        uint32_t *mid = (uint32_t *)(p->renderBuffer + (size_t)(line - 1) * p->renderPitch) + p->extraFrameLeft;
        memcpy(keep, mid, sizeof keep);
        p->renderVram = s_mw_vram;
        ppu_renderRasterLine(p, (int)line);
        p->renderVram = NULL;
        memcpy(mid, keep, sizeof keep);
    }
}
static void mw_ws_draw(void) {
    s_mw_map = 0;
    snes_beam_frame_driver_draw_ppu_frame_observed(mw_line, NULL);
    PpuSetWidescreenLayerClamp(g_ppu, 0);
}
/* ---- sprites das margens ---- */
enum { kMwMaxObj = 256 };
typedef struct { int16_t x, y; uint16_t attr, gfx; uint8_t slot, shot; } MwPiece;
static MwPiece s_mw_next[kMwMaxObj], s_mw_shown[kMwMaxObj];
static int s_mw_nnext, s_mw_nshown, s_mw_dropped;

/* CMP #$0100: A = X de tela da peça (16 bits), X = índice na OAM, [$82] = registro de 8 bytes (dx, dy, attr, gfx). */
static void mw_piece_hook(CpuState *cpu, uint32_t pc24) {
    const int x = (int16_t)cpu->A;
    const uint16_t pc = (uint16_t)pc24;
    if (mw_w(0x1eb2) || (x >= -15 && x < 256) || x <= -16 - kMwSide || x >= 256 + kMwSide) return;
    if (s_mw_nnext == kMwMaxObj) { s_mw_dropped++; return; }
    const uint8_t *rec = RomPtr((uint32_t)g_ram[0x84] << 16 | mw_w(0x82));
    const uint16_t word = (uint16_t)(rec[4] | rec[5] << 8), gfx = (uint16_t)(rec[6] | rec[7] << 8);
    uint16_t attr = (word & 0x0e00) == 0x0c00 ? (uint16_t)((mw_w(0x8e) & 0xf1ff) | word)
                                              : (uint16_t)((word & mw_w(0x92)) | mw_w(0x8e));
    attr ^= pc == 0x8d2e ? 0x4000 : pc == 0x8e9e ? 0x8000 : pc == 0x9015 ? 0xc000 : 0;
    const uint8_t y = g_ram[(0x14c5 + cpu->X) & 0x1ffff];
    s_mw_next[s_mw_nnext++] = (MwPiece){(int16_t)x, (int16_t)(y >= 0xf1 ? y - 256 : y), attr, gfx,
                                        (uint8_t)((cpu->X >> 2) & 127), 0};
}
/* Tiros: BMI logo após A = X de tela; X = registro do tiro, Y = índice na OAM, $3C = palavra de atributo da OAM. */
static void mw_shot_hook(CpuState *cpu, uint32_t pc24) {
    (void)pc24;
    const int x = (int16_t)cpu->A;
    const int y = (int16_t)(mw_w((cpu->X + cpu->D + 4u) & 0xffff) - mw_w(0x1e18));
    if (mw_w(0x1eb2) || (x >= 0 && x < 256) || x <= -8 - kMwSide || x >= 256 + kMwSide || y < -8 || y >= 224) return;
    if (s_mw_nnext == kMwMaxObj) { s_mw_dropped++; return; }
    s_mw_next[s_mw_nnext++] = (MwPiece){(int16_t)x, (int16_t)y, mw_w((cpu->D + 0x3cu) & 0xffff), 0,
                                        (uint8_t)((cpu->Y >> 2) & 127), 1};
}
/* Envio da OAM no NMI: a lista montada passa a ser a exibida. */
static void mw_oam_hook(CpuState *cpu, uint32_t pc24) {
    (void)cpu; (void)pc24;
    memcpy(s_mw_shown, s_mw_next, sizeof(*s_mw_next) * (size_t)s_mw_nnext);
    s_mw_nshown = s_mw_nnext; s_mw_nnext = 0;
}
/* Esquece o que veio de outra linha do tempo (estado carregado, rewind) ou de antes de desligar. */
static void mw_ws_forget(void) {
    s_mw_nnext = s_mw_nshown = 0;
    s_mw_bg3x = -1;
    s_mw_on = false;
}
/* Liga ou desliga, inclusive com a partida aberta. Só entre quadros. */
static void mw_ws_enable(bool on) {
    static const struct { uint32_t pc; InterpPreOpcodeHook fn; } hooks[] = {
        {0x808bd5, mw_piece_hook}, {0x808d2e, mw_piece_hook}, {0x808e9e, mw_piece_hook}, {0x809015, mw_piece_hook},
        {0x80dc13, mw_shot_hook}, {0x808ade, mw_oam_hook}};
    static bool active;
    if (on == active) return;
    active = on;
    for (size_t i = 0; i < sizeof hooks / sizeof *hooks; i++)
        if (!(on ? interp_bridge_add_pre_opcode_hook : interp_bridge_remove_pre_opcode_hook)(hooks[i].pc, hooks[i].fn)) abort();
    mw_ws_forget();
    if (!on) {
        WsShadowReset();
        PpuSetExtraObjects(g_ppu, NULL, 0);
    }
}
static int mw_objects(Ppu *p, bool on) {
    static uint16_t pix[kMwMaxObj][256];
    static PpuExtraObject obj[kMwMaxObj];
    int n = on ? s_mw_nshown : 0;
    for (int i = 0; i < n; i++) {
        const MwPiece *m = &s_mw_shown[i];
        const unsigned pal = (m->attr >> 9) & 7;
        if (m->shot) {
            const uint32_t chr = (uint32_t)(m->attr & 0x100 ? PPU_objTileAdr2(p) : PPU_objTileAdr1(p)) + (m->attr & 0xffu) * 16;
            for (int y = 0; y < 8; y++) {
                const uint32_t row = chr + (uint32_t)(m->attr & 0x8000 ? 7 - y : y);
                const uint16_t a = p->vram[row & 0x7fff], b = p->vram[(row + 8) & 0x7fff];
                for (int x = 0; x < 8; x++) {
                    const int k = m->attr & 0x4000 ? x : 7 - x;
                    const int c = (a >> k & 1) | (a >> (k + 8) & 1) << 1 | (b >> k & 1) << 2 | (b >> (k + 8) & 1) << 3;
                    const bool centro = m->x + x >= 0 && m->x + x < 256;  /* ali vale o jogo original */
                    pix[i][y * 16 + x] = c && !centro ? (uint16_t)(0x8000 | p->cgram[128 + pal * 16 + c]) : 0;
                }
            }
            obj[i] = (PpuExtraObject){.x = m->x, .y = m->y + 1, .width = 8, .height = 8, .stride = 16,
                                      .priority = (uint8_t)(m->attr >> 12 & 3), .math = pal >= 4, .oamSlot = m->slot,
                                      .order = (uint32_t)i + 1, .pixels = pix[i]};
            continue;
        }
        const uint32_t src = ((uint32_t)(((m->gfx >> 8) + g_ram[0x7c]) & 0xff) << 16) |
                             ((((m->gfx & 0xffu) << 7) + mw_w(0x7a)) & 0xff80);
        const uint8_t *chr = RomPtr(src);  /* 128 bytes: 2 tiles de cima, 2 de baixo */
        for (int y = 0; y < 16; y++)
            for (int x = 0; x < 16; x++) {
                const int sx = m->attr & 0x4000 ? 15 - x : x, sy = m->attr & 0x8000 ? 15 - y : y;
                const uint8_t *t = chr + (sy >> 3) * 64 + (sx >> 3) * 32 + (sy & 7) * 2;
                const int b = 7 - (sx & 7);
                const int c = (t[0] >> b & 1) | (t[1] >> b & 1) << 1 | (t[16] >> b & 1) << 2 | (t[17] >> b & 1) << 3;
                pix[i][y * 16 + x] = c ? (uint16_t)(0x8000 | p->cgram[128 + pal * 16 + c]) : 0;
            }
        obj[i] = (PpuExtraObject){.x = m->x, .y = m->y + 1, .width = 16, .height = 16, .stride = 16,
                                  .priority = (uint8_t)(m->attr >> 12 & 3), .math = pal >= 4, .oamSlot = m->slot,
                                  .order = (uint32_t)i + 1, .pixels = pix[i]};
    }
    PpuSetExtraObjects(p, obj, (size_t)n);
    return n;
}

/* O renderizador só escreve nas colunas vivas; o que sobra (borda do mapa, 4:3) guardaria pixels de quadros antigos. */
static void mw_clear_sides(Ppu *p, int l, int r) {
    const int budget = p->extraLeftRight;
    if (!p->renderBuffer) return;
    for (int y = 0; y < 224; y++) {
        uint32_t *row = (uint32_t *)(p->renderBuffer + (size_t)y * p->renderPitch);
        memset(row, 0, (size_t)(budget - l) * 4);
        memset(row + budget + 256 + r, 0, (size_t)(budget - r) * 4);
    }
}
static void mw_ws_frame(unsigned frame) {
    Ppu *p = g_ppu;
    const int budget = p->extraLeftRight;
    int best = -1, bx = 0, by = 0;
    if (!budget) return;
    const int hs = p->hScroll[0] & 0x1ff, vs = p->vScroll[0] & 0x1ff;
    const int camx = mw_w(0x1e16), camy = mw_w(0x1e18);
    const int pitch = mw_w(0x42b5) - mw_w(0x42b3);
    if (!mw_w(0x1eb2) && (p->bgmode & 0x17) == 0x11 && hs < 16 && vs < 16 && pitch >= 34 && pitch <= 0x2000) {
        s_mw_pitch = (uint32_t)pitch / 2;
        s_mw_height = (mw_w(0xca) + 240u) / 16;
        const int cx = (camx - hs + 8) >> 4, cy = (camy - vs + 8) >> 4;
        static const int8_t o[9][2] = {{0,0},{-1,0},{1,0},{0,-1},{0,1},{-1,-1},{1,-1},{-1,1},{1,1}};
        for (int i = 0; i < 9; i++) {
            int n = mw_match(cx + o[i][0], cy + o[i][1], (uint32_t)(p->bgXsc[0] & 0xfc) << 8);
            if (n > best) { best = n; bx = cx + o[i][0]; by = cy + o[i][1]; }
        }
    }
    static int log = -1;
    if (log < 0) log = getenv("MW_WS_LOG") != NULL;
    const bool on = best >= kMwNeed;
    int l = 0, r = 0, bg2 = 0, shots = 0;
    s_mw_on = on;
    if (on) {
        const int wx = bx * 16 + hs, right = (int)s_mw_pitch * 16 - wx - 256;
        l = wx < budget ? wx : budget;
        r = right < budget ? right : budget;
        WsShadowSetWorld(0, (uint32_t)wx, (uint32_t)(by * 16 + vs));
        WsShadowSetScroll(0, (uint32_t)hs, (uint32_t)vs);
        s_mw_tx = (uint32_t)bx;
        WsShadowSetWorldProvider(0, mw_bg1, NULL, true);
        bg2 = mw_bg2_frame(p, wx, by * 16 + vs);
        PpuSetExtraSideSpace(p, l, r, 0);
        PpuSetWidescreenBg3Widen(p, 1);
    } else {
        PpuSetExtraSpaceCentered(p, (uint16_t)budget);
    }
    mw_clear_sides(p, l, r);
    WsShadowFrame(p);
    const int nobj = mw_objects(p, on);
    for (int i = 0; i < nobj; i++) shots += s_mw_shown[i].shot;
    if (log)
        fprintf(stderr, "mw_ws f%u on=%d match=%d cam=%d,%d tile=%d,%d hs=%d vs=%d mode=%02x l=%d r=%d map=%ux%u bg2=%d,%d bg3=%d,%d cga=%02x mapa=%d bg2m=%d tiros=%d obj=%d drop=%d\n",
                frame, on, best, camx, camy, bx, by, hs, vs, p->bgmode, l, r, s_mw_pitch, s_mw_height, p->hScroll[1], p->vScroll[1],
                p->hScroll[2], p->vScroll[2], p->cgadsub, s_mw_map, bg2, shots, nobj, s_mw_dropped);
}

/* Diagnóstico: MW_WS_DUMP=<quadro>:<prefixo> grava a VRAM e os registradores da PPU linha a linha. */
static void mw_dump_line(const Ppu *p, unsigned line, void *ctx) {
    fprintf((FILE *)ctx, "%u %02x ts=%02x,%02x tsw=%02x,%02x w=%d-%d,%d-%d sel=%06x cgw=%02x cga=%02x fix=%04x sc=%02x,%02x,%02x "
            "h=%d,%d,%d v=%d,%d,%d\n", line, p->bgmode, p->screenEnabled[0], p->screenEnabled[1], p->screenWindowed[0],
            p->screenWindowed[1], p->window1left, p->window1right, p->window2left, p->window2right, (unsigned)p->windowsel,
            p->cgwsel, p->cgadsub, p->fixedColor, p->bgXsc[0], p->bgXsc[1], p->bgXsc[2], p->hScroll[0], p->hScroll[1],
            p->hScroll[2], p->vScroll[0], p->vScroll[1], p->vScroll[2]);
}
static bool mw_ws_dump(unsigned frame) {
    static int want = -2;
    static char prefix[400];
    if (want == -2 && (!getenv("MW_WS_DUMP") || sscanf(getenv("MW_WS_DUMP"), "%d:%399s", &want, prefix) != 2)) want = -1;
    if (want < 0 || frame != (unsigned)want) return false;
    char path[420];
    snprintf(path, sizeof path, "%s.vram", prefix);
    FILE *f = fopen(path, "wb");
    if (f) { fwrite(g_ppu->vram, 2, 0x8000, f); fclose(f); }
    snprintf(path, sizeof path, "%s.txt", prefix);
    if (!(f = fopen(path, "w"))) return false;
    snes_beam_frame_driver_draw_ppu_frame_observed(mw_dump_line, f);
    fclose(f);
    return true;
}
