# Leitura antecipada no cache de blocos (patch 0010, proposta 0.2.6)

**Estado:** implementado e medido em imagem de disco em 14/12/2026, branch `leitura-antecipada`. **Não instalado**, sem commit,
`VERSAO` continua 0.2.5 e `VERSAO_KEXT` 0.1.3 (o kext não muda). Plano e decisão: [`../planos/LEITURA_ANTECIPADA_2026-12-10.md`](../planos/LEITURA_ANTECIPADA_2026-12-10.md).

## O problema

Copiando um arquivo de 222 GB do "Filmes" (SSD USB) a leitura pelo NTFS Oficial ficou em ~256 MB/s contra 326 MB/s do disco direto
(10/12/2026). A leitura de 1 MiB ou mais fora do cache ia direto ao disco, segurando a trava, um pedido por vez: o disco ficava
parado enquanto o FUSE entregava o pedido anterior. O Tuxera tem uma thread de leitura antecipada (`PrefetchLoop`, REA, driver 27.0.1).

## O que mudou (patch `driver/patches/0010-leitura-antecipada.patch`)

Arquivos: `cache_blocos_antecipada.c` (novo, ~320 linhas) e pequenas mudanças em `cache_blocos.c`, `cache_blocos_paginas.c`,
`cache_blocos.h`, `cache_blocos_interno.h` e `Makefile.am` da `libntfs-3g`.

- **Fluxos:** `ant_fluxo_pedido` guarda até 4 sequências (um pedido que começa onde o anterior terminou, 3 vezes seguidas). Pedido
  menor que 64 KiB não conta (metadado e torrent não disparam nada).
- **Buffers à parte:** até 12 buffers de 8 MiB, fora dos 32 blocos de 16 MiB, para a cópia de um filme não expulsar MFT e índices.
- **Thread própria** (`ant_leitor`): lê 3 buffers (24 MiB) à frente de cada sequência. O `pread` é feito **sem a trava**; o buffer
  fica `ANT_LENDO` e quem precisa dele espera a condição `ant_pronto`. Buffer inteiramente consumido volta a ficar livre.
- **Onde a trava está:** `cache_blocos_ler` e `cache_blocos_gravar` seguem segurando a trava única; só a thread solta durante o `pread`.
- **Invalidação:** `cache_blocos_gravar` chama `ant_invalidar` a cada pedaço, junto da cópia para o bloco e na mesma tomada da trava.
  Buffer pronto vira livre; buffer em leitura é marcado `invalido` e a thread o descarta ao terminar (o disco pode ter sido lido
  antes da gravação). Trecho coberto por bloco do cache com página suja ou em descarga **não é adiantado** (o disco ainda tem o dado
  velho e a gravação anterior não passaria mais por `ant_invalidar`).
- **Só se entrega buffer onde não há bloco do cache:** o bloco manda (pode ter página suja).
- **Erro:** falha na antecipação libera o buffer, anota o trecho (não tenta de novo até a sequência passar dele) e não vira erro do
  cache; o pedido real lê do disco e recebe o erro real.
- **fork:** o gancho `pthread_atfork` já travava e descarregava tudo; no filho `ant_no_filho` zera os buffers "lendo" (a thread ficou no
  pai) e recria as condições. **Desmontar:** `cache_blocos_destruir` acorda e espera a thread (`ant_parar`). **Fim do disco:** o último
  buffer é cortado no tamanho do disco; sem tamanho conhecido a antecipação fica desligada.
- **Chave:** `NTFSOFICIAL_LEITURA_ANTECIPADA=0` desliga, `=1` liga; sem a variável vale `ANT_LIGADA_PADRAO` (1).

## Testes (escritos antes; `bash scripts/testar-cache-blocos.sh`)

