/*
 * Teste da leitura antecipada do cache de blocos (driver/patches/0010). Um arquivo comum faz o papel do disco e uma
 * cópia na memória diz o que tem de estar em cada byte. Rodar: bash scripts/testar-cache-blocos.sh
 *
 * Casos (os ganchos cache_blocos_teste_* só existem na compilação de teste e deixam o teste parar a thread de
 * leitura antecipada no ponto exato em que a corrida acontece):
 *  1. leitura sequencial devolve os mesmos bytes (passos de 1 MiB, 128 KiB e 300000 bytes) e a maior parte vem dos
 *     buffers antecipados; com NTFSOFICIAL_LEITURA_ANTECIPADA=0 nada vem deles e os bytes são os mesmos;
 *  2. gravação com o buffer PRONTO e com o buffer EM LEITURA (parado depois do pread, com dado velho): a leitura
 *     seguinte nunca devolve o dado velho, mesmo depois de o bloco do cache ter sido expulso;
 *  3. página suja (ou em descarga) no cache: o trecho não é adiantado (o disco ainda tem o dado velho);
 *  4. erro na antecipação é descartado e o pedido real lê de novo; erro real do disco chega ao pedido real;
 *  5. fim do disco (último buffer pela metade, pedido depois do fim);
 *  6. fork com um buffer em leitura: o filho não fica esperando uma thread que não existe;
 *  7. destruir com a antecipação em andamento;
 *  8. dois fluxos juntos e os blocos de metadados continuam no cache (a cópia grande não os expulsa);
 *  9. mistura aleatória de gravações e fluxos sequenciais contra a cópia da memória.
 * Compilar com -DSEM_ANTECIPADA para rodar contra a 0009 (sem a 0010): os casos que exigem antecipação falham.
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "cache_blocos.h"

#define MIB (1LL << 20)

#ifdef SEM_ANTECIPADA
int64_t cache_blocos_antecipada_bytes(struct cache_blocos *c) { (void)c; return 0; }
int (*cache_blocos_teste_antecipada)(int64_t, int64_t);
int (*cache_blocos_teste_leitura)(int64_t, int64_t);
#else
extern int (*cache_blocos_teste_antecipada)(int64_t off, int64_t tam);
extern int (*cache_blocos_teste_leitura)(int64_t off, int64_t tam);
#endif
extern void (*cache_blocos_teste_fatia)(void);

static int falhas;
#define CONFERIR(cond, ...) do { if (!(cond)) { falhas++; printf("FALHOU (%s:%d): ", __FILE__, __LINE__); \
	printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint64_t semente = 0x2545F4914F6CDD1DULL;
static uint64_t aleatorio(void)
{
	semente ^= semente << 13;
	semente ^= semente >> 7;
	semente ^= semente << 17;
	return semente;
}

static void encher(char *p, int64_t n)
{
	int64_t i = 0;

	for (; i + 8 <= n; i += 8) {
		uint64_t v = aleatorio();
		memcpy(p + i, &v, 8);
	}
	for (; i < n; i++)
		p[i] = (char)aleatorio();
}

/* Disco de teste de tamanho T (esparso); os primeiros `cheio` bytes recebem conteúdo aleatório (arquivo e cópia). */
static int disco(const char *nome, int64_t T, int64_t cheio, char **ref)
{
	int fd = open(nome, O_RDWR | O_CREAT | O_TRUNC, 0600);

	if (fd < 0 || ftruncate(fd, T)) {
		perror("disco de teste");
		exit(2);
	}
	*ref = calloc(1, (size_t)T);
	encher(*ref, cheio);
	if (pwrite(fd, *ref, (size_t)cheio, 0) != cheio) {
		perror("preencher");
		exit(2);
	}
	return fd;
}

static struct cache_blocos *criar(int fd, int64_t T, const char *ligada)
{
	setenv("NTFSOFICIAL_LEITURA_ANTECIPADA", ligada, 1);
	return cache_blocos_criar(fd, 512, T);
}

static void esperar_ms(int ms) { usleep((useconds_t)ms * 1000); }

