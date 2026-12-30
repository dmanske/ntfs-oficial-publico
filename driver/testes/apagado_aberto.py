# Usado por scripts/testar-apagado-aberto.sh. "usar" mexe no volume; "conferir" relê tudo depois de remontar; "segurar" deixa
# arquivos apagados e abertos para o script matar o driver; "depois" confere a limpeza na montagem seguinte.
import errno, os, shutil, sys, time
modo, m = sys.argv[1], sys.argv[2]
N, NOVOS = 30, 20
ruins = 0
def tenta(f):
    try: return f()
    except OSError as e: return errno.errorcode.get(e.errno, e.errno)
def caso(nome, certos, total):
    global ruins
    ruins += certos != total
    print(f"      {'ok    ' if certos == total else 'FALHOU'} {nome}: {certos} de {total}")
def escrever(c, t):
    with open(c, "w") as f: f.write(t)
def ler(c):
    with open(c) as f: return f.read()
def ghosts(): return [os.path.join(r, x) for r, d, a in os.walk(m) for x in d + a if "ghost-ntfs" in x]

if modo == "usar":
    r = {k: 0 for k in ("grava", "duas", "link", "cima", "le", "cria", "apaga", "rmrf", "limpo")}
    for k in range(N):
        b = f"{m}/{k}"; os.mkdir(b)
        # arquivo aberto e apagado; depois nascem outros, que reaproveitam o registro
        f = os.open(b + "/v", os.O_CREAT | os.O_RDWR); os.write(f, b"velho"); os.remove(b + "/v")
        for i in range(NOVOS): escrever(f"{b}/n{i}", "novo!")
        r["grava"] += tenta(lambda: (os.pwrite(f, b"X" * 9000, 0), os.fsync(f), os.fstat(f).st_size)[2]) == 9000 and os.pread(f, 9001, 0) == b"X" * 9000
        tenta(lambda: os.close(f))
        # aberto duas vezes: fechar uma não pode tirar os dados da outra
        f = os.open(b + "/v", os.O_CREAT | os.O_RDWR); g = os.open(b + "/v", os.O_RDONLY); os.remove(b + "/v"); tenta(lambda: os.close(g))
        r["duas"] += tenta(lambda: (os.pwrite(f, b"dois", 0), os.fsync(f))[0]) == 4; tenta(lambda: os.close(f))
        # com hard link: o outro nome fica com os dados
        f = os.open(b + "/v", os.O_CREAT | os.O_RDWR); os.link(b + "/v", b + "/link"); os.remove(b + "/v")
        r["link"] += tenta(lambda: (os.pwrite(f, b"pelo link", 0), os.fsync(f))[0]) == 9; tenta(lambda: os.close(f))
        # salvar por cima de um arquivo aberto
        escrever(b + "/doc", "antes"); f = os.open(b + "/doc", os.O_RDWR); escrever(b + "/tmp", "depois"); os.rename(b + "/tmp", b + "/doc")
        r["cima"] += tenta(lambda: (os.pwrite(f, b"YYYYY", 0), os.fsync(f))[0]) == 5; tenta(lambda: os.close(f))
        # pasta apagada e ainda aberta; depois nascem outras
        os.mkdir(b + "/A"); d = os.open(b + "/A", os.O_RDONLY); os.rmdir(b + "/A")
        for i in range(NOVOS): os.mkdir(f"{b}/P{i}"); escrever(f"{b}/P{i}/x", "novo!")
        certo = ("ENOENT", "ESTALE", "ENXIO")   # ENXIO: o kext já descartou a pasta (2ª operação em diante)
        r["le"] += tenta(lambda: os.open("x", os.O_RDONLY, dir_fd=d)) in certo
        r["cria"] += tenta(lambda: os.open("INTRUSO", os.O_CREAT | os.O_WRONLY, 0o644, dir_fd=d)) in certo
        r["apaga"] += tenta(lambda: os.unlink("x", dir_fd=d)) in certo
        os.close(d)
        # rm -rf de uma pasta com um arquivo dela aberto
        os.makedirs(b + "/R/s"); escrever(b + "/R/s/a", "1"); f = os.open(b + "/R/s/a", os.O_RDONLY)
        e = tenta(lambda: shutil.rmtree(b + "/R")); os.close(f)
        if e: print("         rm -rf:", e)
        r["rmrf"] += e is None
        r["limpo"] += not [x for x in os.listdir(b) if "ghost" in x]
    # arquivos internos do NTFS: só pelo nome exato; nunca podem ser mudados
    interno = 0
    for f in (lambda: os.open(m + "/$UpCase", os.O_WRONLY), lambda: os.open(m + "/$Boot", os.O_WRONLY), lambda: os.open(m + "/$Bitmap", os.O_RDWR),
              lambda: os.truncate(m + "/$Secure", 0), lambda: os.open(m + "/$Extend/x", os.O_CREAT | os.O_WRONLY), lambda: os.unlink(m + "/$Extend/$Reparse")):
        interno += tenta(f) in ("EPERM", "EACCES")
    caso("arquivos internos do NTFS protegidos", interno, 6)
    caso("gravar em arquivo aberto e apagado", r["grava"], N)
    caso("o mesmo, aberto duas vezes", r["duas"], N)
    caso("o mesmo, com hard link", r["link"], N)
    caso("salvar por cima de arquivo aberto e gravar no antigo", r["cima"], N)
    caso("pasta apagada não lê de outra", r["le"], N)
    caso("pasta apagada não cria em outra", r["cria"], N)
    caso("pasta apagada não apaga de outra", r["apaga"], N)
    caso("rm -rf de pasta com arquivo aberto", r["rmrf"], N)
    caso("sem sobra de arquivo escondido na pasta", r["limpo"], N)
elif modo == "segurar":
    abertos = []
    for i in range(5):
        c = f"{m}/segredo{i}"; f = os.open(c, os.O_CREAT | os.O_RDWR); os.write(f, b"segredo"); os.fsync(f); os.remove(c); abertos.append(f)
    # nome parecido, mas da pessoa: não pode ser apagado
    escrever(m + "/.ghost-ntfs-3g-meu", "meu"); escrever(m + "/pronto", "1"); time.sleep(60)
elif modo == "depois":
    print(f"         sobras na raiz antes de montar: {sys.argv[3]}")
    caso("a queda deixou sobras para limpar (o teste vale)", int(int(sys.argv[3]) >= 1), 1)
    g = [x for x in ghosts() if not x.endswith("-meu")]
    caso("sobras removidas ao montar", int(not g), 1)
    caso("arquivo parecido da pessoa continua", int(tenta(lambda: ler(m + "/.ghost-ntfs-3g-meu")) == "meu"), 1)
else:
    novos = sum(ler(f"{m}/{k}/n{i}") == "novo!" for k in range(N) for i in range(NOVOS))
    pastas = sum(sorted(tenta(lambda: os.listdir(f"{m}/{k}/P{i}"))) == ["x"] and ler(f"{m}/{k}/P{i}/x") == "novo!" for k in range(N) for i in range(NOVOS))
    caso("arquivos novos intactos", novos, N * NOVOS)
    caso("pastas novas intactas", pastas, N * NOVOS)
    caso("documento salvo por cima intacto", sum(ler(f"{m}/{k}/doc") == "depois" for k in range(N)), N)
    caso("dados pelo hard link", sum(ler(f"{m}/{k}/link") == "pelo link" for k in range(N)), N)
    g = ghosts(); caso("nenhuma sobra .ghost no disco", int(not g), 1)
    if g: print("        ", len(g), g[:3])
sys.exit(bool(ruins))
