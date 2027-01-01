# Usado por scripts/testar-erro-passageiro.sh. Mistura listagem, consulta, leitura e gravação e conta todo erro que não devia existir.
import collections, errno, multiprocessing as mp, os, random, sys, time
m, segundos, PASTAS = sys.argv[1], int(sys.argv[2]), 600
def preparar():
    for i in range(PASTAS):
        os.mkdir(f"{m}/p{i}")
        for j in range(3): open(f"{m}/p{i}/arquivo {j}.txt", "w").write("x" * 500)
    os.mkdir(f"{m}/grande")
    for i in range(2500): open(f"{m}/grande/Filme.Número.{i:05d}.2026.2160p.WEB-DL.DDP5.1.Atmos.DV.HDR.H.265-GRUPO.mkv", "w").close()
def trabalhar(n, saida):
    random.seed(n); erros = collections.Counter(); feitas = collections.Counter(); fim = time.time() + segundos
    def tenta(nome, f, certo):
        feitas[nome] += 1
        try: r = f()
        except OSError as e: r = e.errno
        if not certo(r): erros[f"{nome}: {errno.errorcode.get(r, r) if isinstance(r, int) else 'resposta errada'}"] += 1
    while time.time() < fim:
        for _ in range(50):
            p = f"{m}/p{random.randrange(PASTAS)}"
            tenta("listar pasta", lambda: {x for x in os.listdir(p) if x.startswith("arquivo")}, lambda r: isinstance(r, set) and len(r) == 3)
            tenta("consultar o que não existe", lambda: os.stat(f"{p}/nao existe {random.random()}"), lambda r: r == errno.ENOENT)
            tenta("consultar o que existe", lambda: os.stat(f"{p}/arquivo 1.txt").st_size, lambda r: r == 500)
        q = f"{p}/novo {n}.bin"; dados = os.urandom(random.randrange(1, 300000))
        def gravar():
            with open(q, "wb") as f: f.write(dados)
            with open(q, "rb") as f: igual = f.read() == dados
            os.remove(q); return "ok" if igual else "diferente"
        tenta("gravar, ler e apagar", gravar, lambda r: r == "ok")
        if random.random() < .3: tenta("listar pasta grande", lambda: set(os.listdir(f"{m}/grande")), lambda r: isinstance(r, set) and len(r) == 2500)
    saida.put((feitas, erros))
if __name__ == "__main__":
    mp.set_start_method("fork"); preparar(); s = mp.Queue()
    ps = [mp.Process(target=trabalhar, args=(n, s)) for n in range(4)]; [p.start() for p in ps]
    feitas, erros = collections.Counter(), collections.Counter()
    for _ in ps: a, b = s.get(timeout=segundos + 60); feitas += a; erros += b
    [p.join() for p in ps]
    for k, v in feitas.items(): print(f"      {v} vezes: {k}")
    for k, v in erros.items(): print(f"      FALHOU {k}, {v} vezes")
    sys.exit(bool(erros))
