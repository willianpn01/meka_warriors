/*
 * Metal Warriors — desktop host shim.
 *
 * Identity and hooks, nothing else. The host itself is the framework's
 * (snesrecomp/runner/src/desktop/host_main.h): the pre-boot launcher, ROM
 * resolution and digest checks, config.ini and keybinds.ini, the window and
 * the SDL / OpenGL presenters, audio, gamepads, the in-game save-state
 * browser and rewind filmstrip, the OSD, the pacing clock, crash handlers and
 * the post-mortem report, mod packages, Generate & rebuild, and the netplay
 * barrier when the project is built with it. A fix there reaches this
 * project on a submodule pull; nothing in this file needs to change for it.
 *
 * This file used to BE the host -- a ~700-line copy made at scaffold time --
 * so every project scaffolded before a fix kept the bug. Two ports of the
 * same game, a week apart, had different hosts.
 *
 * Nothing here ever ships a ROM. The player supplies one; the host makes
 * that easy (launcher, then positional argument, then a copy beside the
 * executable, then the rom.cfg cache, then a file picker) and checks what it
 * is handed against the digests in rom_identity.txt.
 *
 * Grow this file only with what is specific to THIS title: a custom
 * presenter (prepare_frame / draw_frame), an SPC player, a pacing rule
 * (keep_pacing_debt), a Mods provider. See SnesDesktopHostGame for the
 * complete list of hooks and what each is for.
 */

#include "host_main.h"
#include "game_rtl.h"
#include <stdlib.h>
#include "config.h"
#ifdef RECOMP_LAUNCHER
#include "recomp_launcher.h"
#endif
#include "default_config.h"
#include "host_paths.h"
#include "mw_ptbr.h"
#ifdef MW_NETPLAY
#include "mw_rede.h"
#include "mw_sala.h"
#endif

void ChangeWindowScale(int scale_step);  /* do host do engine, sem cabeçalho */
#include "snesrecomp_rom_identity.h"  /* generated from rom_identity.txt */

#ifndef __ANDROID__
#define SDL_MAIN_HANDLED 1
#endif
#include "desktop/sdl_compat.h"
#ifdef __ANDROID__
/* SDLActivity loads libmain.so and dlsyms its SDL_main. */
#define main SDL_main
#endif

#ifndef SNES_GAME_VERSION
#define SNES_GAME_VERSION "dev"
#endif

/* Largura do quadro: 256 (original) ou 256 + 2 * MW_WS_SIDE (16:9 com pixels 7:6). Decidida a cada quadro,
 * então a troca no menu vale com a partida aberta. */
static int FrameWidth(void) { return g_config.widescreen ? 256 + 2 * MW_WS_SIDE : 256; }

static int WindowBaseWidth(int frame_w)
{
    (void)frame_w;  /* ao criar a janela o engine ainda diz 256 */
    return (FrameWidth() * 5 + 2) / 4;
}

static void PrepareFrame(int drawable_w, int drawable_h, int *frame_w, int *frame_h)
{
    static int last;
    (void)drawable_w; (void)drawable_h;
    *frame_w = FrameWidth();
    *frame_h = 224;
    /* Trocou durante a partida: a janela acompanha, salvo se o jogador fixou o tamanho no config.ini. */
    if (last && last != *frame_w && !(g_config.window_width && g_config.window_height)) ChangeWindowScale(0);
    last = *frame_w;
}

/* ---- idioma ----
 * A tradução é um arquivo ao lado do programa (ptbr.mwpt); sem ele só há inglês e o menu não mostra a opção. A escolha
 * fica em idioma.txt, também ao lado. MW_PTBR=<arquivo> usa esse arquivo e abre em português; MW_PTBR= (vazio) desliga
 * tudo, como nos testes. */
static bool s_portugues;
extern int mw_avisos_portugues;  /* mw_avisos.c */

static const char *TraducaoArquivo(void)
{
    static char ao_lado[1024];
    const char *env = getenv("MW_PTBR");
    if (env) return *env ? env : NULL;
    if (!snesrecomp_exe_dir_path("ptbr.mwpt", ao_lado, sizeof ao_lado)) return NULL;
    FILE *f = fopen(ao_lado, "rb");
    if (!f) return NULL;
    fclose(f);
    return ao_lado;
}

