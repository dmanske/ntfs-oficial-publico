#!/bin/bash
# Nomes acima de 255 bytes e caracteres da área privada do Unicode (patches 0018 e 0019), numa imagem de disco. Não toca em disco de verdade.
#   bash scripts/testar-nomes.sh                    driver de build/out/bin (o recém-compilado)
#   bash scripts/testar-nomes.sh <outro driver>     ex.: o instalado, para comparar
# Precisa do kext carregado e de uma compilação feita (scripts/compilar-usuario.sh: usa a libntfs-3g dela). Menos de 1 min.
set -euo pipefail
source "$(dirname "$0")/config.sh"
DRIVER="${1:-${SAIDA}/bin/${NOME}}"; NTFS="${BUILD}/src-$(uname -m)/ntfs-3g"; TESTES="${RAIZ}/driver/testes"
T="$(cd "$(mktemp -d)" && pwd -P)"; PONTO="${T}/m"; DISCO=""
limpar() {
    mount | grep -q "${PONTO} " && { umount "${PONTO}" 2> /dev/null || diskutil unmount force "${PONTO}" > /dev/null; }
    [ -n "${DISCO}" ] && hdiutil detach -quiet "${DISCO}"
    rm -rf "${T}"
}
trap limpar EXIT
mkdir "${PONTO}"
clang -std=gnu17 -Wall -Wextra -Werror -Wno-unused-parameter -DHAVE_CONFIG_H -I"${NTFS}" -isystem "${NTFS}/include/ntfs-3g" \
    -o "${T}/nomes_no_disco" "${TESTES}/nomes_no_disco.c" "${NTFS}/libntfs-3g/.libs/libntfs-3g.a" -framework CoreFoundation
clang -std=gnu17 -g -O1 -fsanitize=address,undefined -Wall -Wextra -Werror -DHAVE_CONFIG_H -I"${NTFS}" -isystem "${NTFS}/include/ntfs-3g" \
    -I"${NTFS}/src" -o "${T}/teste_nome_curto" "${TESTES}/teste_nome_curto.c" "${NTFS}/src/nome_curto.c"
"${T}/teste_nome_curto"
hdiutil create -quiet -size 200m -layout GPTSPUD -partitionType "Microsoft Basic Data" "${T}/i.dmg"
PART="$(hdiutil attach -nomount "${T}/i.dmg" 2> /dev/null | awk '/Microsoft Basic Data/ {print $1}')"; DISCO="${PART%s*}"
diskutil info "${DISCO}" | grep -q "Disk Image" || { echo "ERRO: ${DISCO} não é imagem"; DISCO=""; exit 1; }
"${SAIDA}/bin/mkntfs" -Q -L NOMES "${PART}" > /dev/null 2>&1
python3 -I "${TESTES}/nomes.py" gerar | "${T}/nomes_no_disco" criar "${PART}"
echo "==> Driver: ${DRIVER}"
FALHOU=0
"${DRIVER}" "${PART/disk/rdisk}" "${PONTO}" -o "local,nobrowse,iosize=1048576,sfmconv,nfconv,streams_interface=openxattr,native_xattr,norecover,volname=NOMES"
for _ in $(seq 1 100); do mount | grep -q "${PONTO} " && break; sleep 0.1; done
mount | grep -q "${PONTO} " || { echo "ERRO: não montou"; exit 1; }
python3 -I "${TESTES}/nomes.py" usar "${PONTO}" || FALHOU=1
for n in $(seq 1 30); do umount "${PONTO}" 2> /dev/null && break; sleep 0.1; done
mount | grep -q "${PONTO} " && { echo "FALHOU: não desmontou"; exit 1; }
sleep 1
"${T}/nomes_no_disco" listar "${PART}" | python3 -I "${TESTES}/nomes.py" conferir || FALHOU=1
"${SAIDA}/bin/ntfsfix" -n "${PART}" | tail -1 || FALHOU=1
[ ${FALHOU} = 0 ] && echo "OK" || { echo "FALHOU"; exit 1; }
