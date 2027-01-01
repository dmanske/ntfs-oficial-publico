/*
 * ntfsoficial: free() e realloc() que não mexem no errno. Entra em todos os .c da libfuse e do NTFS-3G pelo
 * "-include" do scripts/compilar-usuario.sh. Explicação: docs/correcoes/2027-01-01_erro-22-passageiro.md.
 *
 * No macOS, depois de um fork(), o free() da memória herdada do pai pode deixar errno = EINVAL mesmo dando certo.
 * O driver monta o disco e só então vira serviço (fork), e o NTFS-3G libera memória entre anotar o erro e lê-lo:
 * "não existe" (ENOENT) virava "argumento inválido" (22) de vez em quando.
 *
 * São macros com argumento: free passado como ponteiro de função continua sendo o do sistema.
 */
#ifndef NTFSOFICIAL_ERRNO_PRESERVADO_H
#define NTFSOFICIAL_ERRNO_PRESERVADO_H
#if defined(__APPLE__) && !defined(__ASSEMBLER__)
#include <errno.h>
#include <stdlib.h>

static inline void free_sem_errno(void *p)
{
	int err = errno;

	free(p);
	errno = err;
}

/* Deu certo: errno como estava. Falhou: fica o ENOMEM do realloc. */
static inline void *realloc_sem_errno(void *p, size_t tam)
{
	int err = errno;
	void *novo = realloc(p, tam);

	if (novo)
		errno = err;
	return novo;
}

#define free(p) free_sem_errno(p)
#define realloc(p, tam) realloc_sem_errno(p, tam)
#endif
#endif
