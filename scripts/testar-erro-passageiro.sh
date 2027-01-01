#!/bin/bash
# Erro 22 passageiro ao listar e consultar (driver/incluir/errno_preservado.h), numa imagem de disco. Não toca em disco de verdade.
#   bash scripts/testar-erro-passageiro.sh                            driver de build/out/bin (o recém-compilado)
#   bash scripts/testar-erro-passageiro.sh <outro driver> [segundos]  ex.: o instalado, para comparar
# O free() do macOS só troca o errno de vez em quando (em imagem pequena, nunca apareceu). Por isso o teste o força, com
# driver/testes/free_troca_errno.c. Para rodar sem forçar: NATURAL=1.
# Precisa do kext instalado e carregado. Cerca de 1 min.
set -euo pipefail
source "$(dirname "$0")/config.sh"
DRIVER="${1:-${SAIDA}/bin/${NOME}}"; SEGUNDOS="${2:-30}"
T="$(cd "$(mktemp -d)" && pwd -P)"; PONTO="${T}/m"; DISCO=""
limpar() {
    mount | grep -q "${PONTO} " && { umount "${PONTO}" 2> /dev/null || diskutil unmount force "${PONTO}" > /dev/null; }
    [ -n "${DISCO}" ] && hdiutil detach -quiet "${DISCO}"
    rm -rf "${T}"
}
trap limpar EXIT
mkdir "${PONTO}"
hdiutil create -quiet -size 300m -layout GPTSPUD -partitionType "Microsoft Basic Data" "${T}/i.dmg"
PART="$(hdiutil attach -nomount "${T}/i.dmg" | awk '/Microsoft Basic Data/ {print $1}')"; DISCO="${PART%s*}"
diskutil info "${DISCO}" | grep -q "Disk Image" || { echo "ERRO: ${DISCO} não é imagem"; DISCO=""; exit 1; }
"${SAIDA}/bin/mkntfs" -Q -L ERRO22 "${PART}" > /dev/null 2>&1
echo "==> Driver: ${DRIVER}"
FORCAR=()
if [ "${NATURAL:-0}" != 1 ]; then
    clang -O1 -Wall -Wextra -Werror -dynamiclib -o "${T}/troca.dylib" "${RAIZ}/driver/testes/free_troca_errno.c"
    FORCAR=(DYLD_INSERT_LIBRARIES="${T}/troca.dylib")
fi
env ${FORCAR[@]+"${FORCAR[@]}"} "${DRIVER}" "${PART/disk/rdisk}" "${PONTO}" -o "local,nobrowse,iosize=1048576,sfmconv,nfconv,streams_interface=openxattr,native_xattr,norecover,volname=ERRO22"
for _ in $(seq 1 20); do mount | grep -q "${PONTO} " && break; sleep 0.5; done
mount | grep -q "${PONTO} " || { echo "ERRO: não montou"; exit 1; }
FALHOU=0
python3 -I "${RAIZ}/driver/testes/erro_passageiro.py" "${PONTO}" "${SEGUNDOS}" || FALHOU=1
for _ in $(seq 1 30); do umount "${PONTO}" 2> /dev/null && break; sleep 0.1; done; sleep 1
"${SAIDA}/bin/ntfsfix" -n "${PART}" | tail -1 || { echo "FALHOU: ntfsfix"; FALHOU=1; }
[ ${FALHOU} = 0 ] && echo "OK" || { echo "FALHOU"; exit 1; }
