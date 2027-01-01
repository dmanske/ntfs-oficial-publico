<p align="center"><img src="identidade/logo-horizontal.png" alt="NTFS Oficial" width="420"></p>

# NTFS Oficial

Leitura e **gravação** de discos NTFS (Windows) no macOS, sem macFUSE e sem Tuxera/Paragon.

- Monta sozinho ao plugar o disco, já com gravação.
- Rápido: 202 MB/s gravando e 267 MB/s lendo num SSD USB (o mesmo SSD lê no máximo 326 MB/s).
- App na barra de menus com gerenciador de discos: abrir, ejetar, verificar, reparar e formatar.
- Avisa quando o disco só pode ser lido (Windows hibernado ou desligado sem "Desligar").
- Português do Brasil (padrão) e inglês.
- Um instalador só para **Mac com chip Apple (M1, M2, M3, M4)** e **Mac Intel**. macOS 14 ou mais novo (testado de
  verdade no macOS 27 com chip Apple e no macOS 26.6 num Hackintosh Intel).

> **Atenção:** o NTFS Oficial usa uma extensão de kernel própria, sem o certificado da Apple que os produtos
> pagos têm. Por isso o Mac precisa estar com a **Proteção da Integridade do Sistema (SIP) desligada**. Leia o
> passo a passo antes de instalar.

## Instalar

Guia completo, com os comandos: [`docs/operacao/INSTALAR_EM_OUTRO_MAC.md`](docs/operacao/INSTALAR_EM_OUTRO_MAC.md).
Hackintosh (OpenCore): [`docs/operacao/HACKINTOSH.md`](docs/operacao/HACKINTOSH.md).
Em inglês: [`en/INSTALL.md`](docs/operacao/en/INSTALL.md), [`en/HACKINTOSH.md`](docs/operacao/en/HACKINTOSH.md).
Em espanhol: [`es/INSTALAR.md`](docs/operacao/es/INSTALAR.md), [`es/HACKINTOSH.md`](docs/operacao/es/HACKINTOSH.md).

Resumo:

1. **Desligar o SIP** (uma vez), no modo de recuperação:
   - **Chip Apple:** segure o botão de ligar → Opções → Utilitários → Utilitário de Segurança de Inicialização →
     *Segurança Reduzida* + *permitir extensões de kernel de desenvolvedores identificados*. Depois Utilitários →
     Terminal: `csrutil disable` → reiniciar.
   - **Intel:** reinicie segurando **Cmd + R** → Utilitários → Terminal: `csrutil disable` → reiniciar.
2. **Liberar apps sem assinatura da Apple**, no Terminal:
   ```bash
   sudo spctl --master-disable
   ```
   Desliga o Gatekeeper, que só deixa abrir apps assinados pela Apple. No macOS 15 ou mais novo, depois do
   comando, vá em **Ajustes → Privacidade e Segurança → Permitir aplicativos de: Qualquer lugar**. Para voltar:
   `sudo spctl --master-enable`. (Alternativa: botão direito no `.pkg` → Abrir.)
