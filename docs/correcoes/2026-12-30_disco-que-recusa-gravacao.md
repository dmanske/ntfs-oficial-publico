# Disco que recusa gravação (cabo solto, setor ruim) e o cache do driver (30/12/2026)

**Situação:** corrigido na **1.0.1** (patch 0015), achado em revisão do código. Provado com um arquivo no papel do disco e falhas provocadas; nunca
visto num HD real. O kext não muda (0.1.3).

## O que acontecia

- Com o disco já sumido, o cache aceitava até 512 MiB de gravações novas como se estivessem gravadas.
- Um trecho ruim impedia a descarga dos trechos bons que vinham depois dele.
- Leitura mais curta que o pedido, antes do fim do disco, era completada com zeros.
- O `fsync` não esvaziava o cache do próprio disco: no `/dev/rdiskN`, `F_FULLFSYNC` responde ENOTTY e o `fsync` não faz nada.

## Correção

- Enquanto houver dado recusado pelo disco, gravação nova recebe erro. A descarga pula o trecho ruim e segue (até 4 falhas por rodada).
- Leitura curta vira erro de leitura.
- O `fsync` também envia `DKIOCSYNCHRONIZE`. Adaptador que não aceita o pedido gera uma linha no log e continua funcionando.

## Provas

`bash scripts/testar-cache-blocos.sh`, casos 9 (disco some), 10 (trecho ruim) e 11 (falha passageira). Cache da 1.0.0: 6 falhas. Cache da 1.0.1: nenhuma,
também com os verificadores de memória e de threads do clang. Para o de threads, usar `TSAN_OPTIONS=die_after_fork=0`: sem isso ele mesmo aborta no
caso do `fork`, na versão antiga e na nova.

## Limite

Os 128 MiB que podem estar esperando no momento em que o disco some se perdem. O programa recebe erro na gravação seguinte ou no `fsync`.
