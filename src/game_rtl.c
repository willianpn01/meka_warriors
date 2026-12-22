/*
 * Metal Warriors — per-game runtime glue.
 *
 * THIS FILE IS THE PORT. Everything else the scaffold produced is layout,
 * build wiring, and packaging; this is where the actual work happens.
 *
 * The framework does not, and cannot, drive an arbitrary SNES game on its
 * own. Two responsibilities always land on the game host:
 *
 *   1. Deciding what "one frame" means for THIS title, and returning from
 *      run_frame() at that boundary. A real ROM's reset vector never
 *      returns — it enters a main loop that waits on vblank — so somebody
 *      has to choose the yield point.
 *   2. Delivering NMI/IRQ at the hardware edge (see
 *      snesrecomp/docs/FRAME_MODEL_HOSTS.md).
 *
 * A new port starts on the framework's beam-aligned driver
 * (runner/src/beam_frame_driver.h): one frame is one PPU field, cut at the
 * beam's vblank edge; interrupts -- raster splits and a coprocessor's IRQ
 * line -- are taken where the beam latches them; parked time still runs the
 * beam, APU and coprocessors; and the field is rasterized from the raster
 * journal with real HDMA. It is the framework's, so a fix to it reaches this
 * port on a submodule pull.
 *
 * This file used to hold its own copy of a simpler driver: frames measured
 * from wherever the CPU last stopped, NMI delivered at an arbitrary beam
 * position, the field drawn with end-of-frame register state. A game that
 * uploads in vblank between INIDISP=$80 and $0F flickered black, and one
 * that chains raster splits fell apart. Replace these calls only for what
 * the driver does not do; MetalWarriorsSNESRecomp's src/mw_rtl.c and
 * GundamWingEndlessDuelSNESRecomp's src/game_rtl.c are developed examples of
 * title-specific drivers.
 */

#include "game_rtl.h"

#include "beam_frame_driver.h"
#include "config.h"
#include "mw_widescreen.h"
#include "mw_versus.h"
#ifdef MW_NETPLAY
#include "mw_rede.h"
#else
#define mw_rede_foto() ((void)0)
#endif

void GameRunOneFrame(void)
{
    mw_ws_enable(g_config.widescreen);
    mv_enable();
    snes_beam_frame_driver_run_frame();
}

void GameDrawPpuFrame(void)
{
    static unsigned frame;
    frame++;
    /* extraLeftRight vem da largura pedida em prepare_frame (main.c); 0 = 4:3. */
    if (!g_config.widescreen || !g_ppu->extraLeftRight) {
        if (mv_vista() >= 0) mw_versus_draw(frame - 1);
        else snes_beam_frame_driver_draw_ppu_frame();
        mw_rede_foto();
        return;
    }
    mw_ws_frame(frame - 1);
    if (mv_vista() >= 0 && mw_w(0x1eb2)) mw_versus_draw(frame - 1);  /* no versus o widescreen fica em 4:3 */
    else if (!mw_ws_dump(frame - 1)) mw_ws_draw();
    mw_rede_foto();
}

static void GameStateLoaded(uint32_t version)
{
    snes_beam_frame_driver_state_loaded(version);
    if (g_config.widescreen) mw_ws_forget();
    mv_forget();
}

void GameSessionReset(void)
{
    /* Rematch / soft-return: clear anything that must not survive a new
     * session. recomp-ai-rules/NETPLAY.md §3 — sticky state that "has always
     * been fine" is the usual desync culprit, because single-player never
     * re-enters the boot path twice in one process. */
    snes_beam_frame_driver_reset();
}

const RtlGameInfo kGameInfo = {
    .title = "metalwarriors",
    .initialize = NULL,
    .run_frame = &GameRunOneFrame,
    .draw_ppu_frame = &GameDrawPpuFrame,
    .save_name_prefix = "save",
    .session_reset = &GameSessionReset,
    .hardware_reset = &GameSessionReset,
    .state_save_extra = &snes_beam_frame_driver_state_save,
    .state_load_extra = &snes_beam_frame_driver_state_load,
    .on_state_loaded = &GameStateLoaded,
    .snapshot_guard_identity = &snes_beam_frame_driver_state_identity,
    .snapshot_preflight = &snes_beam_frame_driver_state_preflight,
};