/* Lê de ini até fim em pedidos de `passo` bytes e confere com a cópia. Devolve 1 se tudo igual. */
static int sequencial(struct cache_blocos *c, const char *ref, int64_t ini, int64_t fim, int64_t passo, const char *rotulo)
{
	char *buf = malloc((size_t)passo);
	int ok = 1;

	for (int64_t off = ini; off < fim && ok; off += passo) {
		int64_t n = fim - off < passo ? fim - off : passo;
		int64_t r = cache_blocos_ler(c, buf, n, off);

		if (r != n || memcmp(buf, ref + off, (size_t)n)) {
			CONFERIR(0, "%s: leitura em %lld (%lld bytes) devolveu %lld ou dado diferente", rotulo,
				(long long)off, (long long)n, (long long)r);
			ok = 0;
		}
	}
	free(buf);
	return ok;
}

/* Lê o disco todo em pedidos pequenos e distantes: expulsa todos os blocos do cache (que são 32). */
static void expulsar_blocos(struct cache_blocos *c, int64_t a_partir_de)
{
	char b[4096];

	for (int k = 0; k < 40; k++)
		cache_blocos_ler(c, b, sizeof(b), a_partir_de + (int64_t)k * 16 * MIB);
}

/* ---- ganchos ---- */
static pthread_mutex_t g_trava = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_sinal = PTHREAD_COND_INITIALIZER;
static int64_t g_off;
static int g_chegou, g_liberar;
static int64_t g_erro_off = -1;
static int64_t g_erro_ini, g_erro_fim;
static int g_leituras;

/* Para a thread depois do pread de g_off (com o dado "velho" já na mão) até o teste liberar. */
static int gancho_porta(int64_t off, int64_t tam)
{
	(void)tam;
	pthread_mutex_lock(&g_trava);
	if (off == g_off && !g_chegou) {
		g_chegou = 1;
		pthread_cond_broadcast(&g_sinal);
		while (!g_liberar)
			pthread_cond_wait(&g_sinal, &g_trava);
	}
	pthread_mutex_unlock(&g_trava);
	return 0;
}

static void porta_armar(int64_t off)
{
	pthread_mutex_lock(&g_trava);
	g_off = off;
	g_chegou = g_liberar = 0;
	pthread_mutex_unlock(&g_trava);
}

static int porta_esperar_chegar(void)
{
	struct timespec limite;
	int r = 0;

	clock_gettime(CLOCK_REALTIME, &limite);
	limite.tv_sec += 5;
	pthread_mutex_lock(&g_trava);
	while (!g_chegou && !r)
		r = pthread_cond_timedwait(&g_sinal, &g_trava, &limite);
	pthread_mutex_unlock(&g_trava);
	return !r;
}

static void porta_liberar(void)
{
	pthread_mutex_lock(&g_trava);
	g_liberar = 1;
	pthread_cond_broadcast(&g_sinal);
	pthread_mutex_unlock(&g_trava);
}

static int gancho_erro(int64_t off, int64_t tam)
{
	return (off < g_erro_fim && off + tam > g_erro_ini) ? EIO : 0;
}

static int gancho_conta(int64_t off, int64_t tam)
{
	(void)off; (void)tam;
	g_leituras++;
	return 0;
}

static int gancho_erro_antecipada(int64_t off, int64_t tam)
{
	(void)tam;
	return off == g_erro_off ? EIO : 0;
}

static int gancho_demora(int64_t off, int64_t tam)
{
	(void)off; (void)tam;
	esperar_ms(300);
	return 0;
}

static void zerar_ganchos(void)
{
	cache_blocos_teste_antecipada = NULL;
	cache_blocos_teste_leitura = NULL;
	cache_blocos_teste_fatia = NULL;
}

/* ---- casos ---- */