#ifdef MW_NETPLAY
const char *mw_traducao_arquivo(void) { return TraducaoArquivo(); }  /* entra na identidade de rede */
#endif

static void IdiomaLe(void)
{
    char arq[1024], txt[8] = "";
    if (!TraducaoArquivo()) return;
    if (getenv("MW_PTBR")) { s_portugues = true; return; }
    if (!snesrecomp_exe_dir_path("idioma.txt", arq, sizeof arq)) return;
    FILE *f = fopen(arq, "r");
    if (!f) return;
    s_portugues = fgets(txt, sizeof txt, f) && !strncmp(txt, "pt-BR", 5);
    fclose(f);
}

/* Diagnóstico: MW_WS_TOGGLE=<n> alterna o widescreen a cada n quadros, para testar a troca sem o menu. */
static void BeforeRunFrame(void)
{
    static int every = -1, n;
    if (every < 0) { const char *v = getenv("MW_WS_TOGGLE"); every = v ? atoi(v) : 0; }
    if (every > 0 && ++n % every == 0) g_config.widescreen = !g_config.widescreen;
#ifdef MW_NETPLAY
    mw_pt_idioma(mw_rede_idioma(s_portugues));
#else
    mw_pt_idioma(s_portugues);
#endif
    mw_avisos_portugues = s_portugues;
#ifdef MW_NETPLAY
    mw_rede_quadro();
#endif
}

static void AfterConfig(void)
{
    IdiomaLe();
    /* Sem a chave no arquivo, o engine ligaria o widescreen sozinho. Aqui o padrão é 4:3. */
    if (!ConfigHasWidescreen()) g_config.widescreen = false;
    /* O padrão do engine (60 x 6 quadros) não existe no menu, que o trocaria por 50 x 15. 50 x 8 existe e guarda
     * quase o mesmo tempo (400 quadros contra 360). */
    if (g_config.rewind_depth == 60 && g_config.rewind_interval == 6) {
        g_config.rewind_depth = 50;
        g_config.rewind_interval = 8;
    }
}

#ifdef RECOMP_LAUNCHER
/* O menu tem uma linha só de proporção; o 16:9 entra nela. No config.ini continuam duas chaves: Widescreen e
 * DisplayAspect. Com 16:9, a forma do pixel é sempre a de 4:3. */
static const struct { const char *label; int aspect, wide; } kPictures[] = {
    {"4:3 (Original)", kSnesDisplayAspect_Crt4x3, 0},
    {"16:9 (Widescreen)", kSnesDisplayAspect_Crt4x3, 1},
    {"8:7 (Square pixels)", kSnesDisplayAspect_SquarePixels8x7, 0},
    {"1:1 (Square frame)", kSnesDisplayAspect_SquareFrame1x1, 0},
};
enum { kNumPictures = sizeof kPictures / sizeof *kPictures };

const char *const kMwIdiomas[2] = {"English", "Português (Brasil)"};
extern int mw_menu_portugues;  /* mw_menu_ptbr.cpp */

static void LauncherOpen(RecompLauncherCGameInfo *gi, RecompLauncherCSettings *ls)
{
    static const char *labels[kNumPictures];
    int pick = 0;
    for (int i = 0; i < kNumPictures; i++) {
        labels[i] = kPictures[i].label;
        if (g_config.widescreen ? kPictures[i].wide : !kPictures[i].wide && kPictures[i].aspect == g_config.display_aspect)
            pick = i;
    }
#ifdef RECOMP_LAUNCHER_HAS_SNES_DISPLAY_ASPECT
    gi->has_snes_display_aspect = 0;  /* senão o menu leria e gravaria este índice como DisplayAspect */
#endif
    gi->aspect_labels = labels;
    gi->num_aspect_labels = kNumPictures;
    gi->aspect_setting_label = "Picture";
    gi->aspect_setting_help =
        "4:3 is the original picture. 16:9 shows more of the stage on both sides in one-player missions; "
        "menus, cutscenes and HEAD TO HEAD stay in 4:3.";
    ls->aspect_index = pick;
    if (TraducaoArquivo()) {
        gi->language_labels = kMwIdiomas;
        gi->num_languages = 2;
        ls->language_index = mw_menu_portugues = s_portugues;
    }
#ifdef MW_NETPLAY
    mw_sala_menu(gi, ls);
#endif
}

