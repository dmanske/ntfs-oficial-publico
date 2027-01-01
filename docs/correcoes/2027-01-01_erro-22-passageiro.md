# Erro 22 passageiro ao listar pasta e consultar arquivo (01/01/2027)

**Situação:** corrigido na **1.0.3**, instalada no Mac Pro e no MacBook Air em 01/01/2027, conferida num disco de verdade e publicada no mesmo dia. O kext não muda (0.1.3).

## Sintoma

Mac Pro, 1.0.2. De vez em quando `stat` de um nome que não existe, ou a listagem de uma pasta que existe, dava `errno 22` (Invalid argument). Na
tentativa seguinte, certo. No log de 01/01, das 15:32 às 18:29, 122 vezes, cada uma com o `fuse_vnop_readdir failed (err=22)` do kext:
`Failed to open index allocation attribute. Directory inode N is corrupt or bug: Invalid argument`. As pastas não estavam corrompidas.

## Causa

- No macOS, depois de um `fork()`, o `free()` da memória herdada do pai pode deixar `errno = EINVAL` mesmo dando certo. Medido no Mac Pro
  (macOS 26.7.3, Intel), com um programa à parte: sem `fork`, 0 trocas; com `fork`, de 319 mil a 1,87 milhão por rodada de 12 s, sempre 22.
- O driver monta o disco e só depois vira serviço (`fork`).
- O NTFS-3G libera memória entre anotar o erro e lê-lo. Pasta pequena não tem `INDEX_ALLOCATION`: `ntfs_attr_open` anota `ENOENT`, faz três `free()` e
  `ntfs_readdir` lê 22, que trata como defeito. Em `ntfs_inode_lookup_by_mbsname`, o `free()` do nome vem depois do `ENOENT`.

## Correção

`driver/incluir/errno_preservado.h`: `free()` e `realloc()` que devolvem o `errno` como estava. O `scripts/compilar-usuario.sh` o inclui em todos os
`.c` da libfuse e do NTFS-3G, porque qualquer `free()` do driver podia causar o mesmo.

Tuxera (driver 27.0.1, x86_64): também usa `fork`/`daemon`; em 17 das 576 chamadas a `free` guarda o `errno` antes e o devolve depois. Não foi
verificado se ele tem o mesmo defeito nas outras.

## Provas

`bash scripts/testar-erro-passageiro.sh [driver] [segundos]`. Em imagem o erro não apareceu sozinho (542.000 listagens na 1.0.2 sem falha), então o teste o
força: `driver/testes/free_troca_errno.c` faz todo `free()` trocar o `errno` depois do `fork`.

| Driver | Forçado | Sem forçar (`NATURAL=1`) |
|---|---|---|
| 1.0.2 instalado | falha na primeira pasta criada, `errno 22` | passa |
| Com a correção | passa (275.600 listagens, 275.600 consultas a nome que não existe) | passa |

Também passaram: `testar-lista-pasta`, `testar-listas-imagem`, `testar-apagado-aberto`, `testar-nomes`.

**No disco de verdade (01/01/2027, DADOS 1, 1.0.3):** o gerador da página geral do video-oficial, na versão sem o contorno, passou em 20 de 20 rodadas
seguidas (na 1.0.2, 3 quedas em 9), e o log do período não teve nenhum `Invalid argument` nem `fuse_vnop_readdir failed`. As rodadas começaram logo
depois de montar o disco; conferir o log de novo depois de algumas horas de uso.

**Chip Apple (MacBook Air, macOS 27.2.1, 01/01/2027):** os cinco testes em imagem passaram; a 1.0.2 falhou no forçado, como no Intel. Instalada pelo
`scripts/instalar.sh`, sem aprovação nem reinício; 592.350 listagens sem erro e log limpo. Sem HD NTFS físico lá; o `.pkg` não foi testado no Air.
