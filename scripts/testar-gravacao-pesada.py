#!/usr/bin/env python3
"""Reprodução do congelamento com torrent (08/12/2026) num disco de TESTE, nunca num disco real.

Imita o qBittorrent: 8 threads gravando pedaços de 16 KiB em posições aleatórias de um arquivo grande. Mede a
gravação e o close mais demorados (no teste de 09/12/2026 com a 0.2.3, o close ficou ~400 s preso: o macOS empurra
para o driver, de uma vez, o que acumulou). Ao mesmo
tempo, outra thread mede quanto o volume demora para responder a uma coisa simples (criar, gravar e apagar um
arquivo de 4 KB, como o Finder faz o tempo todo). No fim, mede quanto o fsync demora (o que ainda estava só na
memória).

Com a 0.2.3/0.2.4 (montagem assíncrona, nosyncwrites) o macOS junta GBs na memória e despeja no driver de uma vez:
esperado falhar. Com o cache de blocos (0.2.5, síncrono como o Tuxera): esperado passar.

    python3 -I scripts/testar-gravacao-pesada.py /Volumes/<imagem de teste> [GB do arquivo] [segundos] [pecas]

Sem "pecas": cada 16 KiB num lugar sorteado do arquivo inteiro (o pior caso). Com "pecas": como um torrent de verdade,
cada thread sorteia uma peça de 4 MiB e grava os 256 pedaços dela (em ordem embaralhada) antes de passar à próxima.

Sai com 0 se passou, 1 se falhou. Docs: docs/correcoes/2026-12-09_congelamento-com-gravacao-assincrona.md
"""
import os
import random
import subprocess
import sys
import threading
import time

LIMITE_RESPOSTA = 2.0   # segundos: acima disso o Finder/qBittorrent já parecem travados
LIMITE_FSYNC = 10.0     # segundos para gravar no disco o que ficou na memória
PEDACO = 16 * 1024
THREADS = 8


def modo_de_montagem(ponto):
    linha = [l for l in subprocess.run(["mount"], capture_output=True, text=True).stdout.splitlines()
             if f" on {ponto} (" in l]
    return linha[0] if linha else "?"


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    ponto = sys.argv[1].rstrip("/")
    gb = float(sys.argv[2]) if len(sys.argv) > 2 else 6
    segundos = float(sys.argv[3]) if len(sys.argv) > 3 else 60
    por_peca = len(sys.argv) > 4 and sys.argv[4] == "pecas"
    peca = 4 * 1024 * 1024
    montagem = modo_de_montagem(ponto)
    if "ntfsoficial" not in montagem:
        print(f"ERRO: {ponto} não está montado pelo NTFS Oficial: {montagem}")
        return 2
    print(f"Montagem: {montagem}")
    print("Padrão: " + ("peças de 4 MiB (como torrent)" if por_peca else "16 KiB espalhados pelo arquivo todo"))

    pasta = os.path.join(ponto, "teste-gravacao-pesada")
    os.makedirs(pasta, exist_ok=True)
    grande = os.path.join(pasta, "torrent.bin")
    tamanho = int(gb * 1024 ** 3) // PEDACO * PEDACO
    print(f"Criando arquivo de {gb:g} GB…")
    with open(grande, "wb") as f:
        f.truncate(tamanho)

    aleatorio = os.urandom(64 * 1024 * 1024)
    fim = time.monotonic() + segundos
    gravado = [0] * THREADS
    pior_gravacao = [0.0] * THREADS
    fechar = [0.0] * THREADS        # o close empurra para o driver o que o macOS acumulou
    respostas = []          # (instante, duração)
    parar = threading.Event()

    def gravador(i):
        r = random.Random(i)
        fd = os.open(grande, os.O_WRONLY)
        fila = []
        try:
            while time.monotonic() < fim:
                if por_peca:
                    if not fila:
                        base = r.randrange(tamanho // peca) * peca
                        fila = [base + k * PEDACO for k in range(peca // PEDACO)]
                        r.shuffle(fila)
                    pos = fila.pop()
                else:
                    pos = r.randrange(tamanho // PEDACO) * PEDACO
                ini = r.randrange(len(aleatorio) - PEDACO)
                t = time.monotonic()
                gravado[i] += os.pwrite(fd, aleatorio[ini:ini + PEDACO], pos)
                pior_gravacao[i] = max(pior_gravacao[i], time.monotonic() - t)
        finally:
            t = time.monotonic()
            os.close(fd)
            fechar[i] = time.monotonic() - t

    def sonda():
        n = 0
        inicio = time.monotonic()
        while not parar.is_set():
            t0 = time.monotonic()
            nome = os.path.join(pasta, f"sonda-{n % 4}.txt")
            with open(nome, "wb") as f:
                f.write(b"x" * 4096)
            os.unlink(nome)
            respostas.append((t0 - inicio, time.monotonic() - t0))
            n += 1
            time.sleep(0.25)

    t_sonda = threading.Thread(target=sonda, daemon=True)
    t_sonda.start()
    grav = [threading.Thread(target=gravador, args=(i,)) for i in range(THREADS)]
    t0 = time.monotonic()
    for t in grav:
        t.start()
    ultimo = 0
    while any(t.is_alive() for t in grav):
        time.sleep(5)
        total = sum(gravado)
        print(f"  {time.monotonic() - t0:5.0f} s: {total / 1024 ** 2:8.0f} MB pedidos "
              f"({(total - ultimo) / 1024 ** 2 / 5:6.1f} MB/s)", flush=True)
        ultimo = total
    for t in grav:
        t.join()
    duracao = time.monotonic() - t0

    t1 = time.monotonic()
    fd = os.open(grande, os.O_WRONLY)
    os.fsync(fd)
    os.close(fd)
    fsync = time.monotonic() - t1
    parar.set()
    t_sonda.join(timeout=30)

    pior = max(respostas, key=lambda r: r[1]) if respostas else (0, 0)
    lentas = sum(1 for _, d in respostas if d > LIMITE_RESPOSTA)
    total = sum(gravado)
    print()
    print(f"Gravação: {total / 1024 ** 2:.0f} MB em {duracao:.0f} s = {total / 1024 ** 2 / duracao:.1f} MB/s (pedidos)")
    print(f"Gravação de 16 KiB mais demorada: {max(pior_gravacao):.2f} s; o teste pediu {segundos:g} s e levou "
          f"{duracao:.0f} s")
    print(f"Fechar o arquivo (close) mais demorado: {max(fechar):.2f} s")
    print(f"Resposta do volume: {len(respostas)} medidas, pior {pior[1]:.2f} s (aos {pior[0]:.0f} s), "
          f"{lentas} acima de {LIMITE_RESPOSTA:g} s")
    print(f"fsync no fim (o que ainda estava na memória): {fsync:.2f} s")

    os.unlink(grande)
    os.rmdir(pasta)
    falhou = pior[1] > LIMITE_RESPOSTA or fsync > LIMITE_FSYNC or max(pior_gravacao) > LIMITE_RESPOSTA or max(fechar) > LIMITE_FSYNC
    print("FALHOU" if falhou else "PASSOU", f"(limites: gravação e resposta {LIMITE_RESPOSTA:g} s, close e fsync {LIMITE_FSYNC:g} s)")
    return 1 if falhou else 0


if __name__ == "__main__":
    sys.exit(main())
