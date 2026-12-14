#!/usr/bin/env python3
"""Download de torrent simulado numa imagem de disco de TESTE: arquivo de N GB em peças de 4 MiB, cada peça gravada uma
vez (16 KiB por vez, em ordem embaralhada) por 8 threads, e fsync no fim. Mede MB/s até o disco e a gravação mais
demorada. 09/12/2026: modo antigo (assíncrono) 55 MB/s com uma gravação presa 69 s; 0.2.5 (cache de blocos) 170 MB/s,
pior gravação 0,19 s (docs/correcoes/2026-12-09_congelamento-com-gravacao-assincrona.md).

    python3 -I scripts/testar-download-simulado.py /Volumes/<imagem de teste>/dl.bin [GB]
"""
import os, sys, time, random, threading
dst = sys.argv[1]; gb = float(sys.argv[2]) if len(sys.argv) > 2 else 4
PECA, BLOCO, TH = 4 << 20, 16 << 10, 8
tam = int(gb * (1 << 30)) // PECA * PECA
with open(dst, "wb") as f: f.truncate(tam)
pecas = list(range(tam // PECA)); random.Random(1).shuffle(pecas)
dados = os.urandom(PECA)
pior = [0.0] * TH; fechar = [0.0] * TH
def t(i):
    r = random.Random(i); fd = os.open(dst, os.O_WRONLY)
    for p in pecas[i::TH]:
        blocos = list(range(PECA // BLOCO)); r.shuffle(blocos)
        for b in blocos:
            a = time.monotonic()
            os.pwrite(fd, dados[b*BLOCO:(b+1)*BLOCO], p*PECA + b*BLOCO)
            pior[i] = max(pior[i], time.monotonic() - a)
    a = time.monotonic(); os.fsync(fd); os.close(fd); fechar[i] = time.monotonic() - a
ini = time.monotonic()
ths = [threading.Thread(target=t, args=(i,)) for i in range(TH)]
[x.start() for x in ths]; [x.join() for x in ths]
total = time.monotonic() - ini
print(f"download simulado {tam>>20} MB (cada peça uma vez): {total:.1f} s = {(tam>>20)/total:.0f} MB/s até o disco; "
      f"gravação mais demorada {max(pior):.2f} s; fsync+close mais demorado {max(fechar):.1f} s")
os.unlink(dst)
