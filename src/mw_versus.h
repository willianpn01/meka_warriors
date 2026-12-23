/* Metal Warriors: versus com a tela inteira para UM jogador (partida em rede). Só apresentação: lê WRAM/PPU,
 * nunca escreve no estado do jogo. Desligado (vista -1), nada daqui roda.
 * O quadro nativo é desenhado como sempre; dele saem a barra do meio e os registradores da metade do jogador. Depois
 * um segundo desenho, numa PPU restaurada byte a byte no fim, faz 208 linhas da câmera dele:
 * - BG1: mapa de 32x32 montado numa VRAM só de desenho (o mapa inteiro da arena está em $7F; o que a metade tem na VRAM
 *   vem da VRAM). BG3 já está completo na VRAM: só muda o scroll.
 * - BG2: plataformas e elevadores, em 6 das 32 arenas. Como o BG1, a VRAM tem uma fatia de cada jogador; o mapa inteiro
 *   está na ROM (mw_tile2, em mw_widescreen.h).
 * - Sprites: a OAM do jogo (duas câmeras, cortada em 104 linhas) é escondida. As peças são anotadas por ganchos de
 *   leitura no montador do versus ($80:8787), para as duas câmeras, antes dos cortes.
 * Linha R do quadro novo mostra o mundo em y0+R+1; a linha r da metade nativa fica na linha r+off. */
#include <time.h>

enum { kMvView = 208, kMvHalf = 104, kMvP2Line = 120, kMvBarLine = 104, kMvBarH = 16, kMvMax = 320, kMvRing = 64 };
typedef struct { int16_t x[2], y[2]; uint16_t attr, gfx; uint8_t shot; } MvPiece;
/* tela: há texto preso à tela (resultado: menu numa metade, "wins" na outra); aí vale o quadro original. */
typedef struct { uint32_t hash; int n; bool ok, tela; MvPiece p[kMvMax]; } MvList;

static int s_mv_vista = -2;                  /* -2 = ainda não lido do ambiente */
static MvList s_mv_next, s_mv_ring[kMvRing];
static const MvList *s_mv_shown;
static int s_mv_ringpos;
static bool s_mv_built;

/* -1 = tela dividida original, 0 = jogador 1, 1 = jogador 2. */
void mw_versus_vista(int jogador) { s_mv_vista = jogador == 0 || jogador == 1 ? jogador : -1; }

static int mv_vista(void) {
    if (s_mv_vista == -2) {
        const char *v = getenv("MW_VERSUS_VISTA");
        mw_versus_vista(v && *v ? atoi(v) : -1);
    }
    return s_mv_vista;
}
static void mv_add(MvPiece m) {
    bool v = false;
    for (int k = 0; k < 2; k++)
        v |= m.x[k] > -16 && m.x[k] < 256 && m.y[k] > -16 - kMvHalf && m.y[k] < kMvView;
    if (v && s_mv_next.n < kMvMax) s_mv_next.p[s_mv_next.n++] = m;
    s_mv_built = true;  /* montagem que atravessa um NMI: o seguinte leva a lista completa */
}
/* Início da montagem: lista nova. */
static void mv_build_hook(CpuState *cpu, uint32_t pc24) {
    (void)cpu; (void)pc24;
    s_mv_next.n = 0;
    s_mv_next.tela = false;
    s_mv_built = true;
}
/* Uma peça, antes dos cortes das duas câmeras. [$82] = dx, dy, attr, gfx; $9C = palavra da OAM já com os flips. */
static void mv_piece_hook(CpuState *cpu, uint32_t pc24) {
    (void)cpu;
    const uint16_t pc = (uint16_t)pc24;
    const bool fx = pc == 0x8dc6 || pc == 0x90ad, fy = pc == 0x8f36 || pc == 0x90ad;
    const uint8_t *rec = RomPtr((uint32_t)g_ram[0x84] << 16 | mw_w(0x82));
    int dx = (int16_t)(rec[0] | rec[1] << 8), dy = (int16_t)(rec[2] | rec[3] << 8);
    if (fx) dx = -dx - 16;
    if (fy) dy = -dy - 16;
    /* Objeto preso à tela (flag $4000): o mesmo X nas duas câmeras, e o montador o tira de uma delas com Y = $FF00.
     * Só o Y não basta: um objeto 256 px acima de uma câmera dá o mesmo valor. */
    s_mv_next.tela |= mw_w(0x86) == mw_w(0x8a) && (mw_w(0x88) == 0xff00 || mw_w(0x8c) == 0xff00);
    MvPiece m = {.attr = mw_w(0x9c), .gfx = (uint16_t)(rec[6] | rec[7] << 8)};
    for (int k = 0; k < 2; k++) {
        m.x[k] = (int16_t)(dx + mw_w(k ? 0x8a : 0x86));
        m.y[k] = (int16_t)(dy + mw_w(k ? 0x8c : 0x88));
    }
    mv_add(m);
}
/* Tiros do versus ($80:DC54): X = registro, $3C = palavra da OAM, gráfico 8x8 na VRAM. */
static void mv_shot_hook(CpuState *cpu, uint32_t pc24) {
    (void)pc24;
    const uint32_t a = (cpu->X + cpu->D) & 0xffff;
    MvPiece m = {.attr = mw_w((cpu->D + 0x3cu) & 0xffff), .shot = 1};
    for (int k = 0; k < 2; k++) {
        m.x[k] = (int16_t)(mw_w(a + 2) - mw_w(k ? 0x1e1a : 0x1e16));
        m.y[k] = (int16_t)(mw_w(a + 4) - mw_w(k ? 0x1e1c : 0x1e18));
        if (m.x[k] < 0) m.x[k] = -256;  /* o jogo não mostra tiro com X negativo */
    }
    mv_add(m);
}
/* Envio da OAM no NMI: a lista montada passa a ser a exibida. A lista fica guardada pela soma da OAM enviada, para
 * que um quadro reenviado, ou o primeiro depois de voltar um estado (rollback), ache a sua. */