3. Baixe o `NTFS-Oficial-<versão>.pkg` em **[Releases](https://github.com/dmanske/ntfs-oficial-publico/releases)**
   e instale.
4. **Ajustes → Privacidade e Segurança → Permitir** (a extensão do NTFS Oficial) e **reinicie**.

Desinstalar: dois cliques em
`/Library/Filesystems/ntfsoficial.fs/Contents/Resources/Support/desinstalar-ntfs-oficial.command`.

## Como funciona

- **Extensão de kernel:** o código aberto do osxfuse 3 (FUSE para macOS), com outro nome (`ntfsoficial`), para não
  depender nem conflitar com o macFUSE.
- **Driver NTFS:** NTFS-3G (`lowntfs-3g`) com correções para o macOS: acesso direto ao disco com leitura e
  gravação alinhadas (rápido), números de arquivo estáveis (evita dado errado quando o NTFS reaproveita um
  registro) e montagem pelo Finder como usuário comum.
- **Detecção e montagem automática:** um pacote em `/Library/Filesystems/ntfsoficial.fs`, que o macOS consulta
  antes do NTFS dele (que só lê).
- **App:** SwiftUI, na barra de menus.
- **Disco que o Windows deixou sujo** (tirado sem "remover com segurança"): o journal do Windows é reaplicado com o
  `ntfsrecover` do NTFS-3G e o disco monta com gravação; se não der, monta só para leitura e avisa.
- **Finder:** arquivos ocultos do Windows ficam escondidos, "somente leitura" vira o cadeado, data de criação, renomear
  o volume. Nomes com `" * : < > ? \ |` são gravados no formato SFM (o mesmo do compartilhamento SMB do macOS).
- **Utilitário de Disco:** Primeiros Socorros (verificar/reparar) e Apagar como "NTFS Oficial".

Detalhes em [`docs/ARQUITETURA.md`](docs/ARQUITETURA.md) e [`docs/modulos/`](docs/modulos/).

## Versões

| Versão | Data | O que mudou |
|---|---|---|
| 1.0.3 | 01/01/2027 | Correção: ao listar uma pasta ou consultar um arquivo, o disco às vezes respondia "Invalid argument" (erro 22) sem motivo, e programas que mexem em muitos arquivos podiam parar no meio. Extensão de kernel sem mudança |
| 1.0.2 | 30/12/2026 | Correção: arquivo com nome muito longo (mais de 255 bytes, comum em chinês, russo ou com emoji) agora abre, com o nome encurtado na tela e inteiro no disco. Caracteres especiais que o Windows aceita não viram mais `:` e parecidos. Relato do fork de [XChikuX](https://github.com/XChikuX). Extensão de kernel sem mudança |
| 1.0.1 | 30/12/2026 | Correção importante: um programa que continuava gravando num arquivo já apagado podia gravar dentro de outro arquivo (versões 0.2.0 a 1.0.0). O driver também avisa quando o disco para de aceitar gravação e protege os arquivos internos do NTFS. Parte da correção veio do fork de [XChikuX](https://github.com/XChikuX). Extensão de kernel sem mudança |
| 1.0.0 | 30/12/2026 | Lista de pasta corrigida por inteiro: além do que a 0.2.7 corrigiu, não repete mais um nome no fim quando a pasta muda durante a leitura. Extensão de kernel sem mudança |
| 0.2.7 | 30/12/2026 | Correção: pasta lida por dois programas ao mesmo tempo aparecia com arquivos faltando ou repetidos (os arquivos sempre estiveram no disco). O defeito vinha do NTFS-3G. Agora cada leitura tem a sua lista |
| 0.2.6 | 14/12/2026 | Leitura mais rápida de arquivos grandes: o driver lê o pedaço seguinte antes de ele ser pedido |
| 0.2.5 | 09/12/2026 | Download grande (torrent) gravando num disco NTFS podia travar o programa e até o Mac inteiro: o macOS juntava GBs na memória e despejava de uma vez. Agora o disco é montado síncrono e o driver tem um cache próprio, que grava a cada segundo e nunca acumula mais de 128 MiB. Num teste, o download simulado passou de 55 para 170 MB/s e nenhuma gravação ficou presa. A extensão de kernel não muda (0.1.3) |
| 0.2.4 | 08/12/2026 | Programas que copiam para um nome provisório e no fim dão o nome final "sem sobrescrever" (como o FinderX) recebiam "operação não suportada" e perdiam a cópia. Agora funciona; se já existe um arquivo com o nome final, ele não é sobrescrito. Extensão de kernel nova (0.1.3): precisa permitir em Ajustes e reiniciar |
| 0.2.3 | 27/10/2026 | Correção: depois de Desligar no Windows com a Inicialização rápida ligada, os discos NTFS ficavam só leitura (certo) com o aviso "desconectado sem ejetar" (errado). Agora o aviso diz "Inicialização rápida do Windows" e explica: no Windows, use Reiniciar (não Desligar), ou desligue a Inicialização rápida (`powercfg /h off`). Explicação do motivo embaixo do selo no Gerenciador de discos; versão certa no rodapé. Extensão de kernel não mudou (0.1.2): não precisa permitir nem reiniciar |
| 0.2.2 | 20/10/2026 | Correção: o Mac que compartilha um disco NTFS pela rede (Compartilhamento de Arquivos) reiniciava sozinho (kernel panic) quando outro Mac abria o disco. Agora funciona. Disco NTFS que travava até reiniciar quando um programa era fechado enquanto esperava por ele. Extensão de kernel 0.1.2: precisa aprovar de novo e reiniciar. Testada no Mac com chip Apple e no Hackintosh, com compartilhamento entre dois Macs |
| 0.2.1 | 19/10/2026 | Correção: a extensão de kernel da 0.2.0 só carregava no macOS 27 (nos outros, os discos NTFS sumiam do Finder). Agora carrega a partir do macOS 14; se não carregar, o disco fica com o NTFS da Apple (só leitura); nome do volume certo em disco que o Windows deixou sujo; o instalador diz o motivo quando a extensão não carrega; disco montado antes do login não fica mais em nome do sistema |
| 0.2.0 | 18/10/2026 | Disco sujo do Windows montado com gravação; Finder (ocultos, cadeado, data de criação, renomear volume); nomes SFM; Utilitário de Disco; correções (nada montava depois da 0.1.1; disco com espaço no nome não era desmontado ao desligar). Kext 0.1.1: precisa aprovar de novo e reiniciar |
| 0.1.1 | 17/10/2026 | App não some mais em segundo plano |
| 0.1.0 | 17/10/2026 | Primeira versão |

## Compilar

```bash
git clone --recursive https://github.com/dmanske/ntfs-oficial-publico.git
cd ntfs-oficial-publico
brew install autoconf automake libtool pkg-config
bash scripts/compilar.sh              # kext + driver (Intel e chip Apple), em build/out/
bash scripts/montar-pacote.sh
bash scripts/montar-app.sh
bash scripts/montar-instalador.sh     # build/out/NTFS-Oficial-<versão>.pkg
```

Precisa do Xcode. Nada é instalado no sistema por esses comandos.

## Licença

GPL-2.0 (arquivo [`LICENSE`](LICENSE)), por causa do NTFS-3G. Partes de terceiros, em `terceiros/`, com as suas
licenças: osxfuse 3 (estilo BSD), libfuse (LGPL-2), NTFS-3G (GPL-2). Sem garantia: faça backup dos seus dados.

---

## English (short)

Read/write NTFS for macOS, without macFUSE, Tuxera or Paragon. Universal installer (Apple silicon and Intel),
macOS 14+. It ships its own kernel extension without Apple's kext-signing certificate, so **SIP must be
disabled** (`csrutil disable` from Recovery; on Apple silicon also choose *Reduced Security* and allow kernel
extensions). Unsigned app: `sudo spctl --master-disable` (on macOS 15+ then pick *Anywhere* in Privacy &
Security), or right-click → Open. Download the `.pkg` from Releases, install, allow the extension in Privacy &
Security and restart. GPL-2.0.

Full guides in English: [installing on a Mac](docs/operacao/en/INSTALL.md) and
[Hackintosh (OpenCore)](docs/operacao/en/HACKINTOSH.md). Tested with 0.2.1 and 0.2.2 on an Apple-silicon Mac (macOS 27) and an
Intel Hackintosh (macOS 26.6.2); not yet on AMD, macOS 14/15 or a real Intel Mac. Bug reports and test results:
[issues](https://github.com/dmanske/ntfs-oficial-publico/issues).

## Español (corto)

Lectura y escritura de NTFS en macOS, sin macFUSE, Tuxera ni Paragon. Instalador universal (chip de Apple e Intel),
macOS 14 o más nuevo. Usa su propia extensión de kernel sin el certificado de Apple, así que **hay que desactivar el
SIP** (en un Hackintosh, por el `csr-active-config` de OpenCore). Guías completas: [instalar en un
Mac](docs/operacao/es/INSTALAR.md) y [Hackintosh (OpenCore)](docs/operacao/es/HACKINTOSH.md). Probado con la 0.2.1 y la 0.2.2 en un
Mac con chip de Apple (macOS 27) y en un Hackintosh Intel (macOS 26.6.2). Errores y resultados de pruebas:
[issues](https://github.com/dmanske/ntfs-oficial-publico/issues). GPL-2.0.

Criado por Daniel Manske.