static void caso_sequencial(const char *nome)
{
	const int64_t T = 256 * MIB, passos[] = { MIB, 128 * 1024, 300000 };
	char *ref;
	int fd = disco(nome, T, T, &ref);

	for (int i = 0; i < 3; i++) {
		struct cache_blocos *c = criar(fd, T, "1");
		int64_t ant;

		sequencial(c, ref, 0, T, passos[i], "sequencial");
		ant = cache_blocos_antecipada_bytes(c);
		CONFERIR(ant > T / 2, "passo %lld: só %lld MiB de %lld vieram da antecipação", (long long)passos[i],
			(long long)(ant / MIB), (long long)(T / MIB));
		cache_blocos_destruir(c);
	}
	struct cache_blocos *c = criar(fd, T, "0");
	sequencial(c, ref, 0, T, MIB, "desligada");
	CONFERIR(cache_blocos_antecipada_bytes(c) == 0, "desligada por variável: algo veio da antecipação");
	cache_blocos_destruir(c);
	close(fd);
	free(ref);
	printf("1. sequencial e desligar pela variável: ok se nada acima\n");
}

static void caso_gravar_no_trecho(const char *nome, int em_leitura, int descarregar)
{
	const int64_t T = 1024 * MIB, X = 9 * MIB + 100;	/* dentro do buffer [8, 16) MiB */
	char *ref, novo[5000];
	int fd = disco(nome, T, 64 * MIB, &ref);
	struct cache_blocos *c = criar(fd, T, "1");

	zerar_ganchos();
	if (em_leitura) {
		cache_blocos_teste_antecipada = gancho_porta;
		porta_armar(8 * MIB);
	}
	sequencial(c, ref, 0, 3 * MIB, MIB, "gatilho");	/* 3 pedidos seguidos: antecipa [0,8) [8,16) [16,24) */
	if (em_leitura)
		CONFERIR(porta_esperar_chegar(), "a thread não chegou a ler o trecho em 5 s");
	else
		esperar_ms(400);	/* os buffers ficam prontos */
	encher(novo, sizeof(novo));
	memcpy(ref + X, novo, sizeof(novo));
	CONFERIR(cache_blocos_gravar(c, novo, sizeof(novo), X) == (int64_t)sizeof(novo), "gravar");
	if (descarregar)
		CONFERIR(!cache_blocos_descarregar(c), "descarregar");
	if (em_leitura) {
		porta_liberar();
		esperar_ms(300);
	}
	expulsar_blocos(c, 256 * MIB);	/* sem bloco no cache, o único lugar com dado velho seria o buffer */
	sequencial(c, ref, 3 * MIB, 40 * MIB, MIB, "depois da gravação");
	zerar_ganchos();
	cache_blocos_destruir(c);
	close(fd);
	free(ref);
	printf("2. gravar no trecho adiantado (%s, %s): ok se nada acima\n", em_leitura ? "em leitura" : "pronto",
		descarregar ? "com fsync" : "sem fsync");
}

/* Caso 3: página suja em descarga (disco ainda velho) no trecho que a sequência vai pedir. */
static pthread_mutex_t d_trava = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t d_sinal = PTHREAD_COND_INITIALIZER;
static int d_chegou, d_liberar;

static void gancho_descarga(void)
{
	pthread_mutex_lock(&d_trava);
	if (!d_chegou) {
		d_chegou = 1;
		pthread_cond_broadcast(&d_sinal);
		while (!d_liberar)
			pthread_cond_wait(&d_sinal, &d_trava);
	}
	pthread_mutex_unlock(&d_trava);
}

