#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common_rtl.h"
#include "crc32.h"
#include "desktop/sdl_compat.h"
#include "netplay/snes_state_digest.h"
#include "snes/ppu.h"
#include "mw_rede.h"

extern uint8 g_ram[0x20000];
extern Ppu *g_ppu;
/* Declarados aqui: os cabeçalhos da rede puxam a recomp-net inteira. */
int snes_netplay_active(void);
uint32_t snes_netplay_published_inputs(void);
uint32_t snes_netplay_rb_confirmed_through(void);
uint32_t snes_netplay_rb_episode_count(void);
uint64_t snes_netplay_rb_resim_ticks(void);
uint32_t snes_netplay_rb_desync_count(void);
int snes_netplay_input_delay(void);
void snes_netplay_apply_host_sync(void);
void snes_netplay_set_sync_byte_hooks(void (*envia)(uint8_t[2]), void (*recebe)(const uint8_t[2]));
void snes_osd_push(const char *msg, int duration_ms);
int snes_netplay_local_slot(void);
void mw_versus_vista(int jogador); /* mw_versus.h, incluído só por game_rtl.c */
int snes_savestate_menu_is_open(void);
extern int mw_avisos_portugues; /* mw_avisos.c */

/* ---- sair da partida ----
 * O engine encerra o versus para os dois no primeiro Esc. Aqui é preciso apertar duas vezes em 3 s. */
static bool filtra_esc(void *dados, SDL_Event *e) {
    static Uint64 ate;
    (void)dados;
    if (e->type != SDL_EVENT_KEY_DOWN || e->key.key != SDLK_ESCAPE || !snes_netplay_active() ||
        snes_savestate_menu_is_open())
        return true;
    if (e->key.repeat) return false;
    const Uint64 agora = SDL_GetTicks();
    if (agora < ate) { fprintf(stderr, "[sala] Esc confirmado: saindo da partida\n"); return true; }
    ate = agora + 3000;
    fprintf(stderr, "[sala] Esc: esperando confirmação\n");
    snes_osd_push(mw_avisos_portugues ? "Aperte ESC de novo para sair da partida"
                                      : "Press ESC again to leave the match", 3000);
    return false;
}

/* O estado deste jogo passa de 1 MiB, a folga que o engine reserva para um snapshot. Sem isto nenhum snapshot do
 * rollback é gravado e a primeira previsão errada separa os dois lados para sempre. */
static size_t folga_do_estado(void) { return 1u << 20; }

/* ---- idioma ----
 * O texto do jogo muda a simulação (ponteiros na WRAM, tempo da CPU), então os dois precisam do mesmo: vale o do
 * anfitrião, que viaja nos bytes de sincronia do controle dele. Menu e avisos seguem a escolha de cada um. Os dois
 * precisam do mesmo ptbr.mwpt ao lado do programa. */
static bool s_idioma_local, s_idioma_anfitriao;
static void idioma_envia(uint8_t b[2]) { b[0] = s_idioma_local; b[1] = 0; }
static void idioma_recebe(const uint8_t b[2]) { s_idioma_anfitriao = b[0] != 0; }

bool mw_rede_idioma(bool local) {
    s_idioma_local = local;
    if (!snes_netplay_active()) return local;
    snes_netplay_apply_host_sync();  /* o atraso fixo só aplica se o jogo pedir */
    return s_idioma_anfitriao;
}

void mw_rede_inicia(void) {
    RtlSetStateExtraBound(folga_do_estado);
    snes_netplay_set_sync_byte_hooks(idioma_envia, idioma_recebe);
    SDL_SetEventFilter(filtra_esc, NULL);
}

/* ---- controle roteirizado ----
 * Entra pela leitura do teclado (--wrap no CMakeLists): é por onde o host pega o controle local da rede, sem depender
 * de janela com foco, de mapa de teclas nem de mexer no submódulo. */
uint16_t __real_keybinds_read_player_desktop(const uint8_t *keys, uint32_t mouse, int player);

static struct { int quadro; uint16_t botoes; } s_rot[1024];
static int s_nrot = -1;

static uint16_t botoes(const char *s) {
    static const char *const nomes[] = {"B", "Y", "SELECT", "START", "UP", "DOWN", "LEFT", "RIGHT", "A", "X", "L", "R"};
    uint16_t m = 0;
    while (*s) {
        const size_t n = strcspn(s, "+ \t\r\n");
        for (int i = 0; i < 12; i++)
            if (n == strlen(nomes[i]) && !memcmp(s, nomes[i], n)) m |= 1u << i;
        s += n;
        s += strspn(s, "+ \t\r\n");
    }
    return m;
}

