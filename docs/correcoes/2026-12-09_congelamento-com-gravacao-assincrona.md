# Mac congelado com torrent grande gravando em disco NTFS (0.2.5)

**Versão:** 0.2.5 (kext continua 0.1.3). **Onde aconteceu:** Hackintosh (MacPro7,1, macOS 26.7.3), NTFS Oficial 0.2.3
com kext 0.1.2, 08/12/2026. **Desenho da correção:** [`../design/CACHE_DE_BLOCOS.md`](../design/CACHE_DE_BLOCOS.md).

## O que o Daniel viu

O qBittorrent "travava" baixando um arquivo de 213 GB para `/Volumes/DADOS 1 1TB` (NTFS, montado pelo NTFS Oficial).

## Evidência (08/12/2026)

- **O Mac inteiro parou, não só o qBittorrent.** Reinícios às 23:26 e 23:46 sem desligamento antes (`last`); "Previous
  shutdown cause: 5". O log do sistema para às 23:20:40 no meio de mensagens normais de rede e só volta às 23:26: seis
  minutos sem nem o `logd` gravar. Nenhum aviso de memória, nenhuma pane registrada.
- **Rajadas:** `iostat` do disco durante o download: 12 s com 0 MB/s e depois 667 / 1137 / 1042 / 189 MB/s.
- **GBs na memória:** relatórios do macOS (`qbittorrent_*.diag`, evento "disk writes"): "2147.66 MB of file backed memory
  dirtied over 25 seconds" (23:28) e 2150 MB em 471 s (23:47–23:55, a velocidade caiu para 4,5 MB/s).
- **Tudo esperando o driver:** as 8 threads de disco do qBittorrent paradas em `pwritev` (`sample`); qBittorrent e o
  processo `ntfsoficial` do disco no estado `U` (esperando E/S, não interrompível); o `ntfsoficial` com 1 thread.
- **Depois do reinício forçado:** `file_open … error: Input/output error` no arquivo do torrent (log do qBittorrent,
  23:49).
- O FinderX não estava aberto (nenhuma linha dele no log de 22:50 a 23:46).

## Causa

Desde a 0.2.0 o disco era montado **assíncrono** (`nosyncwrites`, `montar.c`), escolhido em 18/10 porque gravava 201 MB/s
contra 44 MB/s no síncrono (`docs/modulos/desempenho.md`). Nesse modo o macOS segura as gravações na memória, sem limite
nosso, e despeja de uma vez no driver, que atende um pedido por vez. Com o torrent (milhões de gravações de 16 KiB em
lugares aleatórios) a fila chegou a GBs e o sistema todo ficou esperando o driver esvaziar.

**Comparado com o Tuxera pelo REA (09/12/2026, Tuxera 27.0.1 baixado e extraído sem instalar):**
- o Tuxera também atende o FUSE com **uma thread** (`_fuse_loop`, não `fuse_loop_mt`): o número de threads não é a
  diferença;
- o Tuxera monta **síncrono**: só o `mount_tuxera_ntfs` conhece `nosyncwrites`, e na ajuda a chama de *"disable
  synchronous-writes behavior (dangerous)"*; o `tuxera_ntfs.util` passa `cbcio`;
- quem segura as gravações é o **cache do próprio driver** (`cbcio`): blocos de 16 MiB, gravados a cada 1 s por uma
  thread ("Auto flush"), no máximo 1/4 da RAM.

O congelamento do Mac inteiro **não foi reproduzido** com captura do kernel no momento (o Mac parado não grava nada); a
causa acima é a que explica as rajadas, os GBs sujos e o estado `U`, e é a única diferença de comportamento de gravação
em relação ao Tuxera.

## Correção

- `montar.c`: monta síncrono (sem `nosyncwrites`), como o Tuxera.
- Patch `driver/patches/0009-cache-de-blocos.patch`: cache de blocos no dispositivo raw (`cache_blocos.c`,
  `cache_blocos_paginas.c`), ligado no `unix_io.c`. Descarga a cada 1 s em fatias de 1 MiB sem segurar a trava, no máximo
  128 MiB esperando o disco (o kext desiste de um pedido sem resposta em 60 s), tudo gravado antes do `fork` do daemon.
- Desligar: `EnableCaching = 0` ou `/.NTFS-Oficial/disable-caching` (o `mount_ntfsoficial` põe `NTFSOFICIAL_CBCIO=0`).

## Revisão por outro agente (09/12/2026)

Nenhum caminho de perda de dado no uso normal. Corrigidos antes do commit: (1) a thread de descarga segurava a trava
durante 16 MiB; (2) um fsync com 512 MiB pendentes num disco lento passaria dos 60 s do kext; (3) o que o driver grava
ao montar ficava sem descarga depois do `fork` até a próxima gravação; gravação além do fim do disco "dava certo"; o
fechamento não fechava o dispositivo se a descarga falhasse; a variável chegava tarde para o `ntfsrecover`.
Aceitos como estão (iguais ao Tuxera ou sem efeito prático): ordem de gravação dentro do último segundo; blocos limpos
só liberados na desmontagem; gravação desalinhada de 512 B vira 4 KiB.

## Testes