`driver/testes/teste_leitura_antecipada.c` (ganchos `cache_blocos_teste_antecipada` e `cache_blocos_teste_leitura`, só na compilação de
teste, deixam o teste parar a thread no ponto exato da corrida). Casos: 1 sequencial com passos de 1 MiB, 128 KiB e 300000 bytes e a
variável desligando; 2 gravação no trecho adiantado (buffer pronto e buffer em leitura, com e sem `fsync`); 3 página em descarga;
4 erro na antecipação e erro real; 5 fim do disco; 6 `fork` com buffer em leitura; 7 destruir com antecipação em andamento; 8 dois
fluxos e blocos de metadados preservados (zero leituras de disco para reler 10 blocos depois de 100 MiB de cópia); 9 mistura
aleatória de gravações e sequências contra a cópia da memória.

- **Antes (só com a 0009, `-DSEM_ANTECIPADA`):** 13 falhas, todas "nada veio da antecipação" / "a thread não estava lendo": os casos
  de dado não tinham como pegar o erro porque a antecipação não existia (sem cobertura).
- **Depois:** `teste_cache_blocos` (0009) e `teste_leitura_antecipada` terminam em `TUDO CERTO`; também com
  `SANITIZAR=address` (AddressSanitizer + UBSan). ThreadSanitizer (`-fsanitize=thread`, com `TSAN_OPTIONS=die_after_fork=0` porque o TSan não aceita criar thread depois do `fork`): todos os casos passam e só
  aparecem 2 avisos, os dois nas variáveis de gancho do próprio teste (o teste as troca enquanto a thread lê); nenhum no código do driver.
