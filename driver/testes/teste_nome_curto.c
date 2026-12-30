/*
 * Teste do nome encurtado (driver/patches/0019), sem montar nada. Rodado por scripts/testar-nomes.sh, com o sanitizador de memória.
 * 200 mil nomes ao acaso, com letras de 1 a 4 bytes: cabe em 255 bytes, UTF-8 inteiro, extensão mantida, código lido de volta.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nome_curto.h"

#define CONFERIR(c) do { if (!(c)) { printf("      FALHOU (linha %d, caso %d): %s\n", __LINE__, caso, nome); return 1; } } while (0)

static int utf8_inteiro(const char *s)
{
	int n;

	while (*s) {
		n = (*s & 0x80) == 0 ? 1 : (*s & 0xe0) == 0xc0 ? 2 : (*s & 0xf0) == 0xe0 ? 3 : (*s & 0xf8) == 0xf0 ? 4 : 0;
		if (!n)
			return 0;
		for (s++; --n; s++)
			if ((*s & 0xc0) != 0x80)
				return 0;
	}
	return 1;
}

int main(void)
{
	static const char *letras[] = { "a", ".", "~", "0", "F", " ", "é", "ж", "文", "한", "😀" };
	int caso;

	srandom(30122026);
	for (caso = 0; caso < 200000; caso++) {
		int alvo = random() % 1000, so = random() % 3 ? -1 : (int)(random() % 11), n = 0, novo;
		char *nome = malloc(alvo + 8), *antes, *ponto;
		u32 codigo = (u32)random() * 2u + (random() & 1), lido = 0;

		nome[0] = 0;
		while (n < alvo) {
			strcpy(nome + n, letras[so < 0 ? random() % 11 : so]);
			n += strlen(nome + n);
		}
		nome = realloc(nome, n + 1);	/* justo: o sanitizador pega um byte a mais */
		antes = strdup(nome);
		novo = nome_curto_fazer(nome, n, codigo);
		CONFERIR(novo == (int)strlen(nome) && utf8_inteiro(nome));
		if (n <= 255) {
			CONFERIR(!strcmp(nome, antes));
			nome_curto_ler(nome, &lido);
		} else {
			CONFERIR(novo <= 255 && nome_curto_ler(nome, &lido) && lido == codigo);
			ponto = strrchr(antes, '.');
			if (ponto && ponto != antes && ponto[1] && strlen(ponto) <= 32)
				CONFERIR(!strcmp(nome + novo - strlen(ponto), ponto));
		}
		free(nome);
		free(antes);
	}
	puts("      ok     encurtar: 200 mil nomes ao acaso");
	return 0;
}
