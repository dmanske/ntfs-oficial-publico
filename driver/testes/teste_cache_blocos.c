/*
 * Teste do cache de blocos (driver/patches/0009). Um arquivo comum faz o papel do disco e uma cópia na
 * memória diz o que tem de estar em cada byte. Rodar: bash scripts/testar-cache-blocos.sh
 *
 * Casos:
 *  1. gravações e leituras aleatórias (alinhadas ou não, pequenas como as do torrent e grandes atravessando
 *     blocos), com mais blocos do que cabem no cache: o que se lê é sempre o que foi gravado;
 *  2. depois de descarregar e de destruir, o arquivo tem exatamente a cópia da memória;
 *  3. sem fsync: em ~1 s a thread de descarga já gravou no arquivo;
 *  4. fork depois de gravar (o lowntfs-3g vira daemon assim): antes do fork tudo vai para o disco, o filho
 *     não trava e a thread volta;
 *  5. dispositivo com tamanho que não fecha a página: nada é gravado além do fim, e pedido além do fim falha;
 *  6. NTFSOFICIAL_CBCIO=0 desliga;
 *  7. gravação rápida de 400 MiB: nunca mais de ~128 MiB esperando o disco (fsync rápido);
 *  8. gravando sem parar por cima de um bloco que a thread está descarregando: o disco fica com o mais novo.
 *  9. disco que some (patch 0015): logo a gravação passa a falhar, e o fsync e a desmontagem também;
 * 10. um trecho ruim: o resto do volume continua sendo lido, as páginas boas do mesmo bloco chegam ao disco;
 * 11. falha passageira: a thread grava de novo, o volume volta a aceitar gravação e nada se perde.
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

static int falhas;
#define CONFERIR(cond, ...) do { if (!(cond)) { falhas++; printf("FALHOU (%s:%d): ", __FILE__, __LINE__); \
	printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint64_t semente = 0x9E3779B97F4A7C15ULL;
static uint64_t aleatorio(void)
{
	semente ^= semente << 13;
	semente ^= semente >> 7;
	semente ^= semente << 17;
	return semente;
}

static void encher(char *p, int64_t n)
{
	for (int64_t i = 0; i < n; i++)
		p[i] = (char)aleatorio();
}

static int abrir_disco(const char *nome, int64_t tamanho, char **ref)
{
	int fd = open(nome, O_RDWR | O_CREAT | O_TRUNC, 0600);

	if (fd < 0 || ftruncate(fd, tamanho)) {
		perror("disco de teste");
		exit(2);
	}
	*ref = calloc(1, (size_t)tamanho);
	return fd;
}

static int arquivo_igual(int fd, const char *ref, int64_t tamanho)
{
	char *tmp = malloc((size_t)tamanho);
	int64_t n = pread(fd, tmp, (size_t)tamanho, 0);
	int64_t i = 0;

	if (n == tamanho)
		while (i < tamanho && tmp[i] == ref[i])
			i++;
	free(tmp);
	if (n != tamanho || i < tamanho) {
		printf("   diferença no byte %lld (lidos %lld)\n", (long long)i, (long long)n);
		return 0;
	}
	return 1;
}

static int64_t tamanho_operacao(void)
{
	switch (aleatorio() % 4) {
	case 0: return 16384;				/* pedaço de torrent */
	case 1: return 1 + (int64_t)(aleatorio() % 8192);	/* metadado, desalinhado */
	case 2: return MIB;				/* cópia do Finder (iosize) */
	default: return 1 + (int64_t)(aleatorio() % (40 * MIB));	/* atravessa blocos */
	}
}

