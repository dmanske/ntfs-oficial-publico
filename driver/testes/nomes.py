# Usado por scripts/testar-nomes.sh. "gerar" escreve os nomes que o nomes_no_disco cria na imagem; "usar" mexe neles pelo volume montado;
# "conferir" lê da entrada o que ficou gravado no disco (nomes_no_disco listar).
import errno, os, shutil, sys, tempfile, time, unicodedata
modo, m = sys.argv[1], (sys.argv + [""])[2]
P = lambda n: chr(0xF000 + n)                       # área privada: P(0x22) é o ":" do Windows
LONGOS = {"chines": "文" * 100 + ".txt", "russo": "ж" * 130, "emoji": "😀" * 64 + ".txt", "maximo": "文" * 255, "acento": "é" * 125 + ".txt",
          "irmaoA": "文" * 90 + "A.txt", "irmaoB": "文" * 90 + "B.txt", "salvar": "ж" * 140 + ".doc", "mover": "ж" * 141 + ".doc",
          "apagar": "ж" * 142 + ".doc", "renomear": "ж" * 143 + ".doc", "coreano": "한" * 86 + ".txt"}
PASTA = "文" * 95 + " pasta"
MUITOS = int(os.environ.get("MUITOS", 1000))
ruins = 0
def caso(nome, ok, extra=""):
    global ruins
    ruins += not ok
    print(f"      {'ok    ' if ok else 'FALHOU'} {nome}{'' if ok else '  ' + str(extra)[:300]}")
def tenta(f):
    try: return f()
    except (OSError, UnicodeError) as e: return errno.errorcode.get(getattr(e, "errno", 0), type(e).__name__)
def escrever(c, t):
    with open(c, "w") as f: f.write(t)
    return "ok"
def ler(c):
    with open(c) as f: return f.read()
def nomes(d): return [n for n in os.listdir(os.fsencode(d)) if not n.startswith(b".")]
def por_texto(d):
    r = {}
    for n in nomes(d):
        c = os.path.join(os.fsencode(d), n)
        if tenta(lambda: os.path.isfile(c)) is True: r[tenta(lambda: ler(c))] = c
    return r

if modo == "gerar":
    print("d\t\tlongos\t"); print("d\t\tmuitos\t"); print("d\t\tproibidos\t"); print("d\t\toutra\t"); print("d\t\tgemeos\t")
    print("f\tgemeos\ta:b\tcru"); print(f"f\tgemeos\ta{P(0x22)}b\tprivado")
    print("d\t\tnfd\t"); print(f"f\tnfd\t{unicodedata.normalize('NFD', 'é' * 100 + '文' * 20)}.txt\tnfd")
    for k, n in LONGOS.items(): print(f"f\tlongos\t{n}\t{k}")
    print(f"d\tlongos\t{PASTA}\t"); print(f"f\tlongos/{PASTA}\tdentro.txt\tdentro")
    for i in range(MUITOS): print(f"f\tmuitos\t{'文' * 90}{i:04d}.txt\t{i}")
    for n in ("real:dois", "del:me", "ren:de"): print(f"f\tproibidos\t{n}\t{n}")

