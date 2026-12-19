/* Metal Warriors: estudo de widescreen (só com -DMW_WS_PROTO=<pixels por lado>).
 * Só apresentação: lê a WRAM do jogo e configura a PPU do host; nunca escreve no estado do jogo.
 * - BG1: o jogo envia à VRAM apenas 17x15 tiles (16x16). O mapa completo da fase está em $7F, com um ponteiro por
 *   linha em $7E:42B3; as margens são lidas dele.
 * - BG3: fundo de 64x64 tiles já completo na VRAM.
 * - Sprites: o jogo descarta peças com X fora de -15..255. Ganchos só de leitura em cada teste de X anotam as peças
 *   descartadas que caem na margem; o host as desenha com os gráficos da ROM. OAM, VRAM e lógica não mudam.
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
/* ---- sprites das margens ---- */
enum { kMwMaxObj = 256 };
typedef struct { int16_t x, y; uint16_t attr, gfx; uint8_t slot; } MwPiece;
static MwPiece s_mw_next[kMwMaxObj], s_mw_shown[kMwMaxObj];
static int s_mw_nnext, s_mw_nshown, s_mw_dropped;

/* CMP #$0100: A = X de tela da peça (16 bits), X = índice na OAM, [$82] = registro de 8 bytes (dx, dy, attr, gfx). */
static void mw_piece_hook(CpuState *cpu, uint32_t pc24) {
    const int x = (int16_t)cpu->A;
    const uint16_t pc = (uint16_t)pc24;
    if (mw_w(0x1eb2) || (x >= -15 && x < 256) || x <= -16 - 71 || x >= 256 + 71) return;
    if (s_mw_nnext == kMwMaxObj) { s_mw_dropped++; return; }
    const uint8_t *rec = RomPtr((uint32_t)g_ram[0x84] << 16 | mw_w(0x82));
    const uint16_t word = (uint16_t)(rec[4] | rec[5] << 8), gfx = (uint16_t)(rec[6] | rec[7] << 8);
    uint16_t attr = (word & 0x0e00) == 0x0c00 ? (uint16_t)((mw_w(0x8e) & 0xf1ff) | word)
                                              : (uint16_t)((word & mw_w(0x92)) | mw_w(0x8e));
    attr ^= pc == 0x8d2e ? 0x4000 : pc == 0x8e9e ? 0x8000 : pc == 0x9015 ? 0xc000 : 0;
    const uint8_t y = g_ram[(0x14c5 + cpu->X) & 0x1ffff];
    s_mw_next[s_mw_nnext++] = (MwPiece){(int16_t)x, (int16_t)(y >= 0xf1 ? y - 256 : y), attr, gfx,
                                        (uint8_t)((cpu->X >> 2) & 127)};
}
/* Envio da OAM no NMI: a lista montada passa a ser a exibida. */
static void mw_oam_hook(CpuState *cpu, uint32_t pc24) {
    (void)cpu; (void)pc24;
    memcpy(s_mw_shown, s_mw_next, sizeof(*s_mw_next) * (size_t)s_mw_nnext);
    s_mw_nshown = s_mw_nnext; s_mw_nnext = 0;
}
static void mw_ws_init(void) {
    static const uint32_t pcs[4] = {0x808bd5, 0x808d2e, 0x808e9e, 0x809015};
    static bool done;
    if (done) return;
    done = true;
    for (int i = 0; i < 4; i++)
        if (!interp_bridge_add_pre_opcode_hook(pcs[i], mw_piece_hook)) abort();
    if (!interp_bridge_add_pre_opcode_hook(0x808ade, mw_oam_hook)) abort();
}
static int mw_objects(Ppu *p, bool on) {
    static uint16_t pix[kMwMaxObj][256];
    static PpuExtraObject obj[kMwMaxObj];
    int n = on ? s_mw_nshown : 0;
    for (int i = 0; i < n; i++) {
        const MwPiece *m = &s_mw_shown[i];
        const unsigned pal = (m->attr >> 9) & 7;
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
    int l = 0, r = 0;
    if (on) {
        const int wx = bx * 16 + hs, right = (int)s_mw_pitch * 16 - wx - 256;
        l = wx < budget ? wx : budget;
        r = right < budget ? right : budget;
        WsShadowSetWorld(0, (uint32_t)wx, (uint32_t)(by * 16 + vs));
        WsShadowSetScroll(0, (uint32_t)hs, (uint32_t)vs);
        s_mw_tx = (uint32_t)bx;
        WsShadowSetWorldProvider(0, mw_bg1, NULL, true);
        PpuSetExtraSideSpace(p, l, r, 0);
        PpuSetWidescreenBg3Widen(p, 1);
    } else {
        PpuSetExtraSpaceCentered(p, (uint16_t)budget);
    }
    WsShadowFrame(p);
    const int nobj = mw_objects(p, on);
    if (log)
        fprintf(stderr, "mw_ws f%u on=%d match=%d cam=%d,%d tile=%d,%d hs=%d vs=%d mode=%02x l=%d r=%d map=%ux%u obj=%d drop=%d\n",
                frame, on, best, camx, camy, bx, by, hs, vs, p->bgmode, l, r, s_mw_pitch, s_mw_height, nobj, s_mw_dropped);
}
