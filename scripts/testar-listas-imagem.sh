#!/bin/bash
# Lista a mesma pasta com vários programas ao mesmo tempo (patches 0011 e 0012), numa imagem de disco. Não toca em disco de verdade.
#   bash scripts/testar-listas-imagem.sh                    driver de build/out/bin (o recém-compilado)
#   bash scripts/testar-listas-imagem.sh <outro driver>     ex.: o instalado, para comparar
# Precisa do kext instalado e carregado. Menos de 1 min.
set -euo pipefail
source "$(dirname "$0")/config.sh"
DRIVER="${1:-${SAIDA}/bin/${NOME}}"
T="$(mktemp -d)"; IMG="${T}/listas.dmg"; PONTO="${T}/m"; DISCO=""
limpar() {
    mount | grep -q "${T}/m " && { umount "${PONTO}" || diskutil unmount force "${PONTO}" >/dev/null; }
    [ -n "${DISCO}" ] && hdiutil detach -quiet "${DISCO}"
    rm -rf "${T}"
}
trap limpar EXIT
clang -O2 -Wall -Wextra -Werror -o "${T}/listar" "${RAIZ}/driver/testes/listar_pasta.c"
mkdir "${PONTO}"
hdiutil create -quiet -size 100m -layout GPTSPUD -partitionType "Microsoft Basic Data" "${IMG}"
PART="$(hdiutil attach -nomount "${IMG}" | awk '/Microsoft Basic Data/ {print $1}')"
DISCO="${PART%s*}"
diskutil info "${DISCO}" | grep -q "Disk Image" || { echo "ERRO: ${DISCO} não é imagem"; DISCO=""; exit 1; }
"${SAIDA}/bin/mkntfs" -Q -L LISTAS "${PART}" > /dev/null 2>&1
echo "==> Driver: ${DRIVER}"
"${DRIVER}" "${PART/disk/rdisk}" "${PONTO}" -o "local,nobrowse,iosize=1048576,sfmconv,nfconv,streams_interface=openxattr,native_xattr,norecover,volname=LISTAS"
for _ in $(seq 1 20); do mount | grep -q "${T}/m " && break; sleep 0.5; done
mount | grep -q "${T}/m " || { echo "ERRO: não montou"; exit 1; }

criar() { python3 -I -c 'import os,sys
os.mkdir(sys.argv[1])
for i in range(int(sys.argv[2])): open(f"{sys.argv[1]}/Filme.Número.{i:05d}.2026.2160p.WEB-DL.DDP5.1.Atmos.DV.HDR.H.265-GRUPO.mkv","w").close()' "$1" "$2"; }
criar "${PONTO}/filmes" 138; criar "${PONTO}/muitos" 3000; mkdir "${PONTO}/vazia"
FALHOU=0
caso() { echo "   $1"; shift; "${T}/listar" "$@" || FALHOU=1; }
for m in readdir bulk; do
    caso "${m}: 1 programa, 138 itens"  "${PONTO}/filmes" 138 1 40 ${m}
    caso "${m}: 2 programas, 138 itens" "${PONTO}/filmes" 138 2 40 ${m}
    caso "${m}: 6 programas, 138 itens" "${PONTO}/filmes" 138 6 40 ${m}
    caso "${m}: 3 programas, 3.000 itens" "${PONTO}/muitos" 3000 3 5 ${m}
    caso "${m}: 2 programas, pasta vazia" "${PONTO}/vazia" 0 2 20 ${m}
done
echo "   5 programas, 138 itens, com arquivos nascendo e sumindo (patch 0012)"
python3 -I - "${PONTO}/filmes" <<'PY' || FALHOU=1
import multiprocessing as m, os, sys, time
pasta = sys.argv[1]; fixos = set(os.listdir(pasta)); fim = time.time() + 12
def mudar():
    i = 0
    while time.time() < fim:
        i += 1; nome = f"{pasta}/{'0' if i % 2 else 'z'} novo {i % 7}.part"
        open(nome, "w").close(); time.sleep(0.001); os.remove(nome)
def ler(saida):
    vezes = repetidas = faltando = 0
    while time.time() < fim:
        nomes = os.listdir(pasta); vezes += 1
        repetidas += len(nomes) != len(set(nomes)); faltando += not fixos <= set(nomes)
    saida.put((vezes, repetidas, faltando))
m.set_start_method("fork"); saida = m.Queue()
ps = [m.Process(target=mudar, daemon=True)] + [m.Process(target=ler, args=(saida,), daemon=True) for _ in range(5)]
[p.start() for p in ps]; r = [saida.get(timeout=30) for _ in range(5)]; [p.join() for p in ps]
v, rep, falta = map(sum, zip(*r))
print(f"      {v} listagens: {rep} com nome repetido, {falta} com nome faltando")
sys.exit(bool(rep or falta or any(p.exitcode for p in ps)))
PY
echo "   1 programa, 3.000 itens, 10 vezes:"; time "${T}/listar" "${PONTO}/muitos" 3000 1 10 readdir || FALHOU=1
echo "   apagar a pasta de 3.000 com outro programa listando"
( while [ -d "${PONTO}/muitos" ]; do ls -f "${PONTO}/muitos" > /dev/null 2>&1 || true; done ) & OUTRO=$!
rm -rf "${PONTO}/muitos" || { echo "      FALHOU: rm"; FALHOU=1; kill ${OUTRO} 2>/dev/null; }
wait ${OUTRO} || true
[ -d "${PONTO}/muitos" ] && FALHOU=1 || echo "      apagada"
umount "${PONTO}"; sleep 1
"${SAIDA}/bin/ntfsfix" -n "${PART}" | tail -2 || { echo "FALHOU: ntfsfix"; FALHOU=1; }
[ ${FALHOU} = 0 ] && echo "OK: todas as listagens completas" || { echo "FALHOU: houve listagem incompleta"; exit 1; }