elif modo == "usar":
    L = m + "/longos"
    ns = nomes(L)
    print("   nome longo")
    caso("todos aparecem na lista", len(ns) == len(LONGOS) + 1, len(ns))
    caso("nenhum cortado no meio de uma letra", all(isinstance(tenta(lambda: n.decode()), str) and tenta(lambda: n.decode()) != "UnicodeDecodeError" for n in ns))
    caso("cabem em 255 bytes", all(len(n) <= 255 for n in ns))
    caso("nenhum repetido", len(set(ns)) == len(ns), len(set(ns)))
    t = por_texto(L)
    caso("todos abrem, cada um com o seu conteúdo", all(k in t for k in LONGOS), [k for k in LONGOS if k not in t])
    if not all(k in t for k in LONGOS):
        print("      (sem abrir, o resto não dá para testar)")
    else:
        caso("a extensão continua", all(t[k].endswith(os.fsencode(os.path.splitext(n)[1])) for k, n in LONGOS.items()))
        caso("abre também com os acentos juntos (NFC)", ler(unicodedata.normalize("NFC", os.fsdecode(t["acento"]))) == "acento")
        caso("código errado não abre outro arquivo", tenta(lambda: ler(t["irmaoA"][:-5] + b"@.txt")) == "ENOENT"
             and tenta(lambda: ler(t["irmaoA"][:-12] + b"00000000.txt")) == "ENOENT")
        pasta = [os.path.join(os.fsencode(L), n) for n in ns if os.path.isdir(os.path.join(os.fsencode(L), n))]
        caso("pasta de nome longo abre e aceita arquivo novo", len(pasta) == 1 and por_texto(pasta[0]).keys() == {"dentro"}
             and tenta(lambda: escrever(pasta[0] + b"/novo.txt", "novo")) == "ok")
        caso("gravar nele", tenta(lambda: escrever(t["chines"], "mudado")) == "ok" and ler(t["chines"]) == "mudado")
        escrever(L + "/tmp", "salvo"); r = tenta(lambda: os.replace(L + "/tmp", t["salvar"]))
        caso("salvar por cima (grava ao lado e troca): o mesmo nome continua abrindo", r is None and tenta(lambda: ler(t["salvar"])) == "salvo", r)
        novo = os.path.join(os.fsencode(m), b"outra", os.path.basename(t["mover"])); r = tenta(lambda: os.rename(t["mover"], novo))
        caso("mover para outra pasta", r is None and tenta(lambda: ler(novo)) == "mover" and not os.path.exists(t["mover"]), r)
        r = tenta(lambda: os.rename(t["renomear"], L + "/curto.doc"))
        caso("renomear", r is None and ler(L + "/curto.doc") == "renomear" and not os.path.exists(t["renomear"]), r)
        r = tenta(lambda: os.remove(t["apagar"]))
        caso("apagar", r is None and not os.path.exists(t["apagar"]), r)
        os.remove(t["irmaoA"]); caso("apagar um não mexe no parecido", tenta(lambda: ler(t["irmaoB"])) == "irmaoB" and not os.path.exists(t["irmaoA"]))
    escrever(m + "/abc~0123ABCD.txt", "comum"); caso("nome comum que parece encurtado", ler(m + "/abc~0123ABCD.txt") == "comum")
    r = []; os.mkdir(m + "/cima")               # 237 letras + 19 do nome temporário = 256, que não cabe no byte do tamanho
    for n in (200, 236, 237, 240, 255):
        a = m + "/cima/" + "a" * n; escrever(a, "1"); escrever(m + "/tmp", "2"); e = tenta(lambda: os.replace(m + "/tmp", a))
        if e or ler(a) != "2": r.append((n, e))
    caso("salvar por cima de nome de 200 a 255 letras", not r, r)
    caso("sem deixar arquivo perdido na pasta", len(nomes(m + "/cima")) == 5, [n[:20] for n in nomes(m + "/cima") if len(n) < 200])
    i = time.time(); ns = nomes(m + "/muitos"); ok = sum(tenta(lambda: os.stat(os.path.join(os.fsencode(m), b"muitos", n)).st_size) in (1, 2, 3, 4) for n in ns)
    caso(f"{MUITOS} nomes longos numa pasta: todos abrem ({time.time() - i:.1f} s)", ok == MUITOS and time.time() - i < 10, ok)

    N = m + "/nfd"; a = os.path.join(os.fsencode(N), nomes(N)[0]); escrever(N + "/tmp", "novo"); r = tenta(lambda: os.replace(N + "/tmp", a))
    caso("nome longo gravado com acento separado (Linux): abre e salva por cima", r is None and tenta(lambda: ler(a)) == "novo" and len(nomes(N)) == 1, (r, len(nomes(N))))

    print("   caracteres especiais")
    E = m + "/especiais"; os.mkdir(E)
    feitos = {f"lit{P(0x22)}x": "lit:x", f"q{P(0x25)}": "q?", f"ctl{P(1)}x": "ctl\x01x", f"fim{P(0x29)}": "fim.", f"esp{P(0x28)}": "esp "}
    for n in feitos: escrever(f"{E}/{n}", n)
    caso("abre pelo nome com que foi criado", all(tenta(lambda: ler(f"{E}/{n}")) == n for n in feitos))
    caso("aparece com o caractere do Mac", sorted(os.listdir(E)) == sorted(feitos.values()), os.listdir(E))
    caso("os dois jeitos de escrever são o mesmo arquivo", all(tenta(lambda: ler(f"{E}/{v}")) == n for n, v in feitos.items()))
    os.mkdir(f"{E}/dir{P(0x22)}x"); os.symlink("lit:x", f"{E}/lnk{P(0x25)}"); escrever(E + "/n", "n"); os.rename(E + "/n", f"{E}/mv{P(0x27)}x")
    caso("pasta, link e renomear", os.path.isdir(E + "/dir:x") and os.readlink(E + "/lnk?") == "lit:x" and ler(E + "/mv|x") == "n")
    escrever(f"{E}/ap{P(0x22)}1", ""); escrever(f"{E}/ap{P(0x22)}2", "")
    r = (tenta(lambda: os.remove(f"{E}/ap{P(0x22)}1")), tenta(lambda: os.remove(E + "/ap:2")))
    caso("apagar pelos dois jeitos", r == (None, None) and not [n for n in os.listdir(E) if n.startswith("ap")], r)
    comuns = ["a:b", "ponto.", "espaco ", "maca\uf8ff", f"meio{P(0x29)}x", "ação.txt", '"*<>?\\|']
    for n in comuns: escrever(f"{E}/{n}", n)
    caso("nomes que já funcionavam", all(ler(f"{E}/{n}") == n for n in comuns)
         and {unicodedata.normalize("NFC", n) for n in os.listdir(E)} >= set(comuns), os.listdir(E))
    D = m + "/proibidos"; d = por_texto(D)
    caso("arquivo que já tinha ':' no disco: abre, grava, renomeia, apaga", len(d) == 3 and tenta(lambda: escrever(d["real:dois"], "ok!")) == "ok"
         and ler(d["real:dois"]) == "ok!" and tenta(lambda: os.remove(d["del:me"])) is None and tenta(lambda: os.rename(d["ren:de"], D + "/bom")) is None
         and len(nomes(D)) == 2, d)
    # o mesmo arquivo por dois nomes: renomear de um para o outro não pode apagar (XNU deixa chegar ao driver?)
    r = []
    for de, para in ((f"al{P(0x22)}1", "al:1"), ("al:2", f"al{P(0x22)}2"), ("alé3", unicodedata.normalize("NFD", "alé3")), ("al4", "al4")):
        escrever(f"{E}/{de}", "vivo"); e = tenta(lambda: os.rename(f"{E}/{de}", f"{E}/{para}"))
        if e or tenta(lambda: ler(f"{E}/{para}")) != "vivo": r.append((ascii(de), e))
    caso("renomear para o outro jeito do mesmo nome não apaga", not r, r)
    escrever(E + "/h1", "h"); os.link(E + "/h1", E + "/h2"); e = tenta(lambda: os.rename(E + "/h1", E + "/h2"))
    caso("renomear um hard link por cima do outro não apaga", e is None and tenta(lambda: ler(E + "/h2")) == "h", e)
    # procurar antes de criar: o "não existe" guardado não pode valer depois
    r = []
    for antes, cria in (("nc:1", f"nc{P(0x22)}1"), (f"nc{P(0x22)}2", "nc:2"), (f"nc5{P(0x29)}", "nc5."), ("nc6 ", f"nc6{P(0x28)}"), (unicodedata.normalize("NFD", "ncé3"), "ncé3"), ("ncé4", unicodedata.normalize("NFD", "ncé4"))):
        assert not os.path.exists(f"{E}/{antes}"); escrever(f"{E}/{cria}", "x")
        if tenta(lambda: ler(f"{E}/{antes}")) != "x": r.append(ascii(antes))
    caso("achar pelo outro jeito, tendo procurado antes de criar", not r, r)
    # ':' de verdade ao lado de U+F022 na mesma pasta: o Mac mostra os nomes trocados
    G = m + "/gemeos"; g = por_texto(G)
    r = tenta(lambda: os.rename(g["privado"], g["cru"]))
    caso("gêmeos ':' e U+F022: um por cima do outro", r is None and list(por_texto(G)) == ["privado"] and len(nomes(G)) == 1, (r, nomes(G)))
    with tempfile.TemporaryDirectory() as o:
        for n in feitos: os.makedirs(f"{o}/c/{n}"); escrever(f"{o}/c/{n}/{n}", n)
        r = os.spawnlp(os.P_WAIT, "cp", "cp", "-R", o + "/c", m + "/copia")
        caso("copiar uma pasta com esses nomes vai até o fim", r == 0 and all(tenta(lambda: ler(f"{m}/copia/{n}/{n}")) == n for n in feitos), r)

