# 0.2.4 (kext 0.1.3): `renamex_np` com RENAME_EXCL dava ENOTSUP (08/12/2026)

## Sintoma

O FinderX 1.9.2 copiou 5 filmes (4 a 18 GB) para o HD "Filmes" (NTFS) e terminou com "já existe um arquivo com esse nome" para todos,
sem o arquivo existir. A cópia grande do FinderX grava num parcial oculto e dá o nome final com `renamex_np(parcial, final, RENAME_EXCL)`.

## Causa (com evidência)

- No próprio HD: `renamex_np(a, b, RENAME_EXCL)` → `-1, errno 45 (Operation not supported)`; `renamex_np(a, b, 0)` → `0`.
- O osxfuse 3 não registra `vnop_renamex` (linha comentada em `fuse_vnops.c` e `fuse_biglock_vnops.c`) e não liga
  `VOL_CAP_INT_RENAME_EXCL` (só no `valid`). Sem o vnop, o xnu devolve ENOTSUP para qualquer flag.
- **Tuxera 27.0.1** (conferido com REA/Ghidra, `build/rea/bin/kext_27.0.1_arm64e`): também não tem. `nm -m` só importa `_vnop_rename_desc`
  (não há `_vnop_renamex_desc`); o `fuse_vnop_rename` deles (`FUN_0000fea8`) lê só até `a_context` (+0x38), nunca o `a_flags` (+0x40);
  o getattr do volume (`FUN_0000b804`) põe `capabilities[INTERFACES] = 0x302` e `valid[INTERFACES] = 0x7fff` (sem os bits RENAME_*).
  Ou seja, aqui fazemos **mais** que o original. O FinderX 1.9.3 também foi corrigido para não depender disso
  (`dmanske/FinderX-Oficial:docs/correcoes/CORRECAO_NOME_FINAL_EM_HD_NTFS_2026-12-08.md`).

## Correção

`kext/patches/0009-rename-exclusivo.patch`:

- `fuse_vnop_renamex` (e `fuse_biglock_vnop_renamex`, com as mesmas travas do rename), registrados nas duas tabelas de vnops;
- só `VFS_RENAME_EXCL`: se o namei achou o destino (`a_tvp`) → `EEXIST`; senão chama o `fuse_vnop_rename` de sempre;
- `RENAME_SWAP` e outros flags → `ENOTSUP`, como antes (o NTFS-3G não troca dois nomes de uma vez);
- `VOL_CAP_INT_RENAME_EXCL` passa a ser anunciado em `capabilities[INTERFACES]`.

Kext 0.1.3 (`scripts/config.sh`): precisa `bash scripts/instalar.sh --kext-novo`, aprovar em Ajustes ▸ Privacidade e Segurança e reiniciar.
Entre instalar e reiniciar nenhum disco NTFS monta.

## Como conferir (depois de reiniciar)

Sem teste automático (é kernel; testar exige o kext carregado). Reprodução num disco NTFS montado:

```
cd /Volumes/<disco>
echo x > .t-a
python3 -I -c 'import ctypes,ctypes.util,os;l=ctypes.CDLL(ctypes.util.find_library("c"),use_errno=True);print(l.renamex_np(b".t-a",b".t-b",4),os.strerror(ctypes.get_errno()))'
echo y > .t-c
python3 -I -c 'import ctypes,ctypes.util,os;l=ctypes.CDLL(ctypes.util.find_library("c"),use_errno=True);print(l.renamex_np(b".t-c",b".t-b",4),os.strerror(ctypes.get_errno()))'
cat .t-b
rm -f .t-a .t-b .t-c
```

Esperado: a 1ª troca dá `0` (antes: `-1 Operation not supported`); a 2ª dá `-1 File exists` e o `.t-b` continua com `x`.
Também: `sysctl vfs.generic.ntfsoficial.version.number` = `0.1.3`.
