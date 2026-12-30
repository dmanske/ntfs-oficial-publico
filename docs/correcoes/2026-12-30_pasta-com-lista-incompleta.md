# Pasta com lista incompleta quando dois programas a leem juntos (30/12/2026)

**Situação:** corrigido no código (patch `driver/patches/0011-listas-ao-mesmo-tempo.patch`) e provado em imagem de disco. **Instalado na 0.2.7** no Mac Pro em 30/12/2026 e conferido nos HDs. A **1.0.0** (patch 0012), instalada no mesmo dia, fecha o caso do nome repetido; a mesma contagem nos HDs deu 137 e 106 em todas. O kext não muda (0.1.3).

## Sintoma

Mac Pro, driver 0.2.6. O FinderX mostrava 16 itens em `DADOS 2 1TB/Filmes` (137 no disco) e 34 em `DADOS 1 1TB/Filmes 2` (106 no disco). Os arquivos
estavam todos lá.

## Causa

- O kext tem um só descritor de leitura por pasta (`fvdat->fufh[FUFH_RDONLY]`, `fuse_vnop_readdir`): todos os programas chegam ao driver com o mesmo `fi->fh`.
- O `ntfs_fuse_readdir` do `lowntfs-3g` guardava ali uma lista só, entregava "o próximo pedaço" sem olhar a posição pedida (`off`) e o apagava.
  Dois leitores ao mesmo tempo dividiam os pedaços (nomes faltando) ou recomeçavam a lista um do outro (nomes repetidos).
- O defeito vem do NTFS-3G somado ao ponto de leitura único do osxfuse; aqui fazemos mais que o original.

## Correção

`src/lista_pasta.c`: cada leitura que começa na posição 0 ganha a sua lista, com número. A posição devolvida em cada nome é
`(número << 40) | posição do próximo nome`; o pedido seguinte diz de qual lista e de onde. Até 16 listas não terminadas por pasta aberta; lista que
saiu é refeita se pedirem, sempre no começo de um nome. Lista entregue até o fim solta a memória.

## Provas

- `bash scripts/testar-lista-pasta.sh` (sem montar nada, com o sanitizador de memória): passa. Estragado de propósito (uma lista só, posição errada, apagar
  ao entregar, fim em pasta sem espaço no pedido): as quatro versões falham.
- `bash scripts/testar-listas-imagem.sh [driver]` (imagem de disco, `readdir` e `getattrlistbulk`):

| Caso | 0.2.6 instalado | Com o patch 0011 |
|---|---|---|
| 1 programa, 138 itens | certo | certo |
| 2 programas | 71 a 186 itens, 155 de 160 listagens erradas | 138 sempre, 0 de 160 |
| 6 programas | 15 a 266 itens | 138 sempre |
| 3 programas, 3.000 itens | 806 a 1.326 itens | 3.000 sempre |
| `rm -rf` com outro programa listando | "Directory not empty" | apaga |
| 10 listagens de 3.000 itens | 0,053 s | 0,054 s |

## Conferência nos HDs (30/12/2026, só leitura)

0.2.7 instalada, os três volumes NTFS remontados. 6 processos listando a mesma pasta ao mesmo tempo, 150 listagens de cada: `DADOS 2 1TB/Filmes` 137 em
todas; `DADOS 1 1TB/Filmes 2` 106 em todas.

## Nome repetido no fim (1.0.0, patch 0012)

- **Cenário:** A recebe todos os nomes; um arquivo é criado; B começa a listar, o que apagava a lista terminada de A; A pede o fim de novo. O driver
  refazia a lista pela posição em bytes e entregava o último nome outra vez.
- **Correção:** o último nome leva a posição `(número << 40) | (2^40 - 1)`, uma marca de fim. Quem a pede recebe vazio, mesmo sem a lista. A lista
  terminada é apagada inteira.
- **Prova:** caso 10 de `teste_lista_pasta.c`: falha com o patch 0011 sozinho, passa com o 0012. Na imagem de disco, 5 programas lendo com arquivos
  nascendo e sumindo: 0 nomes repetidos na 1.0.0 (48.858 listagens) e também na 0.2.7 (47.641): ali o defeito não chegou a aparecer.
