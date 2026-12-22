/* Salas on-line do nosso port (só com -DMW_NETPLAY=ON): identidade, servidor, portas do roteador e o que muda nos
 * callbacks do menu. Automação de teste, inerte sem MW_SALA:
 *   MW_SALA=criar|entrar      faz pelo menu (mesmos callbacks) sem desenhar a tela e começa a partida
 *   MW_SALA_NOME, MW_SALA_SENHA, MW_SALA_JOGADOR
 *   MW_SALA_SENHA_ERRADA=<s>  (entrar) tenta esta antes e exige a recusa
 *   MW_SALA_SAIR=1            nos dois lados: o convidado entra, sai e volta antes da partida
 *   MW_SALA_RODADAS=<n>       depois da n-ésima partida o programa sai em vez de abrir outra sala
 *   MW_SALA_FIM=<quadro>      (2ª rodada em diante) fecha o jogo nesse quadro */
#pragma once
#include "recomp_launcher.h"

/* Antes de tudo no main(): servidor.txt e UPnP/NAT-PMP desligados. */
void mw_sala_ambiente(void);
/* Depois que o host montou gi->netplay. */
void mw_sala_menu(RecompLauncherCGameInfo *gi, RecompLauncherCSettings *ls);
