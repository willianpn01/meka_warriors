#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "desktop/sdl_compat.h"
#include "host_paths.h"
#include "sha256.h"
#include "mw_identidade.h" /* gerado: cmake/identidade.cmake */
#include "mw_sala.h"

/* Declarados aqui: os cabeçalhos da rede puxam a recomp-net inteira. */
int rnet_lobby_connect(const char *ws_url);
const char *rnet_lobby_default_url(void);
const char *rnet_lobby_player_id(void);
const char *mw_traducao_arquivo(void); /* main.c */
extern int mw_menu_portugues, mw_menu_convidado; /* mw_menu_ptbr.cpp */

static void ambiente_poe(const char *nome, const char *valor) {
#ifdef _WIN32
    _putenv_s(nome, valor);
#else
    setenv(nome, valor, 1);
#endif
}

/* ---- identidade ----
 * O engine usa os 24 primeiros caracteres na versão anunciada ao servidor. Aqui: 16 da identidade do programa e 8 do
 * ptbr.mwpt em uso. Quem não tem o arquivo, ou tem outro, é recusado: a tradução muda a simulação. */
const char *__wrap_snesrecomp_netplay_build_digest(void) {
    static char id[65];
    if (id[0]) return id;
    char marca[9] = "00000000";
    const char *arq = mw_traducao_arquivo();
    FILE *f = arq ? fopen(arq, "rb") : NULL;
    if (f) {
        uint8_t *buf = malloc(1u << 22), h[32];
        const size_t n = buf ? fread(buf, 1, 1u << 22, f) : 0;
        if (n) {
            sha256_compute(buf, n, h);
            snprintf(marca, sizeof marca, "%02x%02x%02x%02x", h[0], h[1], h[2], h[3]);
        }
        free(buf);
        fclose(f);
    }
    snprintf(id, sizeof id, "%.16s%s%040d", MW_IDENTIDADE, marca, 0);
    fprintf(stderr, "[sala] identidade de rede %.16s, tradução %s\n", id, marca);
    return id;
}

/* ---- ambiente ---- */
void mw_sala_ambiente(void) {
    /* O menu on-line não precisa de porta aberta (ICE). UPnP e NAT-PMP ficam desligados; quem quiser o
     * redirecionamento automático do engine define RNET_HOST_RELAY_NO_ROUTER=0. */
    if (!getenv("RNET_HOST_RELAY_NO_ROUTER")) ambiente_poe("RNET_HOST_RELAY_NO_ROUTER", "1");
    const char *env = getenv("RNET_LOBBY_URL");
    char arq[1024], linha[256];
    if ((env && *env) || !snesrecomp_exe_dir_path("servidor.txt", arq, sizeof arq)) return;
    FILE *f = fopen(arq, "r");
    if (!f) return;
    while (fgets(linha, sizeof linha, f)) {
        char *s = linha;
        while (isspace((unsigned char)*s)) s++;
        if (!strncmp(s, "\xef\xbb\xbf", 3)) s += 3; /* o Bloco de Notas pode pôr */
        s[strcspn(s, " \t\r\n")] = 0;
        if (!*s || *s == '#') continue;
        if (!strncmp(s, "ws://", 5)) {
            ambiente_poe("RNET_LOBBY_URL", s);
            fprintf(stderr, "[sala] servidor de salas de servidor.txt: %s\n", s);
        } else
            fprintf(stderr, "[sala] servidor.txt: o endereço precisa começar com ws://\n");
        break;
    }
    fclose(f);
}

/* ---- callbacks do menu ----
 * O recomp-ui só abre salas on-line com login do Discord. No servidor público fica assim; num servidor próprio
 * (RNET_LOBBY_URL ou servidor.txt), que pode nem oferecer login, entra-se como convidado. */
static const RecompLauncherCNetplayCallbacks *s_base;
static RecompLauncherCNetplayCallbacks s_cb;

