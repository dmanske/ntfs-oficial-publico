/* Só para scripts/testar-erro-passageiro.sh (DYLD_INSERT_LIBRARIES): depois do fork, todo free() deixa errno = EINVAL, como o do macOS
 * faz de vez em quando com memória herdada do pai. Assim o defeito aparece sempre, e não uma vez em milhares. */
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
static int filho;
static void virou_filho(void) { filho = 1; }
__attribute__((constructor)) static void iniciar(void) { pthread_atfork(NULL, NULL, virou_filho); }
static void free_falso(void *p) { free(p); if (filho) errno = EINVAL; }
__attribute__((used, section("__DATA,__interpose"))) static struct { const void *novo, *velho; } troca[] = { { (const void *)free_falso, (const void *)free } };
