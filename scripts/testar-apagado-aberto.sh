#!/bin/bash
# Arquivo e pasta apagados que ainda estão em uso (patches 0013, 0014, 0016 e 0017), numa imagem de disco. Não toca em disco de verdade.
#   bash scripts/testar-apagado-aberto.sh                    driver de build/out/bin (o recém-compilado)
#   bash scripts/testar-apagado-aberto.sh <outro driver>     ex.: o instalado, para comparar
# Precisa do kext instalado e carregado. Menos de 1 min.
set -euo pipefail
source "$(dirname "$0")/config.sh"
DRIVER="${1:-${SAIDA}/bin/${NOME}}"
T="$(cd "$(mktemp -d)" && pwd -P)"; PONTO="${T}/m"; DISCO=""
limpar() {
    mount | grep -q "${PONTO} " && { umount "${PONTO}" || diskutil unmount force "${PONTO}" > /dev/null; }
    [ -n "${DISCO}" ] && hdiutil detach -quiet "${DISCO}"
    rm -rf "${T}"
}
trap limpar EXIT
mkdir "${PONTO}"
hdiutil create -quiet -size 200m -layout GPTSPUD -partitionType "Microsoft Basic Data" "${T}/i.dmg"
PART="$(hdiutil attach -nomount "${T}/i.dmg" | awk '/Microsoft Basic Data/ {print $1}')"; DISCO="${PART%s*}"
diskutil info "${DISCO}" | grep -q "Disk Image" || { echo "ERRO: ${DISCO} não é imagem"; DISCO=""; exit 1; }
"${SAIDA}/bin/mkntfs" -Q -L APAGADO "${PART}" > /dev/null 2>&1
montar() {
    "${DRIVER}" "${PART/disk/rdisk}" "${PONTO}" -o "local,nobrowse,iosize=1048576,sfmconv,nfconv,streams_interface=openxattr,native_xattr,norecover,volname=APAGADO"
    for _ in $(seq 1 20); do mount | grep -q "${PONTO} " && return; sleep 0.5; done
    echo "ERRO: não montou"; exit 1
}
# A desmontagem logo depois do teste às vezes é recusada por menos de 1 s (pendência 29). Mostra a recusa; mais de 3 s é falha.
desmontar() {
    local n=0
    until umount "${PONTO}" 2> /dev/null; do
        n=$((n + 1)); [ ${n} -gt 30 ] && { echo "      FALHOU: desmontagem recusada por mais de 3 s"; exit 1; }
        sleep 0.1
    done
    [ ${n} = 0 ] || echo "      aviso: desmontagem recusada ${n} vez(es) antes de passar"
    sleep 1
}
echo "==> Driver: ${DRIVER}"
FALHOU=0
montar; python3 -I "${RAIZ}/driver/testes/apagado_aberto.py" usar "${PONTO}" || FALHOU=1
desmontar
echo "   depois de desmontar e montar de novo (sem o cache do macOS)"
montar; python3 -I "${RAIZ}/driver/testes/apagado_aberto.py" conferir "${PONTO}" || FALHOU=1
desmontar
echo "   driver morto no meio, com arquivo apagado ainda aberto"
montar
python3 -I "${RAIZ}/driver/testes/apagado_aberto.py" segurar "${PONTO}" & QUEM=$!
for _ in $(seq 1 50); do [ -e "${PONTO}/pronto" ] && break; sleep 0.1; done
sync; sleep 2      # a thread de descarga grava a cada 1 s
pkill -9 -f "^${DRIVER} ${PART/disk/rdisk} " || { echo "      FALHOU: não achei o driver"; FALHOU=1; }
kill -9 ${QUEM} 2> /dev/null || true; wait ${QUEM} 2> /dev/null || true
umount -f "${PONTO}" 2> /dev/null || diskutil unmount force "${PONTO}" > /dev/null || true; sleep 1
SOBRAS="$("${SAIDA}/bin/ntfsls" -a "${PART}" 2> /dev/null | grep -c 'ghost-ntfs' || true)"
montar; python3 -I "${RAIZ}/driver/testes/apagado_aberto.py" depois "${PONTO}" "${SOBRAS}" || FALHOU=1
desmontar
"${SAIDA}/bin/ntfsfix" -n "${PART}" | tail -1 || { echo "FALHOU: ntfsfix"; FALHOU=1; }
[ ${FALHOU} = 0 ] && echo "OK" || { echo "FALHOU"; exit 1; }