/* Antes de o host gravar as escolhas. */
static void LauncherClosed(RecompLauncherCSettings *ls)
{
    const int i = ls->aspect_index >= 0 && ls->aspect_index < kNumPictures ? ls->aspect_index : 0;
    g_config.widescreen = kPictures[i].wide != 0;
    ls->aspect_index = kPictures[i].aspect;
    const bool pt = TraducaoArquivo() && ls->language_index == 1;
    char arq[1024];
    if (pt != s_portugues && !getenv("MW_PTBR") && snesrecomp_exe_dir_path("idioma.txt", arq, sizeof arq)) {
        FILE *f = fopen(arq, "w");
        if (f) { fputs(pt ? "pt-BR\n" : "en\n", f); fclose(f); }
    }
    s_portugues = pt;  /* o jogo troca no quadro seguinte (BeforeRunFrame) */
}
#endif

static int PrepareRom(uint8_t **rom, size_t *size, const char *path)
{
    const char *arq = TraducaoArquivo();
    (void)path;
    if (arq && !mw_pt_carrega(rom, size, arq))
        fprintf(stderr, "[ptbr] arquivo de tradução não serve: %s; seguindo em inglês\n", arq);
    return 1;
}

static const SnesDesktopHostGame kGameHost = {
    .display_name        = "Metal Warriors",
    .window_title        = "Metal Warriors",
    .region              = SNESRECOMP_ROM_REGION,
    .rom_file            = SNESRECOMP_ROM_FILE,
    .expected_sha256_hex = SNESRECOMP_ROM_EXPECTED_SHA256,
    .expected_crc32_hex  = SNESRECOMP_ROM_EXPECTED_CRC32,
    .game_id             = SNESRECOMP_ROM_GAME_ID,
    .build_version       = SNES_GAME_VERSION,
    .game_info           = &kGameInfo,
    .num_players         = 2,
    .default_config_ini  = kDefaultConfig,
    .after_config        = AfterConfig,
    .before_run_frame    = BeforeRunFrame,
    /* Widescreen: opção do jogador, 4:3 por padrão. */
    .native_widescreen   = 1,
    .prepare_rom         = PrepareRom,
    .prepare_frame       = PrepareFrame,
#ifdef MW_NETPLAY
    .on_machine_ready    = mw_rede_inicia,
    /* 1,5 s (o padrão) derruba a partida num engasgo de internet doméstica. */
    .netplay_peer_timeout_ms = 5000,
#endif
    .window_base_width   = WindowBaseWidth,
    /* Menu: o mesmo durante a partida (Ctrl+L ou Select+L3), filtros, proporção e rewind. */
    .in_game_launcher    = 1,
    .shader_supported    = 1,
    .display_aspect_supported = 1,
    .rewind_settings     = 1,
    /* O buffer do engine (1 MiB) não comporta o estado deste jogo (1,2 MB): a opção se desligaria sozinha. */
    .run_ahead_unsupported = 1,
#ifdef RECOMP_LAUNCHER
    .configure_launcher_settings = LauncherOpen,
    .launcher_closed     = LauncherClosed,
#endif
    /* Battery-backed SRAM shows the launcher's SAVES panel. Leave NULL for a
     * title without one. The path is exe-relative. */
    .sram_path           = "saves/save.srm",
};

#ifndef __ANDROID__
#undef main   /* desktop: keep plain main() even if SDL_main.h remapped it */
#endif
int main(int argc, char **argv)
{
#ifdef MW_NETPLAY
    mw_sala_ambiente();
#endif
    return snesrecomp_desktop_main(&kGameHost, argc, argv);
}
