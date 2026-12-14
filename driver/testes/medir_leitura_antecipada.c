/*
 * Simulação da leitura antecipada (patch 0010) com um "disco" de velocidade conhecida. NÃO substitui medir no disco
 * de verdade: só mostra o que o desenho rende quando o disco tem latência e vazão e quem lê gasta tempo entre um
 * pedido e outro (o FUSE, a cópia para o destino).
 *
 * O arquivo é só o dado; o "disco" é um gancho que dorme latência + tamanho / vazão antes de cada leitura
 * (cache_blocos_teste_leitura, compilado só no teste). O leitor pede MiB em sequência e gasta `consumo` por MiB.
 *
 *   clang -O2 -DCACHE_BLOCOS_TESTE -I<libntfs-3g> -o medir <libntfs-3g>/cache_blocos*.c driver/testes/medir_leitura_antecipada.c
 *   ./medir <arquivo temporário> [vazão MB/s] [latência ms] [consumo ms por MiB] [MiB]
 */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "cache_blocos.h"

#define MIB (1LL << 20)

extern int (*cache_blocos_teste_leitura)(int64_t off, int64_t tam);

static double g_vazao = 300, g_latencia = 0.5;

static int disco_lento(int64_t off, int64_t tam)
{
	(void)off;
	usleep((useconds_t)((g_latencia + (double)tam / MIB / g_vazao * 1000.0) * 1000.0));
	return 0;
}

static double agora(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static double rodar(int fd, int64_t total, double consumo_ms, const char *ligada, int64_t *adiantado)
{
	struct cache_blocos *c;
	char *buf = malloc(MIB);
	double t0;

	setenv("NTFSOFICIAL_LEITURA_ANTECIPADA", ligada, 1);
	c = cache_blocos_criar(fd, 512, total);
	t0 = agora();
	for (int64_t off = 0; off < total; off += MIB) {
		if (cache_blocos_ler(c, buf, MIB, off) != MIB)
			exit(3);
		usleep((useconds_t)(consumo_ms * 1000.0));
	}
	t0 = agora() - t0;
	*adiantado = cache_blocos_antecipada_bytes(c);
	cache_blocos_destruir(c);
	free(buf);
	return (double)(total / MIB) / t0;
}

int main(int argc, char **argv)
{
	const char *nome = argc > 1 ? argv[1] : "/tmp/medir-leitura-antecipada.img";
	double consumo = argc > 4 ? atof(argv[4]) : 1.0;
	int64_t total = (argc > 5 ? atoll(argv[5]) : 512) * MIB, adiantado;
	int fd = open(nome, O_RDWR | O_CREAT | O_TRUNC, 0600);

	if (argc > 2)
		g_vazao = atof(argv[2]);
	if (argc > 3)
		g_latencia = atof(argv[3]);
	if (fd < 0 || ftruncate(fd, total)) {
		perror("arquivo");
		return 2;
	}
	cache_blocos_teste_leitura = disco_lento;
	printf("disco simulado: %.0f MB/s, %.1f ms por leitura; leitor gasta %.1f ms por MiB; %lld MiB\n", g_vazao, g_latencia,
		consumo, (long long)(total / MIB));
	for (int r = 1; r <= 3; r++) {
		double sem = rodar(fd, total, consumo, "0", &adiantado);
		double com = rodar(fd, total, consumo, "1", &adiantado);

		printf("rodada %d: sem %.1f MB/s   com %.1f MB/s   (%.0f%%; %lld MiB vieram da antecipação)\n", r, sem, com,
			(com / sem - 1) * 100, (long long)(adiantado / MIB));
	}
	close(fd);
	unlink(nome);
	return 0;
}
