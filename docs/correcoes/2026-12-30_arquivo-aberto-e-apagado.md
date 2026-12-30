# Gravação em arquivo aberto e apagado caía em outro arquivo (30/12/2026)

**Situação:** corrigido na **1.0.1** (patches 0013, 0014, 0016 e 0017) e provado em imagem de disco. O kext não muda (0.1.3).
**Versões afetadas:** da 0.2.0 à 1.0.0 (o patch 0004 está em todas). O fork `XChikuX/ntfs-oficial-publico` também tem o 0004.

## Sintoma

Um programa mantém um arquivo aberto, o arquivo é apagado (ou trocado por um novo, como fazem muitos programas ao salvar) e o programa continua
gravando. O NTFS reaproveita o registro do arquivo apagado, e a gravação ia parar no arquivo novo que ocupou esse registro, sem erro. Com pasta
apagada e ainda aberta, ler, criar e apagar aconteciam em outra pasta.

## Causa

O patch 0004 (17/10/2026) entrega ao kext o número do arquivo junto com a sequência do registro. Três lugares do driver ficaram comparando esse
número com o número puro, e a comparação nunca dava certo:

1. `ntfs_fuse_rm`: não percebia que o arquivo estava aberto e não criava o nome escondido (`.ghost-ntfs-3g-…`) que guarda os dados até o último fechar.
2. As aberturas por número: não conferiam a sequência, e um número velho abria o ocupante novo do registro. **Este ponto foi relatado por XChikuX** no
   fork; a conferência do 0014 vem do patch 0012 de lá (GPL-2.0).
3. As proteções dos arquivos internos do NTFS (`$UpCase`, `$LogFile`, `$Bitmap`, `$Boot`, `$Extend`): na 1.0.0 dava para abri-los para gravar.

## Correção

- **0013:** compara os números certos e guarda o nome escondido na raiz do volume. Na pasta do arquivo, o `rm -rf` falhava com "Directory not empty".
- **0014:** confere a sequência em toda abertura por número; número velho recebe "arquivo não existe".
- **0016:** proteções dos arquivos internos voltam a valer.
- **0017:** apaga nomes escondidos que sobraram de uma queda, ao montar com gravação e ao desmontar. Só o nome exato, com 20 dígitos.

## Provas

`bash scripts/testar-apagado-aberto.sh [driver]` (imagem de disco, menos de 1 min):

| Conferência | 1.0.0 | 1.0.1 |
|---|---|---|
| Arquivos novos intactos depois de remontar | 574 e 577 de 600 (duas rodadas) | 600 de 600 |
| Pastas novas intactas | 587 e 584 de 600 | 600 de 600 |
| `rm -rf` de pasta com arquivo aberto | 30 de 30 | 30 de 30 |
| Arquivos internos protegidos | 0 de 6 | 6 de 6 |
| Sobras depois de matar o driver | (não criava o nome escondido) | removidas ao montar |

Também passaram: `scripts/estresse.py` (1.500 operações, 603 arquivos iguais depois de remontar), listas de pasta, cache de blocos e metadados do
Finder. Velocidade em imagem igual à da 1.0.0, menos o `fsync` (200 pedidos: 0,07 a 0,22 s antes, 0,68 a 0,85 s agora), porque o disco passou a esvaziar
o próprio cache.

## Limites

- **Desmontar logo depois de fechar arquivos nessa situação** às vezes é recusado por menos de 1 s (pendência 29). A segunda tentativa passa.
- Um programa com a **pasta** apagada ainda aberta recebe erro ao usá-la. Antes, lia ou gravava em outra pasta.
