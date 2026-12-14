#!/bin/bash
# Testes do cache de blocos do driver (patches 0009 e 0010), sem montar nada: um arquivo na pasta temporária faz o papel
# do disco. Prepara os fontes (aplica os patches), compila cache_blocos*.c com os testes de driver/testes/ e roda:
#   teste_cache_blocos.c        cache de blocos (0009)
#   teste_leitura_antecipada.c  leitura antecipada (0010): mesmos bytes, dado velho, erro, fork, desmontar...
#   bash scripts/testar-cache-blocos.sh
#   SANITIZAR=address bash scripts/testar-cache-blocos.sh     (ou =thread: compila com o sanitizador do clang)
# Usa ~1 GB na pasta temporária por ~1 min (apagado no fim).
set -euo pipefail
source "$(dirname "$0")/config.sh"
[ "${PULAR_PREPARO:-0}" = 1 ] || bash "${RAIZ}/scripts/preparar-fontes.sh" > /dev/null
LIB="${FONTES}/ntfs-3g/libntfs-3g"
TMP="$(mktemp -d)"
trap 'rm -rf "${TMP}"' EXIT
SAN=()
[ -n "${SANITIZAR:-}" ] && SAN=("-fsanitize=${SANITIZAR},undefined" -g -O1) || SAN=(-O2)
FONTES_C=("${LIB}/cache_blocos.c" "${LIB}/cache_blocos_paginas.c" "${LIB}/cache_blocos_antecipada.c")
for t in teste_cache_blocos teste_leitura_antecipada; do
    clang -std=gnu17 "${SAN[@]}" -Wall -Wextra -Werror -DCACHE_BLOCOS_TESTE -I"${LIB}" -o "${TMP}/${t}" \
        "${FONTES_C[@]}" "${RAIZ}/driver/testes/${t}.c"
    echo "==> ${t}"
    "${TMP}/${t}" "${TMP}/disco.img"
done
