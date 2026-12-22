/* Menu de estados (F11), rebobinar (F12) e avisos de salvar/carregar em português. O CMakeLists.txt inclui este arquivo
 * antes de snes_savestate_menu.c e snes_rewind.c: as chamadas de texto passam por aqui, sem mexer no submódulo. */
#ifndef MW_AVISOS_H
#define MW_AVISOS_H
#include <stdint.h>
#include "snes_overlay_draw.h"
#include "snes_osd.h"

void mw_avisos_texto(uint32_t *dst, int largura, int altura, int x, int y, const char *s, uint32_t cor, int escala);
void mw_avisos_push(const char *msg, int ms);
void mw_avisos_vaga(int vaga, int qual);  /* 0 salvo, 1 carregado, 2 vazio */

#define snes_ovl_draw_text mw_avisos_texto
#define snes_osd_push mw_avisos_push
#define snes_osd_push_slot_saved(n) mw_avisos_vaga(n, 0)
#define snes_osd_push_slot_loaded(n) mw_avisos_vaga(n, 1)
#define snes_osd_push_slot_empty(n) mw_avisos_vaga(n, 2)
#endif
