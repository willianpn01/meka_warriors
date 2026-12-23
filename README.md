# Metal Warriors para PC

Versão nativa de **Metal Warriors** (Super Nintendo, USA) para Linux e Windows, feita sobre o
[snesrecomp](https://github.com/RetroPortingToolKit/snesrecomp). Projeto de fã, sem fins comerciais e sem ligação com os donos do jogo.

> **A ROM não está aqui e não será fornecida.** Você precisa da sua própria cópia do jogo. O código gerado a partir dela também
> fica fora do repositório.

## O que tem
- Campanha e versus para 2 jogadores no mesmo PC
- Versus on-line com rollback: cada jogador vê a própria tela (em teste)
- 16:9 opcional na campanha, filtros de imagem, save states e rebobinar
- Menu em inglês e português. Os textos do jogo em português dependem do arquivo `ptbr.mwpt`, que não está no repositório

## ROM aceita
Só a versão americana (`metal_warriors_usa.sfc`, 2 MB). O programa recusa qualquer outra.

| | |
|---|---|
| CRC32 | `f2ab92d4` |
| SHA-256 | `0d7f875877fe856066cfb39b4ecdbbe7d48393a75770720876c94419f809bb1c` |

## Compilar no Linux
Precisa de git, CMake, Ninja, Python 3, um compilador C/C++ e as bibliotecas de desenvolvimento do SDL3.

```sh
git clone --recursive https://github.com/willianpn01/meka_warriors.git
cd meka_warriors
bash tools/regen.sh --rom /caminho/metal_warriors_usa.sfc
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DMW_NETPLAY=ON -DSNESRECOMP_NET_ICE=ON
cmake --build build
./build/MetalWarriorsSNESRecomp
```

O menu pede a ROM na primeira vez. Sem as duas últimas opções do `cmake`, o jogo fica sem o modo on-line.
O programa para Windows é compilado a partir do Linux, com MinGW-w64 (`cmake/mingw-w64.cmake`).

## Jogar on-line
**Jogar em rede > Jogar on-line**: um cria a sala, o outro entra nela, e quem criou aperta Jogar. O servidor público pede login do
Discord. Para usar um servidor próprio, crie `servidor.txt` ao lado do programa com uma linha: `ws://ENDEREÇO:8765`.

Os dois precisam da mesma versão do jogo e do mesmo `ptbr.mwpt` (ou nenhum dos dois com ele); senão a sala recusa a entrada.
Usem cópias da mesma origem: uma compilada em outro PC pode ser recusada, mesmo sendo da mesma versão.

## Limites conhecidos
- O modo on-line ainda não foi testado pela internet, nem num Windows de verdade (só no Wine).
- Em alguns roteadores a conexão direta entre os jogadores pode falhar.
- O 16:9 ainda não foi conferido na campanha inteira. O versus é sempre 4:3.

## Pastas
| | |
|---|---|
| `src/` | código do port |
| `recomp/` | configuração da análise da ROM |
| `src/gen/` | código gerado da sua ROM; nunca vai para o git |
| `snesrecomp/`, `recomp-ui/` | motor e menu (submódulos) |

## Licença
O código deste projeto segue a licença em `LICENSE` (PolyForm Noncommercial). O motor tem termos próprios: `snesrecomp/LICENSE`,
`snesrecomp/PERMISSIONS.md` e `snesrecomp/THIRD_PARTY_ATTRIBUTION.md`. Nada disso cobre o jogo original.