static bool servidor_publico(const char *url) {
    static const char nome[] = "netplay.retcomm.net";
    const char *s = strstr(url, "://");
    s = s ? s + 3 : url;
    for (size_t i = 0; i < sizeof nome - 1; i++)
        if (tolower((unsigned char)s[i]) != nome[i]) return false;
    const char c = s[sizeof nome - 1];
    return !c || c == ':' || c == '/' || c == '.';
}

static int convidado_conecta(void *ctx) { (void)ctx; return rnet_lobby_connect(rnet_lobby_default_url()); }
static int convidado_estado(void *ctx) { (void)ctx; return RECOMP_LAUNCHER_ACCOUNT_SIGNED_IN; }
static int nao(void *ctx) { (void)ctx; return 0; }
static void nao_muda_url(void *ctx, const char *url) { (void)ctx; (void)url; }

/* "Fulano's Lobby", o nome que o menu sugere, chega em português mesmo se o campo foi preenchido em inglês. */
static int cria(void *ctx, const char *nome, char *endereco, const char *senha, const RecompLauncherCSettings *cfg,
                int so_lan, int vagas) {
    char sala[64];
    const size_t n = nome ? strlen(nome) : 0;
    if (mw_menu_portugues && n > 8 && !strcmp(nome + n - 8, "'s Lobby")) {
        snprintf(sala, sizeof sala, "Sala de %.*s", (int)(n - 8), nome);
        nome = sala;
    }
    return s_base->create(ctx, nome, endereco, senha, cfg, so_lan, vagas);
}

/* Avisos que o servidor escreve no chat. */
static int chat_le(void *ctx, int i, RecompLauncherCNetplayChatMessage *m) {
    static const char *const frases[][2] = {
        {" has joined.", " entrou na sala."}, {" joined.", " entrou na sala."},
        {" has left.", " saiu da sala."}, {" left.", " saiu da sala."},
        {" was kicked.", " foi removido da sala."},
    };
    const int r = s_base->chat_get(ctx, i, m);
    if (!mw_menu_portugues || !m->is_system) return r;
    const size_t n = strlen(m->text);
    for (size_t k = 0; k < sizeof frases / sizeof *frases; k++) {
        const size_t f = strlen(frases[k][0]);
        if (n >= f && !strcmp(m->text + n - f, frases[k][0])) {
            snprintf(m->text + n - f, sizeof m->text - (n - f), "%s", frases[k][1]);
            break;
        }
    }
    return r;
}

int mw_sala_conectado(void) { return s_base && s_base->connected && s_base->connected(s_base->ctx); }

void mw_sala_menu(RecompLauncherCGameInfo *gi, RecompLauncherCSettings *ls) {
    if (!ls->netplay_player_name[0]) /* nunca o nome do usuário do sistema */
        snprintf(ls->netplay_player_name, sizeof ls->netplay_player_name, "%s", mw_menu_portugues ? "Jogador" : "Player");
    if (!gi->netplay) return;
    if (gi->netplay != &s_cb) s_base = gi->netplay;
    s_cb = *s_base;
    s_cb.set_lobby_url = nao_muda_url; /* o menu gravaria o endereço e ele passaria por cima de servidor.txt */
    if (s_base->create) s_cb.create = cria;
    if (s_base->chat_get) s_cb.chat_get = chat_le;
    mw_menu_convidado = !servidor_publico(rnet_lobby_default_url());
    if (mw_menu_convidado) {
        s_cb.connect = convidado_conecta;
        s_cb.account_state = convidado_estado;
        s_cb.account_available = nao; /* esconde a parte de conta */
        s_cb.account_handle = NULL;
        s_cb.account_username = NULL;
        s_cb.account_sign_out = NULL;
        s_cb.account_set_handle = NULL;
        s_cb.automatch_available = nao; /* exige conta */
    }
    gi->netplay = &s_cb;
}

/* ---- automação de teste ----
 * Entra no lugar da tela do menu (--wrap) e usa os mesmos callbacks que os botões. */
