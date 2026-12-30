/*
 * Teste da lista de pasta (driver/patches/0011 e 0012), sem montar nada. Rodar: bash scripts/testar-lista-pasta.sh
 * O "kernel" daqui faz como o kext: pede a partir da posição do último nome que recebeu, até vir vazio.
 *
 * Casos:
 *  1. uma leitura, com pedidos de vários tamanhos: todos os nomes, na ordem, uma vez só;
 *  2. várias leituras intercaladas ao acaso no mesmo descritor: cada uma recebe tudo;
 *  3. mais leituras do que listas guardadas: a que saiu é refeita e continua de onde estava;
 *  4. o fim pedido de novo continua vazio, e do zero lê a pasta como ela está agora;
 *  5. pedido onde nenhum nome cabe: vazio, e o seguinte continua dali;
 *  6. pasta reaberta no meio (descritor novo, posição antiga): continua;
 *  7. a pasta muda no meio e a lista é refeita: só nomes inteiros;
 *  8. erro ao montar: cancelar não deixa nada para trás;
 *  9. a pasta muda entre duas leituras intercaladas: cada uma termina com a lista que começou;
 * 10. a pasta muda depois que uma leitura recebeu tudo e outra começou: o fim da primeira continua vazio (pendência 25),
 *     no mesmo descritor e com a pasta reaberta.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fuse_lowlevel.h>

#include "lista_pasta.h"

struct nome_fuse { uint64_t ino, off; uint32_t tam, tipo; char nome[]; };	/* struct fuse_dirent */

static int falhas;
#define CONFERIR(cond, ...) do { if (!(cond)) { falhas++; printf("FALHOU (linha %d): ", __LINE__); \
	printf(__VA_ARGS__); printf("\n"); if (falhas >= 10) exit(1); } } while (0)

static int na_pasta = 500;	/* quantos nomes a pasta tem agora */
static int primeiro;		/* número do primeiro nome (muda quando arquivos somem do começo) */

static void nome_de(int i, char *s, size_t n)
{
	snprintf(s, n, "Filme.%05d.%.*s.mkv", i, (i * 37) % 200,
		"xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
		"xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx");
}

struct leitura { off_t pos; int proximo; int fim; int primeiro; };

/* Um pedido, como ntfs_fuse_readdir. `cabem` limita quantos nomes o "kernel" aproveita do trecho (0 = todos). */
static void pedir(struct lista_pasta *l, struct leitura *q, size_t tamanho, int cabem)
{
	const char *t = NULL;
	size_t n = 0, i = 0;
	off_t pos = q->pos;
	enum lista_pasta_resposta r = lista_pasta_pegar(l, pos, tamanho, &t, &n);

	if (r == LISTA_PASTA_MONTAR) {
		struct stat st = { .st_ino = 7, .st_mode = S_IFREG };
		char s[300];

		pos = lista_pasta_comecar(l, pos);
		for (int k = 0; k < na_pasta; k++) {
			nome_de(primeiro + k, s, sizeof(s));
			if (lista_pasta_item(l, s, &st))
				abort();
		}
		r = lista_pasta_pegar(l, pos, tamanho, &t, &n);
		CONFERIR(r != LISTA_PASTA_MONTAR, "pediu para montar duas vezes");
	}
	q->fim = r == LISTA_PASTA_FIM;
	if (q->fim)
		return;
	CONFERIR(n <= tamanho, "trecho de %zu para um pedido de %zu", n, tamanho);
	while (i < n) {
		const struct nome_fuse *f = (const void *)(t + i);
		char s[300];

		nome_de(q->primeiro + q->proximo, s, sizeof(s));
		CONFERIR(f->tam == strlen(s) && !memcmp(f->nome, s, f->tam), "esperava %.12s, veio %.12s", s, f->nome);
		q->proximo++;
		q->pos = (off_t)f->off;
		CONFERIR(q->pos > 0, "posição %lld", (long long)q->pos);
		i += (24 + f->tam + 7) & ~(size_t)7;
		if (cabem && !--cabem)
			break;
	}
}

static void ate_o_fim(struct lista_pasta *l, struct leitura *q, size_t tamanho)
{
	for (int i = 0; !q->fim && i < 100000; i++)
		pedir(l, q, tamanho, 0);
	CONFERIR(q->fim && q->proximo == na_pasta, "recebeu %d de %d", q->proximo, na_pasta);
}