static void mv_oam_hook(CpuState *cpu, uint32_t pc24) {
    (void)cpu; (void)pc24;
    uint32_t h = 2166136261u;
    for (int i = 0; i < 0x220; i++) h = (h ^ g_ram[0x14c4 + i]) * 16777619u;
    s_mv_shown = NULL;
    if (s_mv_built) {
        MvList *l = &s_mv_ring[s_mv_ringpos = (s_mv_ringpos + 1) % kMvRing];
        l->n = s_mv_next.n;
        l->tela = s_mv_next.tela;
        memcpy(l->p, s_mv_next.p, sizeof *l->p * (size_t)l->n);
        l->hash = h; l->ok = true;
        s_mv_shown = l;
        s_mv_built = false;
        return;
    }
    for (int i = 0; i < kMvRing && !s_mv_shown; i++) {
        const MvList *l = &s_mv_ring[(s_mv_ringpos + kMvRing - i) % kMvRing];
        if (l->ok && l->hash == h) s_mv_shown = l;
    }
}
/* Estado carregado: a lista em montagem é de outra linha do tempo. As guardadas continuam valendo pela soma. */
static void mv_forget(void) {
    s_mv_built = false;
    s_mv_next.n = 0;
    s_mv_next.tela = false;
    s_mv_shown = NULL;
}
static void mv_enable(void) {
    static const struct { uint32_t pc; InterpPreOpcodeHook fn; } hooks[] = {
        {0x808787, mv_build_hook}, {0x808c64, mv_piece_hook}, {0x808dc6, mv_piece_hook}, {0x808f36, mv_piece_hook},
        {0x8090ad, mv_piece_hook}, {0x80dc91, mv_shot_hook}, {0x808ade, mv_oam_hook}};
    static bool active;
    const bool on = mv_vista() >= 0;
    if (on == active) return;
    active = on;
    for (size_t i = 0; i < sizeof hooks / sizeof *hooks; i++)
        if (!(on ? interp_bridge_add_pre_opcode_hook : interp_bridge_remove_pre_opcode_hook)(hooks[i].pc, hooks[i].fn)) abort();
    mv_forget();
    for (int i = 0; i < kMvRing; i++) s_mv_ring[i].ok = false;
}

/* ---- desenho ---- */
typedef struct {
    Ppu snap;             /* PPU na primeira linha da metade do jogador */
    int first, bar;       /* linhas do quadro nativo com cara de versus: metades e barra */
} MvObs;