- **Estragado de propósito** (cópia em `scratchpad/ntfs-estragado`, apagada depois): tirando a linha `ant_invalidar(c, p, parte)` de
  `cache_blocos_gravar`, falharam os 4 casos de gravação no trecho ("depois da gravação: leitura em 9437184 devolveu dado
  diferente", o dado velho) e a mistura aleatória. Tirando também o `ant_sujo` (trecho sujo ou em descarga), falhou o caso 3
  ("trecho que estava em descarga: leitura em 27262976"). Com o código certo, todos passam.

## Medição

Imagem de 6 GB (`hdiutil`, GPT, NTFS criado pelo `mkntfs` do projeto) no SSD interno; driver `lowntfs-3g` x86_64 compilado à parte
(não instalado) e montado como usuário em `/dev/rdisk10s2` (raw, síncrono, como o instalado); com e sem
`NTFSOFICIAL_LEITURA_ANTECIPADA`, **pares alternados** (sem/com, com/sem), desmontando e montando entre as etapas. A máquina
estava com carga de outros programas (o "disco" caiu para ~35 MB/s em alguns momentos, nas duas colunas); por isso: mediana e todos
os números.

**Leitura sequencial** (`dd bs=1m` de arquivo de 2 GiB gravado antes; 6 pares):

| Par | sem (MB/s) | com (MB/s) |
|---|---|---|
| 1 | 34,3 | 294,2 |
| 2 | 205,5 | 295,3 |
| 3 | 38,2 | 40,4 (os dois lentos: fase de carga) |
| 4 | 152,3 | 306,9 |
| 5 | 39,6 | 276,9 |
| 6 | 94,7 | 299,3 |
| **mediana** | **67** | **295** |

Primeira medição (arquivo de 4 GiB, 3 rodadas, ordem alternada): sem 118,3 / 133,1 / 82,1; com 331,0 / 267,5 / 86,6 (a rodada 3 foi
da fase de carga). Cópia do volume para o SSD interno com `cp`: mediana sem 33, com 84 MB/s (limitada pelo destino na fase lenta;
só indicativa). Arquivo conferido com `cmp` (igual à origem).

**Gravação** (`cp` + `sync` de 1 GiB; 5 pares) e **arquivos pequenos** (3.000 arquivos de 1 a 64 KB; 5 pares):

| | sem (mediana) | com (mediana) | todos os valores sem / com |
|---|---|---|---|
| Gravar 1 GiB (MB/s) | 157 | 176 | 293 · 234 · 157 · 120 · 119 / 303 · 235 · 176 · 108 · 129 |
| Copiar 3.000 arquivos (s) | 5,97 | 5,62 | 5,29 · 6,91 · 4,74 · 6,64 · 5,97 / 5,83 · 5,62 · 6,47 · 5,29 · 4,91 |
| Ler tudo, `tar` (s) | 2,28 | 2,50 | 2,14 · 2,30 · 2,17 · 2,35 · 2,28 / 2,50 · 3,52 · 2,50 · 2,66 · 2,28 |
| Apagar (s) | 0,77 | 1,00 | 1,16 · 0,60 · 0,58 · 0,77 · 0,96 / 1,04 · 1,00 · 0,57 · 1,39 · 0,90 |

No `tar` e no apagar a mediana "com" é um pouco maior, mas dentro do ruído (os mesmos valores "sem" oscilam de 2,14 a 2,35 e de 0,58 a
1,16). Conferido o mecanismo: um build de diagnóstico mostrou **0 disparos da antecipação** durante o `tar` dos 3.000 arquivos (os pedidos
são menores que 64 KiB), então não há o que possa atrasar. Repetindo só o `tar` 3 vezes por modo: sem 2,01 · 2,01 · 1,77; com 13,69
(pico de carga) · 2,25 · 1,87.

Eficiência no `dd` de 1 GiB (build de diagnóstico): 1.072 MiB lidos antecipados em 134 leituras de 8 MiB, 997 MiB entregues (93%; o
resto é o que ficou à frente no fim do arquivo), 0 buffers invalidados.

**Simulação** (`driver/testes/medir_leitura_antecipada.c`, disco com latência e vazão conhecidas, leitor que gasta tempo por MiB; 3
rodadas, resultados quase idênticos entre elas):

| Disco simulado | leitor gasta | sem | com | ganho |
|---|---|---|---|---|
| 300 MB/s, 0,5 ms | 0,3 ms/MiB | 210 | 259 | +23% |
| 300 MB/s, 0,5 ms | 1,0 ms/MiB | 178 | 260 | +46% |
| 300 MB/s, 0,5 ms | 3,0 ms/MiB | 125 | 254 | +102% |
| 500 MB/s, 0,5 ms | 1,0 ms/MiB | 239 | 410 | +72% |
| 600 MB/s, 0,1 ms | 0,3 ms/MiB | 382 | 495 | +30% |
| 120 MB/s, 8 ms | 1,0 ms/MiB | 52 | 100 | +94% |

## O que NÃO foi medido (o principal fica para depois de instalar)

- O ganho no "Filmes" (SSD Kingston SA400, USB; teto de 326 MB/s) e no M.2 (DADOS 1): só instalando (precisa de senha, desmontar os
  discos e sem torrent nem cópia em andamento). A imagem fica num `diskimages-helper` e a carga da máquina variou; o tamanho do ganho
  da imagem (67 → 295) **não** deve ser prometido para os discos de verdade. A simulação dá a faixa esperada (+20% a +100%).
- Torrent real (qBittorrent) lendo e gravando junto, e leitura por SMB: só pelos casos 8 e 9 do teste, não com os programas.

## Como reverter

Desligar sem recompilar: `NTFSOFICIAL_LEITURA_ANTECIPADA=0` no ambiente do `ntfsoficial`. Tirar do código: apagar
`driver/patches/0010-leitura-antecipada.patch` (os patches 0001–0009 continuam aplicando). Desligar o padrão: `ANT_LIGADA_PADRAO` 0
em `cache_blocos_interno.h` (dentro do patch).

## Riscos conhecidos

- Até 96 MiB a mais de memória por disco montado em leitura sequencial (alocados na hora e liberados ao desmontar).
- Um disco que some no meio de uma sequência: a antecipação falha, é descartada e o pedido real recebe o erro (caso 4); não repete
  o mesmo trecho até a sequência passar dele.
- O padrão ligado muda o caminho de leitura de todos os discos; por isso a chave existe e a proposta é medir no "Filmes" antes de
  publicar a 0.2.6.
