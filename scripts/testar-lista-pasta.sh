#!/bin/bash
# Teste da lista de pasta do driver (patch 0011), sem montar nada. Segundos. Precisa da libfuse já compilada
# (build/prefix-<arq>, feita por scripts/compilar-usuario.sh).
#   bash scripts/testar-lista-pasta.sh        (compila com o sanitizador de memória do clang)
set -euo pipefail
source "$(dirname "$0")/config.sh"
[ "${PULAR_PREPARO:-0}" = 1 ] || bash "${RAIZ}/scripts/preparar-fontes.sh" > /dev/null
SRC="${FONTES}/ntfs-3g/src"; PREFIXO="${BUILD}/prefix-$(uname -m)"
TMP="$(mktemp -d)"; trap 'rm -rf "${TMP}"' EXIT
clang -std=gnu17 -g -O1 -fsanitize=address,undefined -Wall -Wextra -Werror -D_FILE_OFFSET_BITS=64 -DFUSE_USE_VERSION=26 \
    -I"${SRC}" -isystem "${PREFIXO}/include/osxfuse/fuse" -o "${TMP}/teste" \
    "${SRC}/lista_pasta.c" "${RAIZ}/driver/testes/teste_lista_pasta.c" "${PREFIXO}/lib/libosxfuse.a" \
    -liconv -framework CoreFoundation -framework DiskArbitration
"${TMP}/teste"