static void roteiro_le(void) {
    const char *arq = getenv("MW_NET_ROTEIRO");
    char linha[256], b[128];
    s_nrot = 0;
    if (!arq || !*arq) return;
    FILE *f = fopen(arq, "r");
    if (!f) { fprintf(stderr, "[rede] roteiro não abre: %s\n", arq); exit(2); }
    while (s_nrot < 1024 && fgets(linha, sizeof linha, f)) {
        int q;
        if (sscanf(linha, "%d %127s", &q, b) != 2) continue;
        s_rot[s_nrot].quadro = q;
        s_rot[s_nrot++].botoes = botoes(b[0] && b[1] == ':' ? b + 2 : b);
    }
    fclose(f);
}

uint16_t __wrap_keybinds_read_player_desktop(const uint8_t *keys, uint32_t mouse, int player) {
    if (s_nrot < 0) roteiro_le();
    if (!s_nrot || !snes_netplay_active()) return __real_keybinds_read_player_desktop(keys, mouse, player);
    if (player != 1) return 0;
    uint16_t m = 0;  /* mesma contagem do --input-script: o quadro que vai rodar é o contador + 1 */
    for (int i = 0; i < s_nrot && s_rot[i].quadro <= snes_frame_counter + 1; i++) m = s_rot[i].botoes;
    return m;
}

/* ---- teclas ----
 * Empurra eventos de tecla na fila do SDL, o mesmo caminho do teclado de verdade. */
static void teclas(void) {
    static const char *lista;
    static int lido, solta_em;
    static SDL_Event solta;
    if (!lido) {
        lido = 1;
        const char *r = getenv("MW_SALA_RODADA");
        lista = r && atoi(r) > 1 ? NULL : getenv("MW_NET_TECLAS"); /* só na primeira partida */
    }
    if (solta_em && snes_frame_counter >= solta_em) { SDL_PushEvent(&solta); solta_em = 0; }
    int q, n;
    char nome[32];
    if (!lista || sscanf(lista, "%d:%31[^,]%n", &q, nome, &n) != 2 || snes_frame_counter < q) return;
    lista += n + (lista[n] == ',');
    const char *k = nome;
    SDL_Keymod mod = SDL_KMOD_NONE;
    if (!strncmp(k, "Ctrl+", 5)) { mod = SDL_KMOD_LCTRL; k += 5; }
    else if (!strncmp(k, "Shift+", 6)) { mod = SDL_KMOD_LSHIFT; k += 6; }
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = SDL_EVENT_KEY_DOWN;
    e.key.key = SDL_GetKeyFromName(k);
    e.key.mod = mod;
    e.key.down = true;
    SDL_PushEvent(&e);
    solta = e;
    solta.type = SDL_EVENT_KEY_UP;
    solta.key.down = false;
    solta_em = snes_frame_counter + 4;
    fprintf(stderr, "[teclas] quadro=%d %s\n", snes_frame_counter, nome);
}

/* ---- registro ---- */
static uint64_t agora_us(void) {
    return (uint64_t)((double)SDL_GetPerformanceCounter() * 1e6 / (double)SDL_GetPerformanceFrequency());
}

static void custo(void) {
    static uint8_t *buf;
    const size_t cap = RtlRollbackSnapshotBound();
    if (!buf && !(buf = malloc(cap))) return;
    const uint64_t a = agora_us();
    const size_t n = RtlRollbackSaveToMemory(buf, cap);
    const uint64_t b = agora_us();
    const bool ok = RtlRollbackLoadFromMemory(buf, n);
    const uint64_t c = agora_us();
    SnesStateDigestParts p;
    snes_state_digest_parts(&p);
    const uint64_t d = agora_us();
    fprintf(stderr, "[custo] quadro=%d bytes=%zu salvar_us=%llu carregar_us=%llu digest_us=%llu ok=%d\n",
            snes_frame_counter, n, (unsigned long long)(b - a), (unsigned long long)(c - b),
            (unsigned long long)(d - c), ok);
}