static void caso_suja(const char *nome)
{
	const int64_t T = 1024 * MIB, X = 26 * MIB + 8192;
	char *ref, novo[4096];
	int fd = disco(nome, T, 64 * MIB, &ref);
	struct cache_blocos *c = criar(fd, T, "1");
	struct timespec limite;
	int r = 0;

	zerar_ganchos();
	cache_blocos_teste_fatia = gancho_descarga;
	d_chegou = d_liberar = 0;
	encher(novo, sizeof(novo));
	memcpy(ref + X, novo, sizeof(novo));
	cache_blocos_gravar(c, novo, sizeof(novo), X);	/* suja; a thread de descarga a pega em ~1 s e para no gancho */
	clock_gettime(CLOCK_REALTIME, &limite);
	limite.tv_sec += 5;
	pthread_mutex_lock(&d_trava);
	while (!d_chegou && !r)
		r = pthread_cond_timedwait(&d_sinal, &d_trava, &limite);
	pthread_mutex_unlock(&d_trava);
	CONFERIR(!r, "a descarga não começou em 5 s");
	/* agora a página já saiu do mapa de sujas, mas o disco ainda tem o dado velho */
	sequencial(c, ref, 0, 24 * MIB, MIB, "gatilho");
	esperar_ms(400);	/* tempo para a antecipação (errada) do trecho [24, 32) acontecer */
	pthread_mutex_lock(&d_trava);
	d_liberar = 1;
	pthread_cond_broadcast(&d_sinal);
	pthread_mutex_unlock(&d_trava);
	esperar_ms(300);
	CONFERIR(!cache_blocos_descarregar(c), "descarregar");
	expulsar_blocos(c, 256 * MIB);
	sequencial(c, ref, 24 * MIB, 40 * MIB, MIB, "trecho que estava em descarga");
	zerar_ganchos();
	cache_blocos_destruir(c);
	close(fd);
	free(ref);
	printf("3. trecho com página em descarga não é adiantado: ok se nada acima\n");
}

static void caso_erro(const char *nome)
{
	const int64_t T = 128 * MIB;
	char *ref, buf[MIB];
	int fd = disco(nome, T, T, &ref);
	struct cache_blocos *c = criar(fd, T, "1");
	int64_t r;

	zerar_ganchos();
	/* (a) só a antecipação do buffer [16, 24) falha: o pedido real lê de novo e acerta */
	g_erro_off = 16 * MIB;
	cache_blocos_teste_antecipada = gancho_erro_antecipada;
	CONFERIR(sequencial(c, ref, 0, 48 * MIB, MIB, "erro só na antecipação"), "dado errado depois do erro de antecipação");
	CONFERIR(cache_blocos_antecipada_bytes(c) > 8 * MIB, "a antecipação parou de vez depois do erro");
	/* (b) o disco falha de verdade em [64, 72): o pedido real recebe o erro real, e depois dele volta ao normal */
	cache_blocos_teste_antecipada = NULL;
	g_erro_ini = 64 * MIB;
	g_erro_fim = 72 * MIB;
	cache_blocos_teste_leitura = gancho_erro;
	r = 0;
	for (int64_t off = 48 * MIB; off < 66 * MIB && r >= 0; off += MIB)
		r = cache_blocos_ler(c, buf, MIB, off);
	CONFERIR(r == -1 && errno == EIO, "o erro do disco tem de chegar ao pedido real (r=%lld errno=%d)", (long long)r, errno);
	cache_blocos_teste_leitura = NULL;
	CONFERIR(sequencial(c, ref, 64 * MIB, 100 * MIB, MIB, "depois do erro"), "dado errado depois do erro real");
	zerar_ganchos();
	cache_blocos_destruir(c);
	close(fd);
	free(ref);
	printf("4. erro na antecipação descartado, erro real entregue: ok se nada acima\n");
}

static void caso_fim(const char *nome)
{
	const int64_t T = 21 * MIB + 3 * 4096;
	char *ref, buf[8192];
	int fd = disco(nome, T, T, &ref);
	struct cache_blocos *c = criar(fd, T, "1");

	sequencial(c, ref, 0, T, MIB, "até o fim");
	CONFERIR(cache_blocos_ler(c, buf, 4096, T) == 0, "depois do fim devolve 0");
	CONFERIR(cache_blocos_ler(c, buf, 8192, T - 4096) == 4096, "pedido que passa do fim devolve só até o fim");
	cache_blocos_destruir(c);
	c = criar(fd, T, "1");
	sequencial(c, ref, 0, T, 300000, "até o fim, passo torto");
	CONFERIR(cache_blocos_antecipada_bytes(c) > 0, "nada adiantado perto do fim");
	cache_blocos_destruir(c);
	close(fd);
	free(ref);
	printf("5. fim do disco: ok se nada acima\n");
}