static void mv_line(const Ppu *p, unsigned line, void *ctx) {
    MvObs *o = ctx;
    if (line == (unsigned)(s_mv_vista ? kMvP2Line + 1 : 1)) o->snap = *p;
    if (line == 1 || line == kMvHalf || line == kMvP2Line + 1 || line == 224)
        o->first += (p->screenEnabled[0] & 0x11) == 0x11 && (p->bgmode & 0x17) == 0x11;
    if (line > kMvBarLine && line <= kMvP2Line) o->bar += p->screenEnabled[0] == 0x01 && !p->hScroll[0];
}
/* Origem (em tiles) do mapa na metade: a que melhor reproduz o que o jogo pôs na VRAM. */
static int mv_find(const Ppu *p, int camx, int camy, int line0, int *bx, int *by) {
    const int hs = p->hScroll[0] & 0x1ff, vs = p->vScroll[0] & 0x1ff;
    const int r0 = (line0 + vs) >> 4, r1 = (line0 + kMvHalf - 1 + vs) >> 4;
    const uint32_t base = (uint32_t)(p->bgXsc[0] & 0xfc) << 8;
    const int cx = (camx - hs + 8) >> 4, cy = (camy + 1 - line0 - vs + 8) >> 4;
    static const int8_t o[9][2] = {{0,0},{-1,0},{1,0},{0,-1},{0,1},{-1,-1},{1,-1},{-1,1},{1,1}};
    int best = -1;
    for (int k = 0; k < 9; k++) {
        const int tx = cx + o[k][0], ty = cy + o[k][1];
        int n = 0, total = 0;
        for (int r = r0; r <= r1; r++)
            for (int i = 0; i < kMwCols; i++, total++)
                n += tx + i >= 0 && tx + i < (int)s_mw_pitch && ty + r >= 0 &&
                     p->vram[(base + (r & 31) * 32 + i) & 0x7fff] == mw_tile(tx + i, ty + r);
        n = n * 100 / total;
        if (n > best) { best = n; *bx = tx; *by = ty; }
    }
    return best;  /* % */
}
/* BG2 da vista: monta em `vram` as linhas de tiles que faltam e acerta o scroll. wx, wy: mundo na linha 0 da metade.
 * Devolve o acerto com a VRAM (%), -1 = escondido pelo jogo nessa metade, -2 = arena sem BG2. Mapa não reconhecido:
 * fica só a fatia que o jogo desenhou, sem as linhas extras. */
