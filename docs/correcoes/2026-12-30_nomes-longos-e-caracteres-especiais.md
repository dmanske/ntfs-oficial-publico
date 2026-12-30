# Nome longo que não abria e caracteres proibidos no Windows (30/12/2026)

**Situação:** corrigido na **1.0.2** (patches 0018 e 0019), provado em imagem de disco e instalado no MacBook Air e publicado em 30/12/2026. O kext não muda (0.1.3).
**Versões afetadas:** todas até a 1.0.1. Pendência 26, itens (c) e (d), relatados por XChikuX no fork `XChikuX/ntfs-oficial-publico`.

## Sintoma

1. **Nome longo.** O NTFS aceita 255 letras; em chinês, russo ou com emoji isso passa de 255 bytes. Esses arquivos apareciam com o nome cortado, às vezes
   no meio de uma letra, e não abriam. Dois nomes parecidos ficavam iguais na lista (no teste, 13 itens com só 5 nomes diferentes).
2. **Caracteres especiais.** Um nome que já trazia U+F022 (o `:` guardado do jeito que o Windows aceita; vem de cópias de discos NTFS) era gravado como `:`, e
   o Windows não abre. O mesmo com `? * " < > | \` e os caracteres de controle.
3. **Achado durante o teste, sem relato:** salvar por cima de um arquivo com nome de 237 letras ou mais. Com 237 dava erro; com 240 e 255 deixava na pasta um
   arquivo perdido (`aaa`), com o conteúdo antigo.

4. **Também achado no teste, já existia:** se um programa procurava um nome antes de ele existir e o arquivo era criado com o acento na outra forma (junto ou
   separado), o driver continuava respondendo "não existe".

## Causa

1. O kext recusa nome acima de 255 bytes (`FUSE_MAXNAMLEN`), na lista e na abertura. O NTFS-3G cortava no byte 255 sem olhar a letra.
2. A troca do patch 0008 vale nos dois sentidos: `:` vira U+F022, mas U+F022 também virava `:`.
3. O NTFS-3G renomeia por cima usando `<nome>.ntfs-3g-0000000001`. O tamanho do nome vai num byte (`u8 name_len`, `ntfs_link_i`): 256 vira 0 e 259 vira 3.
4. O cache de nomes do NTFS-3G guarda também o "não existe", por texto exato.

## Comparação

| | Nome longo | Caracteres especiais |
|---|---|---|
| **Tuxera** 27.0.1 (só leitura) | Mesmo defeito: corta no byte 255; o kext também para em 255 | Mesmo defeito: troca nos dois sentidos |
| **macOS** (XNU, `bsd/vfs/vfs_utfconv.c`) | APFS aceita 255 letras, 750 bytes no teste | `ucs_to_sfm` só troca no sentido do disco: U+F022 fica U+F022 |
| **Fork** (patches 0009 e 0010) | Corta na letra certa; continua sem abrir | Recusa o arquivo com "Invalid argument" |

## Correção

- **0018:** ao criar ou renomear, U+F001 a U+F027 ficam como estão, como no macOS. `a<U+F022>b` e `a:b` passam a ser o mesmo arquivo, que aparece como `a:b`.
  Quem já tem `:` no disco (gravado pelo Linux ou por nós até a 1.0.1) continua abrindo, renomeando e apagando.
- **0019:** o nome aparece como `<começo>~<código>.<extensão>` (ex.: `文文文…~1A2B3C4D.txt`) e **funciona**: abrir, gravar, renomear, mover, apagar, pasta. O código sai
  do nome inteiro, então não muda e não se repete em nomes parecidos. **O disco guarda o nome inteiro**, também depois de salvar por cima ou mover de pasta.
- **0019:** o nome temporário de renomear por cima não leva mais o nome do arquivo quando ele é longo.

- **0018:** criar um nome esquece os "não existe" guardados daquela pasta. Renomear um arquivo para outro jeito de escrever o mesmo nome não faz nada (o
  caminho comum apagaria o arquivo; nos testes o macOS nem deixa o pedido chegar ao driver).

Uma revisão separada do código, no mesmo dia, apontou o item 4 e o caso de `:` e U+F022 lado a lado na mesma pasta; os dois entraram no teste.

## Provas

`bash scripts/testar-nomes.sh [driver]` (imagem de disco, segundos). Na 1.0.1 falha; com os patches passa inteiro: 12 arquivos e 1 pasta de nome longo,
1.000 nomes longos numa pasta (0,2 s para abrir todos; 5.000 em 2,6 s), 200 mil nomes ao acaso no encurtador com o verificador de memória.

Regressão, no Air (macOS 27.2.1): estresse de 1.500 operações (603 arquivos iguais depois de remontar), arquivo aberto e apagado, listas de pasta, cache de
blocos, metadados do Finder (saída igual à da 1.0.1), interrupção e abertura só para eventos.
O teste da leitura antecipada falha às vezes neste Mac, também com o código da 1.0.1 (3 de 6): pendência 30, não vem destes patches.

Repetido em 30/12/2026 com a 1.0.2 recompilada do zero: mesmos testes e mesmo resultado (a leitura antecipada falhou de novo, só em velocidade). Com o
driver já instalado: `testar-nomes.sh` passa e a montagem automática de uma imagem funciona, com gravação. O `ntfsck` do Tuxera não rodou: não está no Air.

## Limites

- Copiar um arquivo de nome longo **do NTFS para o Mac** leva o nome encurtado. Criar pelo Mac um nome acima de 255 bytes continua recusado: isso é do kext.
- `:` e parecidos gravados no disco por versões antigas não são trocados sozinhos. Renomear o arquivo pelo Mac resolve.
- Programa que salva apagando o arquivo e criando outro grava o nome encurtado. O conteúdo fica certo; o nome inteiro se perde. O mesmo ao salvar por cima
  de nome longo gravado pelo Linux com acento separado.
- Cada nome longo aberto percorre a pasta: o tempo cresce com o quadrado da quantidade de nomes longos na mesma pasta.
- A parte Intel foi só compilada. Não testado em disco real, no Finder nem no Windows.
