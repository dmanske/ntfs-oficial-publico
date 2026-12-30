/*
 * Lista uma pasta várias vezes com N processos ao mesmo tempo e conta quantas listagens vieram incompletas ou repetidas.
 *   listar_pasta <pasta> <itens esperados> <processos> <vezes> <readdir|bulk>
 * bulk = getattrlistbulk, como o Finder e o FileManager. Saída 0 = todas certas. Usado por scripts/testar-listas-imagem.sh.
 */
#include <dirent.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/attr.h>
#include <sys/wait.h>
#include <unistd.h>

static char *nomes[200000];
static int n;

static int comparar(const void *a, const void *b)
{
	return strcmp(*(char *const *)a, *(char *const *)b);
}

/* Erro ao ler não pode passar por "pasta vazia". */
static void morrer(const char *o_que)
{
	perror(o_que);
	_exit(3);
}

static void por_readdir(const char *pasta)
{
	DIR *d = opendir(pasta);
	struct dirent *e;

	if (!d)
		morrer("opendir");
	while ((e = readdir(d)))
		if (strcmp(e->d_name, ".") && strcmp(e->d_name, ".."))
			nomes[n++] = strdup(e->d_name);
	closedir(d);
}

static void por_bulk(const char *pasta)
{
	static char buf[32768];
	struct attrlist a = { .bitmapcount = ATTR_BIT_MAP_COUNT, .commonattr = ATTR_CMN_RETURNED_ATTRS | ATTR_CMN_NAME };
	int fd = open(pasta, O_RDONLY | O_DIRECTORY), q;

	if (fd < 0)
		morrer("open");
	while ((q = getattrlistbulk(fd, &a, buf, sizeof(buf), 0)) > 0) {
		char *p = buf;

		while (q--) {
			attrreference_t *r = (attrreference_t *)(p + 4 + sizeof(attribute_set_t));

			nomes[n++] = strdup((char *)r + r->attr_dataoffset);
			p += *(uint32_t *)p;
		}
	}
	if (q < 0)
		morrer("getattrlistbulk");
	close(fd);
}

int main(int c, char **v)
{
	int esperado, processos, vezes, erradas = 0, menor = 1 << 30, maior = 0, st, ruim = 0;

	if (c != 6)
		return 2;
	esperado = atoi(v[2]); processos = atoi(v[3]); vezes = atoi(v[4]);
	for (int i = 0; i < processos; i++) {
		if (fork())
			continue;
		for (int k = 0; k < vezes; k++) {
			int unicos = 0;

			n = 0;
			if (*v[5] == 'b') por_bulk(v[1]); else por_readdir(v[1]);
			qsort(nomes, (size_t)n, sizeof(*nomes), comparar);
			for (int j = 0; j < n; j++)
				unicos += !j || strcmp(nomes[j], nomes[j - 1]);
			for (int j = 0; j < n; j++)
				free(nomes[j]);
			erradas += n != esperado || unicos != esperado;
			if (n < menor) menor = n;
			if (n > maior) maior = n;
		}
		printf("      %d de %d erradas (de %d a %d itens)\n", erradas, vezes, menor, maior);
		fflush(stdout);
		_exit(erradas != 0);
	}
	while (wait(&st) > 0)
		ruim |= st;
	return ruim != 0;
}