static void caso_fork(const char *nome)
{
	const int64_t T = 128 * MIB;
	char *ref;
	int fd = disco(nome, T, T, &ref);
	struct cache_blocos *c = criar(fd, T, "1");
	pid_t filho;
	int estado = 0;

	zerar_ganchos();
	cache_blocos_teste_antecipada = gancho_porta;
	porta_armar(16 * MIB);
	sequencial(c, ref, 0, 6 * MIB, MIB, "antes do fork");
	CONFERIR(porta_esperar_chegar(), "a thread não estava lendo na hora do fork");
	filho = fork();
	if (!filho) {
		int antes = falhas;	/* o filho herda as falhas de casos anteriores */

		alarm(20);	/* esperar para sempre um buffer "em leitura" mata o filho aqui */
		_exit(sequencial(c, ref, 6 * MIB, 100 * MIB, MIB, "filho") && falhas == antes ? 0 : 3);
	}
	porta_liberar();
	sequencial(c, ref, 6 * MIB, 100 * MIB, MIB, "pai");
	waitpid(filho, &estado, 0);
	CONFERIR(WIFEXITED(estado) && WEXITSTATUS(estado) == 0, "filho depois do fork: estado %d", estado);
	zerar_ganchos();
	cache_blocos_destruir(c);
	close(fd);
	free(ref);
	printf("6. fork com buffer em leitura: ok se nada acima\n");
}

static void caso_destruir(const char *nome)
{
	const int64_t T = 128 * MIB;
	char *ref;
	int fd = disco(nome, T, T, &ref);
	struct cache_blocos *c = criar(fd, T, "1");
	struct timespec a, b;

	zerar_ganchos();
	cache_blocos_teste_antecipada = gancho_demora;
	sequencial(c, ref, 0, 4 * MIB, MIB, "gatilho");	/* a thread está dormindo no gancho */
	clock_gettime(CLOCK_MONOTONIC, &a);
	CONFERIR(!cache_blocos_destruir(c), "destruir com antecipação em andamento");
	clock_gettime(CLOCK_MONOTONIC, &b);
	CONFERIR(b.tv_sec - a.tv_sec < 3, "destruir demorou %lds", (long)(b.tv_sec - a.tv_sec));
	zerar_ganchos();
	c = criar(fd, T, "1");	/* e o mesmo disco volta a funcionar */
	sequencial(c, ref, 0, 40 * MIB, MIB, "depois de destruir");
	cache_blocos_destruir(c);
	close(fd);
	free(ref);
	printf("7. destruir com antecipação em andamento: ok se nada acima\n");
}

static void caso_fluxos(const char *nome)
{
	const int64_t T = 1024 * MIB;
	char *ref, b4[4096], *a = malloc(MIB), *b = malloc(256 * 1024);
	int fd = disco(nome, T, 420 * MIB, &ref);
	struct cache_blocos *c = criar(fd, T, "1");

	zerar_ganchos();
	for (int k = 0; k < 10; k++)	/* "metadados": 10 blocos de 16 MiB com um pedaço lido */
		cache_blocos_ler(c, b4, sizeof(b4), 600 * MIB + (int64_t)k * 16 * MIB);
	for (int i = 0; i < 100; i++) {	/* dois fluxos juntos, com passos diferentes */
		int64_t oa = (int64_t)i * MIB, ob = 300 * MIB + (int64_t)i * 256 * 1024;

		CONFERIR(cache_blocos_ler(c, a, MIB, oa) == MIB && !memcmp(a, ref + oa, MIB), "fluxo A em %lld", (long long)oa);
		CONFERIR(cache_blocos_ler(c, b, 256 * 1024, ob) == 256 * 1024 && !memcmp(b, ref + ob, 256 * 1024),
			"fluxo B em %lld", (long long)ob);
		if (i % 7 == 0)	/* leitura pequena solta no meio, como metadado */
			cache_blocos_ler(c, b4, sizeof(b4), 500 * MIB + (int64_t)i * 4096);
	}
	CONFERIR(cache_blocos_antecipada_bytes(c) > 40 * MIB, "os dois fluxos juntos adiantaram só %lld MiB",
		(long long)(cache_blocos_antecipada_bytes(c) / MIB));
	esperar_ms(500);	/* a thread termina o que já tinha começado */
	g_leituras = 0;
	cache_blocos_teste_leitura = gancho_conta;
	for (int k = 0; k < 10; k++)
		cache_blocos_ler(c, b4, sizeof(b4), 600 * MIB + (int64_t)k * 16 * MIB);
	CONFERIR(g_leituras == 0, "a cópia expulsou %d dos 10 blocos de metadados do cache", g_leituras ? g_leituras : 0);
	zerar_ganchos();
	cache_blocos_destruir(c);
	close(fd);
	free(ref); free(a); free(b);
	printf("8. dois fluxos e blocos de metadados preservados: ok se nada acima\n");
}