int main(void)
{
	static const size_t tamanhos[] = { 300, 819, 4096, 26214, 1048576 };
	struct lista_pasta *l = lista_pasta_criar(), *outra;

	for (size_t i = 0; i < sizeof(tamanhos) / sizeof(*tamanhos); i++) {	/* 1 */
		struct leitura q = { 0 };

		ate_o_fim(l, &q, tamanhos[i]);
	}
	srandom(1);
	for (int volta = 0; volta < 200; volta++) {	/* 2 (até 12) e 3 (até 40) */
		struct leitura q[40] = { { 0 } };
		int n = volta % 2 ? 12 : 40, faltam = n;

		while (faltam) {
			struct leitura *e = &q[random() % n];

			if (e->fim)
				continue;
			pedir(l, e, tamanhos[1 + random() % 3], random() % 4 ? 0 : 1 + (int)(random() % 5));
			if (e->fim) {
				faltam--;
				CONFERIR(e->proximo == na_pasta, "leitura de %d recebeu %d", n, e->proximo);
			}
		}
	}
	{	/* 9 */
		struct leitura a = { 0 }, b = { .primeiro = 137 };

		pedir(l, &a, 4096, 0);
		primeiro = 137;
		pedir(l, &b, 4096, 0);
		ate_o_fim(l, &a, 4096);
		ate_o_fim(l, &b, 4096);
		primeiro = 0;
	}
	{	/* 4 */
		struct leitura q = { 0 }, nova = { 0 };

		ate_o_fim(l, &q, 4096);
		for (int i = 0; i < 3; i++) {
			q.fim = 0;
			pedir(l, &q, 4096, 0);
			CONFERIR(q.fim, "depois do fim ainda veio nome");
		}
		na_pasta = 510;
		ate_o_fim(l, &nova, 4096);
		q.fim = 0;
		pedir(l, &q, 4096, 0);	/* a que terminou continua terminada */
		CONFERIR(q.fim && q.proximo == 500, "a antiga voltou");
		na_pasta = 500;
	}
	for (int pedir_o_fim = 0; pedir_o_fim < 2; pedir_o_fim++) {	/* 10 */
		struct leitura a = { 0 }, b = { .primeiro = -1 };

		while (a.proximo < na_pasta)
			pedir(l, &a, 4096, 0);
		if (pedir_o_fim)
			pedir(l, &a, 4096, 0);
		primeiro = -1;	/* nasce um arquivo antes de todos */
		na_pasta = 501;
		pedir(l, &b, 4096, 0);
		a.fim = 0;
		pedir(l, &a, 4096, 0);
		CONFERIR(a.fim && a.proximo == 500, "nome repetido depois do fim");
		outra = lista_pasta_criar();
		a.fim = 0;
		pedir(outra, &a, 4096, 0);
		CONFERIR(a.fim && a.proximo == 500, "nome repetido depois do fim, pasta reaberta");
		lista_pasta_destruir(outra);
		ate_o_fim(l, &b, 4096);
		primeiro = 0;
		na_pasta = 500;
	}
	{	/* 5 */
		struct leitura q = { 0 };

		pedir(l, &q, 4096, 0);
		pedir(l, &q, 16, 0);
		CONFERIR(q.fim, "coube nome em 16 bytes");
		q.fim = 0;
		ate_o_fim(l, &q, 4096);
	}
	{	/* 6 */
		struct leitura q = { 0 };

		pedir(l, &q, 4096, 0);
		outra = lista_pasta_criar();
		ate_o_fim(outra, &q, 4096);
		lista_pasta_destruir(outra);
	}
	{	/* 7: some o fim da pasta enquanto se lê, e o descritor é outro */
		struct leitura q = { 0 };

		pedir(l, &q, 4096, 0);
		outra = lista_pasta_criar();
		na_pasta = 200;
		ate_o_fim(outra, &q, 4096);
		na_pasta = 500;
		lista_pasta_destruir(outra);
	}
	{	/* 8 */
		struct leitura q = { 0 };

		lista_pasta_comecar(l, 0);
		lista_pasta_cancelar(l);
		ate_o_fim(l, &q, 4096);
	}
	lista_pasta_destruir(l);
	printf(falhas ? "%d falha(s)\n" : "OK: lista de pasta\n", falhas);
	return falhas != 0;
}