void mw_rede_quadro(void) {
    static FILE *log;
    static int ligado = -1, fork_em, mede;
    static uint64_t gasto;
    if (ligado < 0) {
        const char *arq = getenv("MW_NET_LOG"), *f = getenv("MW_NET_FORK"), *c = getenv("MW_NET_CUSTO");
        fork_em = f ? atoi(f) : -1;
        mede = c && atoi(c);
        /* Depois de uma partida o jogo reabre em outro processo: a revanche vai para <arq>.2 (mw_sala.c). */
        const char *r = getenv("MW_SALA_RODADA");
        char nome[1024];
        if (arq && r && atoi(r) > 1) { snprintf(nome, sizeof nome, "%s.%s", arq, r); arq = nome; }
        ligado = arq && *arq && (log = fopen(arq, "w")) != NULL;
        if (ligado)
            fprintf(log, "# quadro entradas wram vram cgram oam cpu apu ppu dma cart 1eb2 cam1x cam1y cam2x cam2y "
                         "confirmado episodios refeitos forks atraso t_us log_anterior_us\n");
    }
    teclas();
    /* Cada lado vê o robô do próprio controle (lugar na sala = porta); fora da rede, tela dividida.
     * MW_VERSUS_VISTA, dos testes, manda. */
    static int vista = -1;
    const char *fixa = getenv("MW_VERSUS_VISTA");
    const int v = snes_netplay_active() ? snes_netplay_local_slot() : -1;
    if ((!fixa || !*fixa) && v != vista) {
        mw_versus_vista(vista = v);
        fprintf(stderr, "[rede] quadro=%d vista=%d\n", snes_frame_counter, v);
    }
    static int fim = -1;
    if (fim < 0) {
        const char *r = getenv("MW_SALA_RODADA"), *q = getenv("MW_SALA_FIM");
        fim = r && atoi(r) > 1 && q ? atoi(q) : 0;
    }
    if (fim && snes_frame_counter == fim) {
        SDL_Event sai;
        memset(&sai, 0, sizeof sai);
        sai.type = SDL_EVENT_QUIT;
        SDL_PushEvent(&sai);
    }
    if (snes_frame_counter == fork_em) g_ram[0x1ffff] ^= 1;
    if (mede && snes_frame_counter % 100 == 0) custo();
    if (!ligado) return;
    const uint64_t t = agora_us();
    const int rede = snes_netplay_active();
    SnesStateDigestParts p;
    snes_state_digest_parts(&p);
    uint16_t oam[0x110];
    memcpy(oam, g_ppu->oam, sizeof g_ppu->oam);
    memcpy(oam + 0x100, g_ppu->highOam, sizeof g_ppu->highOam);
#define W(a) (g_ram[a] | g_ram[(a) + 1] << 8)
    fprintf(log, "%d %06x %08x %08x %08x %08x %08x %08x %08x %08x %08x %d %d %d %d %d %u %u %llu %u %d %llu %llu\n",
            snes_frame_counter, rede ? (unsigned)(snes_netplay_published_inputs() & 0xffffff) : 0u,
            crc32_compute(g_ram, 0x20000), crc32_compute((const uint8_t *)g_ppu->vram, sizeof g_ppu->vram),
            crc32_compute((const uint8_t *)g_ppu->cgram, sizeof g_ppu->cgram),
            crc32_compute((const uint8_t *)oam, sizeof oam),
            p.cpu, p.apu, p.ppu, p.dma, p.cart, W(0x1eb2), W(0x1e16), W(0x1e18), W(0x1e1a), W(0x1e1c),
            rede ? snes_netplay_rb_confirmed_through() : 0u, rede ? snes_netplay_rb_episode_count() : 0u,
            (unsigned long long)(rede ? snes_netplay_rb_resim_ticks() : 0u),
            rede ? snes_netplay_rb_desync_count() : 0u, rede ? snes_netplay_input_delay() : 0,
            (unsigned long long)t, (unsigned long long)gasto);
    gasto = agora_us() - t;
}

void mw_rede_foto(void) {
    static int ligado = -1;
    if (ligado < 0) ligado = getenv("MW_NET_FOTO") != NULL;
    /* O quadro refeito pelo rollback passa por aqui sem desenhar. */
    if (!ligado || !g_ppu->renderBuffer || !PpuPixelsRequested()) return;
    uint32_t h = 2166136261u;
    for (int y = 0; y < 224; y++) {
        const uint8_t *l = g_ppu->renderBuffer + (size_t)y * g_ppu->renderPitch + (size_t)g_ppu->extraLeftRight * 4;
        for (int x = 0; x < 1024; x++) h = (h ^ l[x]) * 16777619u;
    }
    fprintf(stderr, "[foto] quadro=%d img=%08x wram=%08x 1eb2=%d\n", snes_frame_counter, h,
            crc32_compute(g_ram, 0x20000), g_ram[0x1eb2] | g_ram[0x1eb3] << 8);
}
