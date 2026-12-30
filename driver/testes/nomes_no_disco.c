/*
 * Cria e lista nomes direto numa imagem NTFS desmontada, pela libntfs-3g, sem passar pelo kext (que recusa nome com mais de 255 bytes) nem
 * pela troca do SFM. Usado por scripts/testar-nomes.sh.
 *   nomes_no_disco criar <partição>    lê da entrada: d|f <tab> pasta <tab> nome <tab> conteúdo
 *   nomes_no_disco listar <partição>   escreve: pasta <tab> nome, tudo em UTF-16 hexadecimal
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "config.h"
#include "attrib.h"
#include "dir.h"
#include "inode.h"
#include "unistr.h"
#include "volume.h"

static ntfs_volume *vol;

static void morrer(const char *o_que, const char *nome)
{
	fprintf(stderr, "ERRO: %s '%s': %s\n", o_que, nome, strerror(errno));
	exit(1);
}

static void criar(char *linha)
{
	char *tipo = strsep(&linha, "\t"), *pasta = strsep(&linha, "\t"), *nome = strsep(&linha, "\t"), *texto = linha;
	ntfschar *u = NULL;
	ntfs_inode *dir, *ni;
	ntfs_attr *na;
	int n;

	if (!texto)
		morrer("linha incompleta", tipo);
	dir = ntfs_pathname_to_inode(vol, NULL, *pasta ? pasta : "/");
	if (!dir)
		morrer("pasta", pasta);
	if ((n = ntfs_mbstoucs(nome, &u)) < 0)
		morrer("nome", nome);
	ni = ntfs_create(dir, const_cpu_to_le32(0), u, n, *tipo == 'd' ? S_IFDIR : S_IFREG);
	if (!ni)
		morrer("criar", nome);
	if (*tipo == 'f') {
		na = ntfs_attr_open(ni, AT_DATA, AT_UNNAMED, 0);
		if (!na || ntfs_attr_pwrite(na, 0, strlen(texto), texto) != (s64)strlen(texto))
			morrer("gravar", nome);
		ntfs_attr_close(na);
	}
	free(u);
	if (ntfs_inode_close_in_dir(ni, dir) || ntfs_inode_close(dir))
		morrer("fechar", nome);
}

struct pasta { char *hexa; };

static int listar(void *arg, const ntfschar *nome, const int tam, const int tipo, const s64 pos __attribute__((unused)),
		const MFT_REF mref, const unsigned dt)
{
	const char *mae = ((struct pasta*)arg)->hexa;
	struct pasta filha;
	ntfs_inode *ni;
	s64 p = 0;
	size_t base = strlen(mae);
	int i;

	if (tipo == FILE_NAME_DOS || MREF(mref) < FILE_first_user)
		return 0;
	filha.hexa = malloc(base + tam * 4 + 2);
	for (i = 0; i < tam; i++)
		sprintf(filha.hexa + i * 4, "%04x", le16_to_cpu(nome[i]));
	printf("%s\t%s\n", mae, filha.hexa);
	if (dt == NTFS_DT_DIR && (ni = ntfs_inode_open(vol, mref))) {
		if (strcmp(filha.hexa, "002e") && strcmp(filha.hexa, "002e002e"))
			ntfs_readdir(ni, &p, &filha, listar);
		ntfs_inode_close(ni);
	}
	free(filha.hexa);
	return 0;
}

int main(int argc, char **argv)
{
	char linha[8192];
	struct pasta raiz = { "" };
	ntfs_inode *ni;
	s64 p = 0;
	int cria = argc == 3 && !strcmp(argv[1], "criar");

	if (argc != 3)
		return 2;
	ntfs_set_char_encoding("UTF-8");
	ntfs_macosx_normalize_filenames(0);
	vol = ntfs_mount(argv[2], cria ? 0 : NTFS_MNT_RDONLY);
	if (!vol)
		morrer("montar", argv[2]);
	if (cria) {
		while (fgets(linha, sizeof(linha), stdin)) {
			linha[strcspn(linha, "\n")] = 0;
			criar(linha);
		}
	} else {
		ni = ntfs_inode_open(vol, FILE_root);
		if (!ni || ntfs_readdir(ni, &p, &raiz, listar))
			morrer("listar", argv[2]);
		ntfs_inode_close(ni);
	}
	return ntfs_umount(vol, FALSE) ? 1 : 0;
}