elif modo == "conferir":
    u = lambda h: bytes.fromhex(h).decode("utf-16-be", "surrogatepass")
    disco = [tuple(map(u, l.rstrip("\n").split("\t"))) for l in sys.stdin]
    disco = [(p, unicodedata.normalize("NFC", n)) for p, n in disco if n not in (".", "..")]
    tem = lambda p, n: (p, n) in disco
    print("   no disco, depois de desmontar")
    ruim = [x for x in disco if x[0] != "proibidos" and (set(x[1]) & set('"*:<>?\\|') or any(ord(c) < 32 for c in x[1]) or x[1][-1] in ". ")]
    caso("nenhum nome novo que o Windows não aceita", not ruim, ruim)
    caso("os caracteres especiais ficaram na área privada", all(tem("especiais", n) for n in (f"lit{P(0x22)}x", f"q{P(0x25)}", f"a{P(0x22)}b", f"fim{P(0x29)}", f"mv{P(0x27)}x")))
    caso("nome longo inteiro depois de gravar, salvar por cima e mover", tem("longos", LONGOS["chines"]) and tem("longos", LONGOS["salvar"])
         and tem("outra", LONGOS["mover"]) and tem("longos", PASTA) and tem("longos", LONGOS["acento"]))
    fora = [n for p, n in disco if p == "longos" and n not in LONGOS.values() and n not in (PASTA, "curto.doc")]
    caso("nada a mais na pasta (sobra, nome encurtado)", not fora and not [n for p, n in disco if ".ntfs-3g-" in n or "ghost" in n], fora)
sys.exit(ruins > 0)
