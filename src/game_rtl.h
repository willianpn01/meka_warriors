#ifndef GAME_RTL_H
#define GAME_RTL_H

#include "common_cpu_infra.h"

/* One frame of Metal Warriors. See game_rtl.c — this is the port. */
void GameRunOneFrame(void);
void GameDrawPpuFrame(void);
void GameSessionReset(void);

/* Widescreen: pixels a mais por lado. 340x224 = 16:9. */
#define MW_WS_SIDE 42

extern const RtlGameInfo kGameInfo;

#endif /* GAME_RTL_H */