static int mv_bg2(Ppu *p, uint16_t *vram, int wx, int wy, int line0, int k, int off) {
    const int hs = p->hScroll[1] & 0x1ff, vs = p->vScroll[1] & 0x1ff;
    const int w = mw_w(0x1f00), h = mw_w(0x1f04), ox = (int16_t)mw_w(0x1e3a), oy = (int16_t)mw_w(0x1e3c);
    const bool rom = g_ram[0xc0] >= 0x80 && mw_w(0xbe) >= 0x8000, ram = (g_ram[0xc0] & 0xfe) == 0x7e;
    if (p->bgXsc[1] != 0x6c || !(rom || ram) || w < 16 || w > 0x2000 || h < 16 || h > 0x1000) return -2;
    s_mw2_w = w / 16; s_mw2_h = h / 16;
    const uint32_t base = 0x6c00;
    const int half = k ? kMvP2Line : 0;
    const int r0 = (line0 + vs) >> 4, r1 = (line0 + kMvHalf - 1 + vs) >> 4;
    int bx = 0, by = 0, x = wx - ox, y = wy - oy, best = -1;
    const bool hidden = hs == 256 && vs == 256;
    if (!hidden) {
        const int cx = (x - hs + 8) >> 4, cy = (y - half - vs + 8) >> 4;
        for (int i = 0; i < 25; i++) {
            const int tx = cx + (i + 2) % 5 - 2, ty = cy + (i / 5 + 2) % 5 - 2;
            int n = 0, total = 0;
            for (int r = r0; r <= r1; r++)
                for (int c = 0; c < kMwCols; c++) {
                    /* Fora do mapa o jogo envia o que vier depois na ROM: não conta. */
                    if (tx + c < 0 || tx + c >= s_mw2_w || ty + r < 0 || ty + r >= s_mw2_h) continue;
                    total++;
                    n += p->vram[base + (r & 31) * 32 + c] == mw_tile2(tx + c, ty + r);
                }
            n = total ? n * 100 / total : i ? -1 : 100;  /* metade toda fora do mapa: vale a posição calculada */
            if (n > best) { best = n; bx = tx; by = ty; }
        }
        x = bx * 16 + hs; y = by * 16 + vs + half;
    }
    y -= off;
    for (int ty = y >> 4; ty <= (y + kMvView) >> 4; ty++)
        for (int i = 0; i < kMwCols; i++) {
            const int tx = (x >> 4) + i, col = tx - bx, r = ty - by;
            const bool nat = !hidden && col >= 0 && col < kMwCols && r >= r0 && r <= r1;
            vram[base + (ty & 31) * 32 + (tx & 31)] = nat ? p->vram[base + (r & 31) * 32 + col]
                                                      : hidden || best >= 90 ? mw_tile2(tx, ty) : 0;
        }
    p->hScroll[1] = (uint16_t)(x & 0x1ff);
    p->vScroll[1] = (uint16_t)(y & 0x1ff);
    return best;
}
static int mv_objects(Ppu *p, int k, int off) {
    static uint16_t pix[kMvMax][256];
    static PpuExtraObject obj[kMvMax];
    int n = 0;
    for (int i = 0; s_mv_shown && i < s_mv_shown->n; i++) {
        const MvPiece *m = &s_mv_shown->p[i];
        const int x = m->x[k], y = m->y[k] + off, size = m->shot ? 8 : 16;
        const unsigned pal = (m->attr >> 9) & 7;
        if (x <= -size || x >= 256 || y <= -size || y >= kMvView) continue;
        const uint8_t *chr = NULL;
        uint32_t tile = 0;
        if (m->shot)
            tile = (uint32_t)(m->attr & 0x100 ? PPU_objTileAdr2(p) : PPU_objTileAdr1(p)) + (m->attr & 0xffu) * 16;
        else  /* 128 bytes da ROM: 2 tiles de cima, 2 de baixo */
            chr = RomPtr(((uint32_t)(((m->gfx >> 8) + g_ram[0x7c]) & 0xff) << 16) |
                         ((((m->gfx & 0xffu) << 7) + mw_w(0x7a)) & 0xff80));
        for (int v = 0; v < size; v++)
            for (int u = 0; u < size; u++) {
                const int sx = m->attr & 0x4000 ? size - 1 - u : u, sy = m->attr & 0x8000 ? size - 1 - v : v;
                const int b = 7 - (sx & 7);
                int c;
                if (chr) {
                    const uint8_t *t = chr + (sy >> 3) * 64 + (sx >> 3) * 32 + (sy & 7) * 2;
                    c = (t[0] >> b & 1) | (t[1] >> b & 1) << 1 | (t[16] >> b & 1) << 2 | (t[17] >> b & 1) << 3;
                } else {
                    const uint16_t a = p->vram[(tile + sy) & 0x7fff], d = p->vram[(tile + sy + 8) & 0x7fff];
                    c = (a >> b & 1) | (a >> (b + 8) & 1) << 1 | (d >> b & 1) << 2 | (d >> (b + 8) & 1) << 3;
                }
                pix[n][v * 16 + u] = c ? (uint16_t)(0x8000 | p->cgram[128 + pal * 16 + c]) : 0;
            }
        /* Como na OAM do jogo: os tiros ocupam os primeiros 32 lugares e ficam à frente das peças. */
        obj[n] = (PpuExtraObject){.x = x, .y = y, .width = (uint16_t)size, .height = (uint16_t)size, .stride = 16,
                                  .priority = (uint8_t)(m->attr >> 12 & 3), .math = pal >= 4,
                                  .oamSlot = m->shot ? 0 : 32, .order = (uint32_t)i + 1, .pixels = pix[n]};
        n++;
    }
    PpuSetExtraObjects(p, obj, (size_t)n);
    return n;
}
/* A barra nativa tem metade para cada um. A do jogador vai para a largura toda repetindo uma coluna lisa da caixa
 * vazia (junto da ponta), sem esticar letras nem seta. */