static void caso_aleatorio(const char *nome)
{
	const int64_t T = 1024 * MIB;	/* 64 blocos de 16 MiB: o dobro do cache */
	char *ref, *buf = malloc(40 * MIB), *lido = malloc(40 * MIB);
	int fd = abrir_disco(nome, T, &ref);
	struct cache_blocos *c = cache_blocos_criar(fd, 512, T);

	CONFERIR(c, "criar");
	for (int op = 0; op < 4000; op++) {
		int64_t n = tamanho_operacao();
		int64_t off = (int64_t)(aleatorio() % (uint64_t)(T - n));

		if (aleatorio() % 3)
			off -= off % (aleatorio() % 2 ? 16384 : 512);
		if (aleatorio() % 2) {
			encher(buf, n);
			memcpy(ref + off, buf, (size_t)n);
			CONFERIR(cache_blocos_gravar(c, buf, n, off) == n, "gravar %lld em %lld", (long long)n, (long long)off);
		} else {
			CONFERIR(cache_blocos_ler(c, lido, n, off) == n, "ler %lld em %lld", (long long)n, (long long)off);
			CONFERIR(!memcmp(lido, ref + off, (size_t)n), "conteúdo lido em %lld (%lld bytes)", (long long)off, (long long)n);
		}
		if (op % 997 == 0)
			CONFERIR(!cache_blocos_descarregar(c), "descarregar");
	}
	CONFERIR(!cache_blocos_descarregar(c), "descarregar no fim");
	CONFERIR(arquivo_igual(fd, ref, T), "arquivo depois de descarregar");
	CONFERIR(!cache_blocos_destruir(c), "destruir");
	CONFERIR(arquivo_igual(fd, ref, T), "arquivo depois de destruir");
	close(fd);
	free(ref); free(buf); free(lido);
	printf("1-2. aleatório com troca de blocos: ok se nada acima\n");
}

static void caso_thread(const char *nome)
{
	const int64_t T = 64 * MIB;
	char *ref;
	int fd = abrir_disco(nome, T, &ref);
	struct cache_blocos *c = cache_blocos_criar(fd, 512, T);

	encher(ref + 5 * MIB + 100, 300000);
	cache_blocos_gravar(c, ref + 5 * MIB + 100, 300000, 5 * MIB + 100);
	usleep(1600 * 1000);
	CONFERIR(arquivo_igual(fd, ref, T), "a thread não gravou em 1,6 s");
	cache_blocos_destruir(c);
	close(fd);
	free(ref);
	printf("3. thread de descarga: ok se nada acima\n");
}

static void caso_fork(const char *nome)
{
	const int64_t T = 64 * MIB;
	char *ref;
	int fd = abrir_disco(nome, T, &ref);
	struct cache_blocos *c = cache_blocos_criar(fd, 512, T);
	pid_t filho;
	int estado = 0;

	encher(ref, 1 * MIB);
	cache_blocos_gravar(c, ref, 1 * MIB, 0);	/* thread já criada no "pai" */
	filho = fork();
	if (!filho) {
		alarm(10);	/* trava = morre aqui e o pai acusa */
		if (!arquivo_igual(fd, ref, T))
			_exit(4);	/* o que foi gravado antes do fork tem de estar no disco */
		encher(ref + 9 * MIB, 4096);
		cache_blocos_gravar(c, ref + 9 * MIB, 4096, 9 * MIB);
		usleep(1600 * 1000);
		_exit(arquivo_igual(fd, ref, T) ? 0 : 3);	/* a thread do filho gravou as duas partes */
	}
	waitpid(filho, &estado, 0);
	CONFERIR(WIFEXITED(estado) && WEXITSTATUS(estado) == 0, "filho depois do fork: estado %d", estado);
	cache_blocos_destruir(c);
	close(fd);
	free(ref);
	printf("4. fork: ok se nada acima\n");
}

static void caso_fim_do_disco(const char *nome)
{
	const int64_t T = 8 * MIB + 512;	/* a última página de 4 KiB passa do fim */
	char *ref, buf[4096];
	int fd = abrir_disco(nome, T, &ref);
	struct cache_blocos *c = cache_blocos_criar(fd, 512, T);
	struct stat st;

	encher(buf, 512);
	memcpy(ref + T - 512, buf, 512);
	CONFERIR(cache_blocos_gravar(c, buf, 512, T - 512) == 512, "gravar no último setor");
	CONFERIR(!cache_blocos_destruir(c), "destruir");
	fstat(fd, &st);
	CONFERIR(st.st_size == T, "o arquivo cresceu para %lld", (long long)st.st_size);
	CONFERIR(arquivo_igual(fd, ref, T), "último setor");
	c = cache_blocos_criar(fd, 512, T);
	CONFERIR(cache_blocos_gravar(c, buf, 1024, T - 512) == -1, "gravar além do fim tem de falhar");
	CONFERIR(cache_blocos_gravar(c, buf, 512, T) == -1 && errno == ENOSPC, "gravar depois do fim: ENOSPC");
	CONFERIR(cache_blocos_ler(c, buf, 1024, T - 512) == 512, "ler além do fim devolve só até o fim");
	CONFERIR(cache_blocos_ler(c, buf, 512, T) == 0, "ler depois do fim devolve 0");
	cache_blocos_destruir(c);
	close(fd);
	free(ref);
	printf("5. fim do disco: ok se nada acima\n");
}

