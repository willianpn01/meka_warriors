/* Multiplayer do nosso port; só entra com -DMW_NETPLAY=ON. Os instrumentos de teste não fazem nada sem as variáveis.
 *   MW_NET_ROTEIRO=<arq>  controle local na partida em rede ("quadro [N:]BOTÕES", só as linhas deste assento)
 *   MW_NET_LOG=<arq>      uma linha por quadro executado, inclusive os refeitos pelo rollback
 *   MW_NET_FORK=<quadro>  controle negativo: altera um byte da WRAM só neste lado
 *   MW_NET_TECLAS="quadro:Tecla,..."  aperta teclas (ex.: 3300:Ctrl+R,3400:F11)
 *   MW_NET_FOTO=1        depois de cada desenho, soma da imagem 256x224 e da WRAM no stderr
 *   MW_NET_CUSTO=1        fora da rede: mede salvar, carregar e conferir o estado */
#pragma once
#include <stdbool.h>
void mw_rede_inicia(void); /* depois de SnesInit, antes de a rede começar */
bool mw_rede_idioma(bool local); /* a cada quadro: que idioma o texto do jogo deve usar */
void mw_rede_quadro(void); /* chamar imediatamente antes de cada RtlRunFrame */
void mw_rede_foto(void); /* depois de desenhar o quadro */