int __real_recomp_launcher_run_window(const char *titulo, RecompLauncherCSettings *io,
                                      const RecompLauncherCGameInfo *gi, const char *assets, const char *rom,
                                      char *saida, size_t tam);

static void espera_1(const RecompLauncherCNetplayCallbacks *cb) {
    cb->pump(cb->ctx);
    SDL_Delay(10);
}
#define ESPERA(cond, oque)                                                                  \
    do {                                                                                    \
        const Uint64 fim = SDL_GetTicks() + 30000;                                          \
        while (!(cond)) {                                                                   \
            if (SDL_GetTicks() > fim) {                                                     \
                fprintf(stderr, "[sala] FALHA: %s (erro=%s)\n", oque, cb->last_error(cb->ctx)); \
                exit(5);                                                                    \
            }                                                                               \
            espera_1(cb);                                                                   \
        }                                                                                   \
    } while (0)

static int acha_sala(const RecompLauncherCNetplayCallbacks *cb, const char *nome, RecompLauncherCNetplayLobby *out) {
    for (int i = 0; i < cb->list_count(cb->ctx); i++)
        if (cb->list_get(cb->ctx, i, out) && !strcmp(out->name, nome)) return 1;
    return 0;
}

/* 1 = sentou na sala; 0 = recusado (deixa o erro impresso). */
static int tenta_entrar(const RecompLauncherCNetplayCallbacks *cb, const char *nome, const char *senha) {
    RecompLauncherCNetplayLobby sala;
    char bind[64] = "0.0.0.0:7778";
    Uint64 pede = 0;
    cb->clear_last_error(cb->ctx);
    ESPERA((SDL_GetTicks() >= pede && (cb->request_list(cb->ctx), pede = SDL_GetTicks() + 500, 0)) ||
               acha_sala(cb, nome, &sala), "sala não apareceu na lista");
    fprintf(stderr, "[sala] na lista: \"%s\" senha=%d jogadores=%d/%d versão=%s\n", sala.name, sala.has_password,
            sala.player_count, sala.max_slots, sala.game_version);
    if (cb->join(cb->ctx, sala.lobby_id, senha, bind) != 0) {
        fprintf(stderr, "[sala] recusado na hora: %s\n", cb->last_error(cb->ctx));
        return 0;
    }
    ESPERA(cb->in_lobby(cb->ctx) || cb->last_error(cb->ctx)[0], "sem resposta ao entrar");
    if (cb->in_lobby(cb->ctx)) return 1;
    fprintf(stderr, "[sala] recusado: %s\n", cb->last_error(cb->ctx));
    return 0;
}