static void caso_limite(const char *nome)
{
	const int64_t T = 512 * MIB;
	char *ref;
	int fd = abrir_disco(nome, T, &ref);
	struct cache_blocos *c = cache_blocos_criar(fd, 512, T);
	int64_t pior = 0, s;

	encher(ref, 400 * MIB);
	for (int64_t off = 0; off < 400 * MIB; off += MIB) {
		cache_blocos_gravar(c, ref + off, MIB, off);
		s = cache_blocos_sujo(c);
		if (s > pior)
			pior = s;
	}
	CONFERIR(pior <= 128 * MIB + 16 * MIB, "pendente chegou a %lld MiB", (long long)(pior / MIB));
	CONFERIR(!cache_blocos_destruir(c), "destruir");
	CONFERIR(arquivo_igual(fd, ref, T), "arquivo depois do limite");
	close(fd);
	free(ref);
	printf("7. limite de pendências: ok se nada acima (pior %lld MiB)\n", (long long)(pior / MIB));
}

/* Caso 8: a thread de descarga copiou a página (versão 1) e está gravando. Nesse instante chega a versão 2 e um
 * fsync. O fsync tem de esperar a fatia no ar; senão grava a 2 e a 1, atrasada, cai por cima. */
extern void (*cache_blocos_teste_fatia)(void);
static pthread_mutex_t t8_trava = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t t8_sinal = PTHREAD_COND_INITIALIZER;
static int t8_no_ar;

static void t8_durante_fatia(void)
{
	pthread_mutex_lock(&t8_trava);
	if (!t8_no_ar) {
		t8_no_ar = 1;
		pthread_cond_signal(&t8_sinal);
		pthread_mutex_unlock(&t8_trava);
		usleep(300 * 1000);	/* a fatia "demora" a gravar */
		return;
	}
	pthread_mutex_unlock(&t8_trava);
}

static void caso_por_cima(const char *nome)
{
	const int64_t T = 64 * MIB, P = 3 * MIB;
	char *ref, v2[4096];
	int fd = abrir_disco(nome, T, &ref);
	struct cache_blocos *c = cache_blocos_criar(fd, 512, T);
	struct timespec limite;
	int r = 0;

	cache_blocos_teste_fatia = t8_durante_fatia;
	encher(ref + P, 4096);
	cache_blocos_gravar(c, ref + P, 4096, P);	/* versão 1 */
	clock_gettime(CLOCK_REALTIME, &limite);
	limite.tv_sec += 5;
	pthread_mutex_lock(&t8_trava);
	while (!t8_no_ar && !r)
		r = pthread_cond_timedwait(&t8_sinal, &t8_trava, &limite);
	pthread_mutex_unlock(&t8_trava);
	CONFERIR(!r, "a thread de descarga não começou em 5 s");
	encher(v2, 4096);
	memcpy(ref + P, v2, 4096);
	cache_blocos_gravar(c, v2, 4096, P);		/* versão 2, com a 1 "no ar" */
	CONFERIR(!cache_blocos_descarregar(c), "fsync");
	usleep(600 * 1000);
	CONFERIR(arquivo_igual(fd, ref, T), "a versão velha caiu por cima da nova");
	cache_blocos_teste_fatia = NULL;
	CONFERIR(!cache_blocos_destruir(c), "destruir");
	close(fd);
	free(ref);
	printf("8. gravação nova durante a descarga: ok se nada acima\n");
}

/* Casos 9 a 11: o disco recusa gravações no trecho [ruim_i, ruim_f). */
extern int (*cache_blocos_teste_gravacao)(int64_t off, int64_t tam);
static _Atomic int64_t ruim_i, ruim_f;
static _Atomic int ruim_erro;

static int recusar(int64_t off, int64_t tam)
{
	return off < ruim_f && off + tam > ruim_i ? ruim_erro : 0;
}