static void mv_bar(uint32_t *dst, const uint32_t *src, int k) {
    for (int x = 0; x < 256; x++)
        dst[x] = src[!k ? (x < 124 ? x : x < 252 ? 124 : x - 128) : (x < 4 ? 128 + x : x < 132 ? 131 : x)];
}
static void mw_versus_draw(unsigned frame) {
    static MvObs o;
    static Ppu fim;
    static uint16_t vram[0x8000];
    static uint32_t bar[kMvBarH][256];
    static int log = -1;
    if (log < 0) log = getenv("MW_VERSUS_LOG") != NULL;
    Ppu *p = g_ppu;
    const int k = mv_vista();
    o.first = o.bar = 0;
    snes_beam_frame_driver_draw_ppu_frame_observed(mv_line, &o);

    int bx = 0, by = 0, match = -1, nobj = 0, y0 = 0, off = 0, bg2 = -2;
    int wx = 0;
    bool on = false;
    struct timespec t0, t1;
    if (log) clock_gettime(CLOCK_MONOTONIC, &t0);
    const int pitch = mw_w(0x42b5) - mw_w(0x42b3);
    const int line0 = k ? kMvP2Line + 1 : 1;
    if (p->renderBuffer && mw_w(0x1eb2) && s_mv_shown && !s_mv_shown->tela && o.first == 4 && o.bar == kMvBarH && pitch >= 34 &&
        pitch <= 0x2000 && !(o.snap.bgXsc[0] & 3)) {
        s_mw_pitch = (uint32_t)pitch / 2;
        match = mv_find(&o.snap, mw_w(k ? 0x1e1a : 0x1e16), mw_w(k ? 0x1e1c : 0x1e18), line0, &bx, &by);
        on = match >= 90;
    }
    if (on) {
        const int budget = p->extraLeftRight;
        for (int y = 0; y < kMvBarH; y++)
            memcpy(bar[y], p->renderBuffer + (size_t)(kMvBarLine + y) * p->renderPitch + (size_t)budget * 4, 1024);
        fim = *p;
        *p = o.snap;
        const int hs = p->hScroll[0] & 0x1ff, vs = p->vScroll[0] & 0x1ff;
        wx = bx * 16 + hs;
        const int wy = by * 16 + vs + (k ? kMvP2Line : 0);  /* mundo na linha 0 da metade */
        const int max = mw_w(0xca) - kMvHalf;  /* não passa do que a câmera do jogo alcança */
        y0 = wy - (kMvView - kMvHalf) / 2;
        y0 = y0 > max ? max : y0;
        y0 = y0 < 0 ? 0 : y0;
        off = wy - y0;
        const uint32_t base = (uint32_t)(p->bgXsc[0] & 0xfc) << 8;
        const int r0 = (line0 + vs) >> 4, r1 = (line0 + kMvHalf - 1 + vs) >> 4;
        memcpy(vram, p->vram, sizeof vram);
        for (int ty = y0 >> 4; ty <= (y0 + kMvView) >> 4; ty++)
            for (int i = 0; i < kMwCols; i++) {
                const int tx = (wx >> 4) + i, col = tx - bx, r = ty - by;
                const uint16_t e = col >= 0 && col < kMwCols && r >= r0 && r <= r1
                                       ? p->vram[(base + (r & 31) * 32 + col) & 0x7fff]
                                       : tx < (int)s_mw_pitch ? mw_tile((uint32_t)tx, (uint32_t)ty) : 0;
                vram[(base + (ty & 31) * 32 + (tx & 31)) & 0x7fff] = e;
            }
        p->renderVram = vram;
        p->hScroll[0] = (uint16_t)(wx & 0x1ff);
        p->vScroll[0] = (uint16_t)(y0 & 0x1ff);
        bg2 = mv_bg2(p, vram, wx, wy, line0, k, off);
        for (int l = bg2 == -2 ? 1 : 2; l < 3; l++)
            p->vScroll[l] = (uint16_t)((p->vScroll[l] + (k ? kMvP2Line : 0) - off) & 0x3ff);
        /* OAM do jogo para fora da tela (8x8 em y = 224). */
        for (int i = 0; i < 128; i++) p->oam[i * 2] = 0xe000;
        memset(p->highOam, 0, sizeof p->highOam);
        nobj = mv_objects(p, k, off);
        for (int line = 1; line <= kMvView; line++) ppu_renderRasterLine(p, line);
        *p = fim;
        for (int y = 0; y < kMvBarH; y++)
            mv_bar((uint32_t *)(p->renderBuffer + (size_t)(kMvView + y) * p->renderPitch) + budget, bar[y], k);
    }
    if (log) {
        clock_gettime(CLOCK_MONOTONIC, &t1);
        fprintf(stderr, "mw_vs f%u vista=%d on=%d match=%d first=%d bar=%d pecas=%d tela=%d obj=%d off=%d x0=%d y0=%d tile=%d,%d bg2=%d cam=%u,%u ms=%.3f\n",
                frame, k, on, match, o.first, o.bar, s_mv_shown ? s_mv_shown->n : -1, s_mv_shown && s_mv_shown->tela, nobj, off, wx, y0, bx, by, bg2,
                mw_w(k ? 0x1e1a : 0x1e16), mw_w(k ? 0x1e1c : 0x1e18),
                (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6);
    }
}