1. **Cache, sem montar nada** (`bash scripts/testar-cache-blocos.sh`, arquivo comum como disco): 8 casos (aleatório com
   troca de blocos, descarga com e sem fsync, thread de 1 s, fork, fim do disco, variável, limite de 128 MiB, gravação nova
   durante a descarga). **Provado que acusa erro**, estragando de propósito numa cópia: sem ler a página parcial, thread
   que não grava, sem soltar a trava no filho do fork, gravando além do fim, sem esperar a fatia no ar, sem limite de
   sujo e sem gravar antes do fork: os 7 falham.
2. **Reprodução numa imagem de disco** (`python3 -I scripts/testar-gravacao-pesada.py <volume> 3 30`): 8 threads
   gravando 16 KiB em lugares aleatórios por 30 s, outra medindo a resposta do volume; falha se uma gravação ou a
   resposta passar de 2 s, ou o close/fsync de 10 s. A primeira versão só media a resposta e o fsync e **passou no
   modo antigo**: a espera estava no `close` (o macOS empurra para o driver, de uma vez, o que acumulou). Corrigido o
   teste para medir gravação e close.
3. **Download simulado** (`python3 -I scripts/testar-download-simulado.py <volume>/dl.bin 4`): 4 GB em peças de
   4 MiB, cada peça gravada uma vez, como um torrent de verdade.

### Resultado (09/12/2026, Hackintosh, imagem esparsa de 8 GB no SSD interno)

| Teste | Antes: 0.2.3 instalada (assíncrono) | Depois: 0.2.5 instalada (síncrono + cache) |
| --- | --- | --- |
| 1. Cache sem montar | — | 8 casos ok; 7 estragos pegos |
| 2. 16 KiB espalhados, 30 s | **FALHOU**: close de 63,5 s (1ª rodada: o teste de 45 s levou 445 s); disco ~36 MB/s | **PASSOU**: close 0,01 s, pior gravação 0,10 s, pior resposta 0,03 s; disco ~16 MB/s |
| 3. Download simulado de 4 GB | 55 MB/s até o disco, **uma gravação presa 69 s** | **170 MB/s** até o disco, pior gravação 0,19 s |
| Cópia sequencial de 2 GB (escrever + fsync) | 161 MB/s | 282 MB/s |

O "antes" dos testes 3 e da cópia foi medido montando a mesma imagem à mão no modo da 0.2.4 (driver 0.2.5 com
`nosyncwrites` e `NTFSOFICIAL_CBCIO=0`), porque a 0.2.3 já tinha sido trocada.

### Simulação longa do congelamento (09/12/2026, 02:01–02:16, 0.2.5 instalada)

Imagem esparsa de 40 GB no SSD interno; download simulado de 30 GB (cada peça uma vez) e depois 10 minutos gravando por
peças num arquivo de 30 GB. Ao mesmo tempo, um "batimento" gravava no disco interno a cada 0,5 s (com fsync) e anotava
atrasos acima de 1 s.

| | Noite do congelamento (0.2.3) | Simulação (0.2.5) |
| --- | --- | --- |
| Log do sistema parado | 6 minutos (23:20 → 23:26) | maior pausa 0,51 s em 174.359 registros |
| Batimento | — | pior intervalo 1,3 s; 2 vezes acima de 1 s |
| Download de 30 GB | — | 105 MB/s até o disco; pior gravação 0,81 s |
| 10 min por peças | — | pior gravação 2,16 s; pior resposta 2,61 s (no fsync final, 2,74 s); close 0,04 s |

O Mac não travou. O teste de 10 min marca FALHOU pelo limite de 2 s (engasgos de ~2 s, contra 69 a 400 s antes).
**Não explicado ainda:** o disco alterna 150–200 MB/s com trechos de ~40 s a ~25 MB/s, e há os engasgos de ~2 s. Pode
ser a imagem esparsa crescendo no mesmo SSD do sistema (onde também grava o batimento) ou troca de blocos demais com peças
espalhadas em 30 GB; falta medir num disco de verdade (qBittorrent real no `DADOS 1 1TB`).

### Mac principal (10/12/2026, chip Apple, macOS 27.2.1, 0.2.5 instalada)

Compilada neste Mac e instalada com `scripts/instalar.sh`. O kext saiu com o mesmo CDHash do já aprovado (0.1.3), então
não pediu aprovação nem reinício. Imagem de 6 GB no SSD interno, montada `synchronous`:

| Teste | Resultado |
| --- | --- |
| Cache sem montar (`testar-cache-blocos.sh`) | tudo certo |
| Montagem automática e cópia de 30 MB (`testar-automatico.sh`) | montou sozinho; cópia idêntica |
| Download simulado de 4 GB | 217 MB/s até o disco; pior gravação 0,07 s; fsync + close 0,1 s |
| Ejetar logo depois | 0,5 s |

O `ntfsck` do Tuxera não existe mais em `build/rea/bin/` deste Mac, então o "código 1" no fim do `testar-automatico.sh`
é o programa ausente. No lugar, `ntfsfix -n` na mesma imagem: sem erro (é uma checagem mais simples). Não rodados aqui: o
teste 2 (16 KiB espalhados), a simulação longa e um disco de verdade.

**Ponto fraco conhecido:** 16 KiB sorteados no arquivo inteiro (o pior caso, sem nada vizinho para juntar) gravam ~16
MB/s, menos que os ~36 MB/s do assíncrono, que usava toda a RAM livre para juntar (e foi isso que travou o Mac). Torrent
de verdade grava por peça (teste 3) e ficou 3× mais rápido.