static void caso_recusa(const char *nome)
{
	const int64_t T = 2048 * MIB, B = 16 * MIB;
	char *ref = NULL, p[4096], r[4096];
	int fd = open(nome, O_RDWR | O_CREAT | O_TRUNC, 0600), i, boas = 0, lidas = 0;
	int64_t aceito = 0;
	struct cache_blocos *c;

	ref = malloc(MIB);
	encher(ref, MIB);
	encher(p, 4096);
	CONFERIR(!ftruncate(fd, T), "ftruncate");
	cache_blocos_teste_gravacao = recusar;

	/* 9. o disco some */
	ruim_i = 0; ruim_f = T; ruim_erro = ENXIO;
	c = cache_blocos_criar(fd, 512, T);
	for (i = 0; i < 1000; i++, aceito += MIB)
		if (cache_blocos_gravar(c, ref, MIB, i * MIB) != MIB)
			break;
	CONFERIR(aceito <= 144 * MIB, "aceitou %lld MiB de um disco que sumiu", (long long)(aceito / MIB));
	usleep(1500 * 1000);
	CONFERIR(cache_blocos_gravar(c, p, 4096, 0) == -1 && errno == ENXIO, "continua aceitando");
	CONFERIR(cache_blocos_descarregar(c) == -1, "1o fsync disse que gravou");
	CONFERIR(cache_blocos_descarregar(c) == -1, "2o fsync disse que gravou");
	CONFERIR(cache_blocos_destruir(c) == -1, "a desmontagem disse que gravou");
	printf("9. disco que some: ok se nada acima (aceitou %lld MiB)\n", (long long)(aceito / MIB));

	/* 10. um trecho ruim no bloco 0; todos os blocos ocupados e sujos */
	ruim_i = 0; ruim_f = 4096; ruim_erro = EIO;
	c = cache_blocos_criar(fd, 512, T);
	cache_blocos_gravar(c, p, 4096, 0);
	for (i = 0; i < 32; i++)
		cache_blocos_gravar(c, p, 4096, i * B + 8 * MIB);
	usleep(1500 * 1000);
	for (i = 40; i < 100; i++)
		lidas += cache_blocos_ler(c, r, 4096, i * B) == 4096;
	CONFERIR(lidas == 60, "leituras boas que passaram: %d de 60", lidas);
	CONFERIR(cache_blocos_ler(c, r, 4096, 0) == 4096 && !memcmp(r, p, 4096), "o trecho recusado saiu da memória");
	CONFERIR(cache_blocos_destruir(c) == -1, "a desmontagem escondeu o erro");
	for (i = 0; i < 32; i++)
		boas += pread(fd, r, 4096, i * B + 8 * MIB) == 4096 && !memcmp(r, p, 4096);
	CONFERIR(boas == 32, "páginas boas no disco: %d de 32", boas);
	printf("10. um trecho ruim: ok se nada acima\n");

	/* 11. falha passageira */
	ruim_i = 0; ruim_f = T; ruim_erro = EIO;
	c = cache_blocos_criar(fd, 512, T);
	encher(p, 4096);
	cache_blocos_gravar(c, p, 4096, 5 * MIB);
	usleep(1500 * 1000);
	CONFERIR(cache_blocos_gravar(c, p, 4096, 6 * MIB) == -1, "aceitou com erro pendente");
	ruim_f = 0;
	usleep(2500 * 1000);
	CONFERIR(cache_blocos_gravar(c, p, 4096, 7 * MIB) == 4096, "não voltou a aceitar");
	CONFERIR(!cache_blocos_destruir(c), "destruir");
	for (i = 5; i < 8; i += 2)
		CONFERIR(pread(fd, r, 4096, i * MIB) == 4096 && !memcmp(r, p, 4096), "perdeu a gravação em %d MiB", i);
	printf("11. falha passageira: ok se nada acima\n");
	cache_blocos_teste_gravacao = NULL;
	close(fd);
	free(ref);
}

int main(int argc, char **argv)
{
	const char *nome = argc > 1 ? argv[1] : "/tmp/teste-cache-blocos.img";

	caso_aleatorio(nome);
	caso_thread(nome);
	caso_fork(nome);
	caso_fim_do_disco(nome);
	caso_limite(nome);
	caso_por_cima(nome);
	caso_recusa(nome);
	setenv("NTFSOFICIAL_CBCIO", "0", 1);
	CONFERIR(!cache_blocos_ligado(), "NTFSOFICIAL_CBCIO=0 não desligou");
	unsetenv("NTFSOFICIAL_CBCIO");
	CONFERIR(cache_blocos_ligado(), "sem a variável tem de ficar ligado");
	printf("6. variável de ambiente: ok se nada acima\n");
	unlink(nome);
	printf(falhas ? "\n%d FALHA(S)\n" : "\nTUDO CERTO\n", falhas);
	return falhas ? 1 : 0;
}