static void automatiza(const char *papel, RecompLauncherCSettings *io, const RecompLauncherCNetplayCallbacks *cb) {
    const char *nome = getenv("MW_SALA_NOME"), *senha = getenv("MW_SALA_SENHA"),
               *errada = getenv("MW_SALA_SENHA_ERRADA"), *jog = getenv("MW_SALA_JOGADOR"), *sair = getenv("MW_SALA_SAIR");
    if (!nome) nome = "Sala de teste";
    if (!senha) senha = "";
    io->player_src[0] = 1; /* teclado: é por onde o controle roteirizado entra */
    cb->set_player_name(cb->ctx, jog && *jog ? jog : io->netplay_player_name);
    cb->pump(cb->ctx);
    if (cb->connect(cb->ctx) != 0) {
        fprintf(stderr, "[sala] FALHA: conectar (%s)\n", cb->last_error(cb->ctx));
        exit(5);
    }
    ESPERA(rnet_lobby_player_id()[0], "o servidor de salas não respondeu");
    fprintf(stderr, "[sala] conectado a %s\n", rnet_lobby_default_url());
    if (!strcmp(papel, "criar")) {
        char endereco[64] = "0.0.0.0:7777";
        if (cb->create(cb->ctx, nome, endereco, senha, io, 0, 2) != 0) {
            fprintf(stderr, "[sala] FALHA: criar (%s)\n", cb->last_error(cb->ctx));
            exit(5);
        }
        ESPERA(cb->in_lobby(cb->ctx), "a sala não foi criada");
        fprintf(stderr, "[sala] sala criada: \"%s\"\n", nome);
        ESPERA(cb->member_count(cb->ctx) >= 2, "ninguém entrou");
        fprintf(stderr, "[sala] adversário entrou\n");
        if (sair && atoi(sair)) { /* o outro entra, sai e volta */
            ESPERA(cb->member_count(cb->ctx) < 2, "o adversário não saiu");
            fprintf(stderr, "[sala] adversário saiu\n");
            ESPERA(cb->member_count(cb->ctx) >= 2, "o adversário não voltou");
            fprintf(stderr, "[sala] adversário voltou\n");
        }
        ESPERA(cb->set_ready(cb->ctx, 1) == 0, "ficar pronto");
        ESPERA(cb->member_count(cb->ctx) >= 2 && cb->all_ready(cb->ctx), "o adversário não ficou pronto");
        if (cb->request_start(cb->ctx, io) != 0) {
            fprintf(stderr, "[sala] FALHA: começar (%s)\n", cb->last_error(cb->ctx));
            exit(5);
        }
    } else {
        if (errada) {
            if (tenta_entrar(cb, nome, errada)) {
                fprintf(stderr, "[sala] FALHA: a senha errada foi aceita\n");
                exit(5);
            }
            fprintf(stderr, "[sala] senha errada recusada\n");
        }
        if (!tenta_entrar(cb, nome, senha)) {
            fprintf(stderr, "[sala] FALHA: não entrou\n");
            exit(6);
        }
        fprintf(stderr, "[sala] entrou\n");
        if (sair && atoi(sair)) {
            for (int i = 0; i < 100; i++) espera_1(cb);
            cb->leave(cb->ctx);
            for (int i = 0; i < 100; i++) espera_1(cb);
            fprintf(stderr, "[sala] saiu; entrando de novo\n");
            if (!tenta_entrar(cb, nome, senha)) exit(6);
        }
        ESPERA(cb->set_ready(cb->ctx, 1) == 0, "ficar pronto");
    }
    ESPERA(cb->launch_pending(cb->ctx) || cb->last_error(cb->ctx)[0], "a partida não começou");
    ESPERA(cb->fill_launch(cb->ctx, &io->netplay_launch), "dados da partida");
    cb->clear_launch_pending(cb->ctx);
    io->netplay_launch.enabled = 1;
    fprintf(stderr, "[sala] começando: lugar=%d rollback=%d atraso=%d ice_hub=%d\n", io->netplay_launch.local_slot,
            io->netplay_launch.rollback, io->netplay_launch.input_delay, io->netplay_launch.transport_ice_hub);
}

int __wrap_recomp_launcher_run_window(const char *titulo, RecompLauncherCSettings *io,
                                      const RecompLauncherCGameInfo *gi, const char *assets, const char *rom,
                                      char *saida, size_t tam) {
    const char *papel = getenv("MW_SALA");
    if (!papel || !*papel)
        return __real_recomp_launcher_run_window(titulo, io, gi, assets, rom, saida, tam);
    static char rodada_txt[16];
    const char *r = getenv("MW_SALA_RODADA"), *n = getenv("MW_SALA_RODADAS");
    const int rodada = (r ? atoi(r) : 0) + 1;
    if (rodada > (n ? atoi(n) : 1)) {
        fprintf(stderr, "[sala] voltou ao menu depois da partida\n");
        return 1; /* sair */
    }
    snprintf(rodada_txt, sizeof rodada_txt, "%d", rodada);
    ambiente_poe("MW_SALA_RODADA", rodada_txt); /* o jogo reabre em outro processo depois da partida */
    if (!gi->netplay || !rom) {
        fprintf(stderr, "[sala] FALHA: sem rede ou sem ROM\n");
        exit(5);
    }
    automatiza(papel, io, gi->netplay);
    snprintf(saida, tam, "%s", rom);
    return 0; /* jogar */
}