static void caso_mistura(const char *nome, int rodada)
{
	const int64_t T = 1024 * MIB, CHEIO = 300 * MIB;
	char *ref, *buf = malloc(3 * MIB);
	int fd = disco(nome, T, CHEIO, &ref);
	struct cache_blocos *c = criar(fd, T, "1");
	int64_t passos[] = { MIB, 128 * 1024, 300000 };

	zerar_ganchos();
	for (int op = 0; op < 400; op++) {
		int64_t p = passos[aleatorio() % 3], ini = (int64_t)(aleatorio() % (uint64_t)(CHEIO - 100 * MIB));
		int passos_n = 6 + (int)(aleatorio() % 40);

		ini -= ini % 4096;
		for (int s = 0; s < passos_n; s++) {
			int64_t off = ini + s * p, r = cache_blocos_ler(c, buf, p, off);

			CONFERIR(r == p && !memcmp(buf, ref + off, (size_t)p), "mistura: leitura em %lld", (long long)off);
			if (aleatorio() % 6 == 0) {	/* grava perto, à frente ou atrás do que a sequência vai ler */
				int64_t n = 1 + (int64_t)(aleatorio() % (aleatorio() % 2 ? 4096 : 2 * MIB));
				int64_t w = off + (int64_t)(aleatorio() % (uint64_t)(40 * MIB)) - 2 * MIB;

				if (w < 0)
					w = 0;
				encher(buf + MIB, n);
				memcpy(ref + w, buf + MIB, (size_t)n);
				CONFERIR(cache_blocos_gravar(c, buf + MIB, n, w) == n, "mistura: gravar");
			}
			if (aleatorio() % 11 == 0)
				esperar_ms(2);	/* dá tempo à thread de adiantar */
		}
		if (op % 37 == 0)
			expulsar_blocos(c, 400 * MIB);
		if (op % 53 == 0)
			CONFERIR(!cache_blocos_descarregar(c), "mistura: descarregar");
	}
	CONFERIR(cache_blocos_antecipada_bytes(c) > 0, "mistura: nada foi adiantado");
	CONFERIR(!cache_blocos_destruir(c), "destruir");
	{
		char *tmp = malloc((size_t)CHEIO + 64 * MIB);

		CONFERIR(pread(fd, tmp, (size_t)CHEIO, 0) == CHEIO && !memcmp(tmp, ref, (size_t)CHEIO), "arquivo no fim da mistura");
		free(tmp);
	}
	close(fd);
	free(ref); free(buf);
	printf("9.%d mistura de gravações e fluxos: ok se nada acima\n", rodada);
}

int main(int argc, char **argv)
{
	const char *nome = argc > 1 ? argv[1] : "/tmp/teste-leitura-antecipada.img";

	caso_sequencial(nome);
	caso_gravar_no_trecho(nome, 0, 0);
	caso_gravar_no_trecho(nome, 0, 1);
	caso_gravar_no_trecho(nome, 1, 0);
	caso_gravar_no_trecho(nome, 1, 1);
	caso_suja(nome);
	caso_erro(nome);
	caso_fim(nome);
	caso_fork(nome);
	caso_destruir(nome);
	caso_fluxos(nome);
	caso_mistura(nome, 1);
	caso_mistura(nome, 2);
	unlink(nome);
	printf(falhas ? "\n%d FALHA(S)\n" : "\nTUDO CERTO\n", falhas);
	return falhas ? 1 : 0;
}
